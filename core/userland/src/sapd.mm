/*
 * sapd: this fork's own local Mescal/SAP-200 signer for the troika, on 127.0.0.1:8099.
 *
 * What it is: the signer side of P3 (docs/troika/FAIRPLAY-FASES.md) and the store's "X-Apple-
 * ActionSignature" service. The SAP-200 engine is the MIT apple-auth src/sap/session.cpp vendored
 * under core/userland/vendor/apple-auth (pin 98c862f), with this fork's sap_certificate.cpp for the
 * certificate chain and RSA public operation (no MbedTLS). The engine does the SAP setup against
 * Apple's public endpoints (setupCert.plist and the signSapSetup endpoint) with a fresh random
 * SapEntropy; nothing about a real device or account is involved. It signs the exact bytes it is
 * given and returns the raw SAP-200 signature; it does NOT decrypt app content and holds no
 * FairPlay key (that is fpdec, P4).
 *
 * HTTP contract (loopback only, the same shape the public implementations use):
 *   GET  /health          -> {"ok":true,"engine":"apple-auth-sap-200","sap_ready":bool,"hits":N,"errors":N}
 *   GET  /readyz          -> 200 ok\n or 503 warming\n
 *   POST /sign            -> body = bytes to sign; 200 application/octet-stream with the raw
 *                            signature (0x02 || nonce[16] || authenticator[16] || u32be(len) || blob);
 *                            503 JSON on failure/timeout (never hangs the caller)
 *   POST /v1/mescal-sign  -> alias of /sign
 *   POST /sap-reset       -> drop the cached SAP session; {"ok":true}
 *   GET|POST /kbsync      -> ?dsid=<u64>[&guid=<12 or 40 hex>] -> {"ok":true,"bytes":212,...,"kbsync":"<base64>"}
 *   GET|POST /kbsync.bin  -> same query, the raw 212-byte KBSYNC packet
 *   GET  /identity        -> {"ok":true,"store_guid":"<12 hex>"} read from /private/var/hakios-store/identity.json,
 *                            404 {"ok":false,"error":"not provisioned"} when absent
 *   404 JSON for anything else; 405 JSON for a wrong method; 413 for a body over 1 MiB.
 *
 * The client hooks that will call this daemon are inject_mescal.mm (MESCAL=1); this file is the
 * daemon and its test surface. Build: build.sh SAPD=1 (core/userland/src/sapd.mm).
 * NOT TRIED ON A PHONE yet: tested on the host (routes + real online setup/sign) and compiled for
 * arm64-apple-ios16.5.
 */
#import <Foundation/Foundation.h>

#include "apple_auth/core.hpp"
#include "apple_auth/store_core.hpp"
#include "adi/internal.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace {

constexpr int kDefaultPort = 8099;
constexpr std::size_t kMaxBody = 1u << 20;
constexpr std::size_t kMaxHeader = 64u * 1024u;
constexpr auto kSessionTtl = std::chrono::minutes(40);
const char* const kStoreAgent =
    "MacAppStore/3.0 TestFlight/4.4.0 (Macintosh; OS X 13.1; 22C65) AppleWebKit/8614.3.7.1.5 AMS/1 (dt:1)";
const char* const kIdentityPath = "/private/var/hakios-store/identity.json";

void say(const char* format, ...)
{
	va_list arguments;
	char line[600];

	va_start(arguments, format);
	int n = std::vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	if (n < 0) return;
	if (static_cast<std::size_t>(n) >= sizeof(line)) n = static_cast<int>(sizeof(line) - 1);
	line[n++] = '\n';
	(void)!::write(2, line, static_cast<std::size_t>(n));
}

// ---- plist/HTTP helpers (ephemeral NSURLSession: no cache, cookies or proxy) ----

NSURLSession* session(void)
{
	static NSURLSession* shared = nil;
	static dispatch_once_t once;
	dispatch_once(&once, ^{
		NSURLSessionConfiguration* configuration = [NSURLSessionConfiguration ephemeralSessionConfiguration];
		configuration.connectionProxyDictionary = @{};
		configuration.timeoutIntervalForRequest = 20;
		configuration.timeoutIntervalForResource = 30;
		configuration.HTTPMaximumConnectionsPerHost = 2;
		shared = [NSURLSession sessionWithConfiguration:configuration];
	});
	return shared;
}

struct Reply {
	long status = 0;
	NSData* body = nil;
	std::string transport_error;
};

Reply http_request(NSString* url, NSString* method, NSDictionary<NSString*, NSString*>* headers, NSData* body)
{
	Reply result;
	NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:url]];
	request.HTTPMethod = method;
	for (NSString* name in headers) {
		[request setValue:headers[name] forHTTPHeaderField:name];
	}
	request.HTTPBody = body;
	__block NSData* responseBody = nil;
	__block long status = 0;
	__block NSError* transportError = nil;
	dispatch_semaphore_t done = dispatch_semaphore_create(0);
	[[session() dataTaskWithRequest:request
	               completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
		               responseBody = data;
		               transportError = error;
		               if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
			               status = ((NSHTTPURLResponse*)response).statusCode;
		               }
		               dispatch_semaphore_signal(done);
	               }] resume];
	if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 35 * NSEC_PER_SEC)) != 0) {
		result.transport_error = "timed out";
		return result;
	}
	if (transportError != nil) {
		result.transport_error = transportError.localizedDescription.UTF8String ?: "transport error";
		return result;
	}
	result.status = status;
	result.body = responseBody;
	return result;
}

NSData* binary_field(NSDictionary* dictionary, NSString* key)
{
	id value = dictionary[key];
	if ([value isKindOfClass:[NSData class]]) {
		return value;
	}
	if ([value isKindOfClass:[NSString class]]) {
		return [[NSData alloc] initWithBase64EncodedString:value
		                                           options:NSDataBase64DecodingIgnoreUnknownCharacters];
	}
	return nil;
}

NSDictionary* parse_plist(NSData* data)
{
	if (data == nil || data.length == 0 || data.length > 8u << 20) return nil;
	id parsed = [NSPropertyListSerialization propertyListWithData:data
	                                                     options:NSPropertyListImmutable
	                                                      format:nil
	                                                       error:nil];
	return [parsed isKindOfClass:[NSDictionary class]] ? parsed : nil;
}

// GET the certificate plist, POST the SAP setup plist, finish() the session. Throws std::runtime_error.
apple_auth::SapSession establish_session()
{
	const Reply certificateReply = http_request(@"https://s.mzstatic.com/sap/setupCert.plist", @"GET",
	                                            @{@"Accept-Language" : @"en-US", @"User-Agent" : @(kStoreAgent)}, nil);
	if (!certificateReply.transport_error.empty()) {
		throw std::runtime_error("certificate: " + certificateReply.transport_error);
	}
	if (certificateReply.status != 200) {
		throw std::runtime_error("certificate: HTTP " + std::to_string(certificateReply.status));
	}
	NSDictionary* certificatePlist = parse_plist(certificateReply.body);
	NSData* certificate = certificatePlist ? binary_field(certificatePlist, @"sign-sap-setup-cert") : nil;
	if (certificate == nil) {
		throw std::runtime_error("certificate: no sign-sap-setup-cert");
	}
	apple_auth::SapSession pending(
	    apple_auth::ByteView(static_cast<const std::uint8_t*>(certificate.bytes), certificate.length),
	    apple_auth::SapPlatform::macos);
	const auto request = pending.request();
	NSData* requestData = [NSData dataWithBytes:request.data() length:request.size()];
	NSData* requestPlist = [NSPropertyListSerialization dataWithPropertyList:@{@"sign-sap-setup-buffer" : requestData}
	                                                                  format:NSPropertyListXMLFormat_v1_0
	                                                                 options:0
	                                                                   error:nil];
	if (requestPlist == nil) {
		throw std::runtime_error("setup: cannot encode request plist");
	}
	const Reply reply = http_request(@"https://fpinit.itunes.apple.com/v1/signSapSetup/legacy", @"POST",
	                                 @{
		                                 @"Content-Type" : @"application/x-plist",
		                                 @"Accept-Language" : @"en-US",
		                                 @"User-Agent" : @(kStoreAgent),
	                                 },
	                                 requestPlist);
	if (!reply.transport_error.empty()) {
		throw std::runtime_error("setup: " + reply.transport_error);
	}
	if (reply.status != 200) {
		throw std::runtime_error("setup: HTTP " + std::to_string(reply.status));
	}
	NSDictionary* replyPlist = parse_plist(reply.body);
	NSData* setupReply = replyPlist ? binary_field(replyPlist, @"sign-sap-setup-buffer") : nil;
	if (setupReply == nil) {
		throw std::runtime_error("setup: no sign-sap-setup-buffer");
	}
	pending.finish(apple_auth::ByteView(static_cast<const std::uint8_t*>(setupReply.bytes), setupReply.length));
	return pending;
}

// ---- engine + loopback HTTP server ----

class Engine {
  public:
	std::optional<apple_auth::SapSession> session;
	std::chrono::steady_clock::time_point established{};
	std::mutex mutex;
	std::atomic<unsigned long> hits{0};
	std::atomic<unsigned long> errors{0};

	bool ready()
	{
		std::lock_guard<std::mutex> lock(mutex);
		return session.has_value() && std::chrono::steady_clock::now() - established < kSessionTtl;
	}

	void reset()
	{
		std::lock_guard<std::mutex> lock(mutex);
		session.reset();
	}

	// Returns the signature, or throws std::runtime_error (with the session dropped on failure, so
	// the next call starts a fresh setup). One setup attempt at a time; callers wait on the mutex.
	std::vector<std::uint8_t> sign(apple_auth::ByteView body)
	{
		std::lock_guard<std::mutex> lock(mutex);
		const auto now = std::chrono::steady_clock::now();
		if (session.has_value() && now - established >= kSessionTtl) {
			session.reset();
		}
		if (!session.has_value()) {
			say("SAP setup: starting");
			try {
				session.emplace(establish_session());
				established = std::chrono::steady_clock::now();
				say("SAP setup: done, session ready");
			} catch (const std::exception& error) {
				session.reset();
				errors.fetch_add(1);
				say("SAP setup: failed: %s", error.what());
				throw;
			}
		}
		try {
			const auto signature = session->sign(body);
			hits.fetch_add(1);
			say("sign(%zu bytes) -> %zu bytes", body.size(), signature.size());
			return signature;
		} catch (const std::exception& error) {
			session.reset();
			errors.fetch_add(1);
			say("sign(%zu bytes) failed: %s", body.size(), error.what());
			throw;
		}
	}
};

std::string json_escape(const std::string& input)
{
	std::string out;
	for (unsigned char c : input) {
		switch (c) {
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20) {
				char buffer[8];
				std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
				out += buffer;
			} else {
				out += static_cast<char>(c);
			}
		}
	}
	return out;
}

std::string http_reply(int status, const char* type, const std::string& body)
{
	const char* reason = status == 200 ? "OK" : status == 400 ? "Bad Request" : status == 404 ? "Not Found"
	                    : status == 405 ? "Method Not Allowed" : status == 409 ? "Conflict"
	                    : status == 413 ? "Payload Too Large" : "Service Unavailable";
	return "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\nContent-Type: " + type +
	       "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n" + body;
}

std::string json_error(int status, const std::string& error)
{
	return http_reply(status, "application/json", "{\"ok\":false,\"error\":\"" + json_escape(error) + "\"}\n");
}

void send_all(int fd, const std::string& data)
{
	std::size_t offset = 0;
	while (offset < data.size()) {
		ssize_t n = ::send(fd, data.data() + offset, data.size() - offset, 0);
		if (n <= 0) break;
		offset += static_cast<std::size_t>(n);
	}
}

std::string query_param(const std::string& path, const std::string& name)
{
	const std::size_t question = path.find('?');
	if (question == std::string::npos) return {};
	const std::string query = path.substr(question + 1);
	std::size_t position = 0;
	while (position < query.size()) {
		const std::size_t next = query.find('&', position);
		const std::string pair = query.substr(position, next == std::string::npos ? std::string::npos : next - position);
		const std::size_t equal = pair.find('=');
		if (equal != std::string::npos && pair.substr(0, equal) == name) return pair.substr(equal + 1);
		if (next == std::string::npos) break;
		position = next + 1;
	}
	return {};
}

bool hex_decode(const std::string& hex, std::vector<std::uint8_t>& out)
{
	out.clear();
	if (hex.empty() || hex.size() % 2 != 0) return false;
	for (std::size_t i = 0; i < hex.size(); i += 2) {
		auto value = [](char c) -> int {
			if (c >= '0' && c <= '9') return c - '0';
			if (c >= 'a' && c <= 'f') return c - 'a' + 10;
			if (c >= 'A' && c <= 'F') return c - 'A' + 10;
			return -1;
		};
		const int high = value(hex[i]), low = value(hex[i + 1]);
		if (high < 0 || low < 0) return false;
		out.push_back(static_cast<std::uint8_t>((high << 4) | low));
	}
	return true;
}

std::string base64_encode(apple_auth::ByteView bytes)
{
	static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	std::size_t i = 0;
	while (i + 3 <= bytes.size()) {
		const std::uint32_t n = (bytes[i] << 16) | (bytes[i + 1] << 8) | bytes[i + 2];
		out += table[(n >> 18) & 63];
		out += table[(n >> 12) & 63];
		out += table[(n >> 6) & 63];
		out += table[n & 63];
		i += 3;
	}
	if (i + 1 == bytes.size()) {
		const std::uint32_t n = bytes[i] << 16;
		out += table[(n >> 18) & 63];
		out += table[(n >> 12) & 63];
		out += "==";
	} else if (i + 2 == bytes.size()) {
		const std::uint32_t n = (bytes[i] << 16) | (bytes[i + 1] << 8);
		out += table[(n >> 18) & 63];
		out += table[(n >> 12) & 63];
		out += table[(n >> 6) & 63];
		out += '=';
	}
	return out;
}

std::string read_identity_guid()
{
	FILE* file = std::fopen(kIdentityPath, "rb");
	if (file == nullptr) return {};
	char buffer[4096];
	const std::size_t length = std::fread(buffer, 1, sizeof(buffer) - 1, file);
	std::fclose(file);
	buffer[length] = 0;
	const char* key = "\"store_guid\"";
	const char* at = std::strstr(buffer, key);
	if (at == nullptr) return {};
	at += std::strlen(key);
	while (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r' || *at == ':') at++;
	if (*at != '"') return {};
	at++;
	const char* end = std::strchr(at, '"');
	if (end == nullptr || end - at != 12) return {};
	for (const char* p = at; p < end; p++) {
		if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F'))) return {};
	}
	return std::string(at, static_cast<std::size_t>(end - at));
}

void handle_client(int fd, Engine& engine)
{
	std::string input;
	char buffer[4096];
	std::size_t header_end = std::string::npos;
	while (header_end == std::string::npos && input.size() < kMaxHeader) {
		ssize_t n = ::recv(fd, buffer, sizeof(buffer), 0);
		if (n <= 0) break;
		input.append(buffer, static_cast<std::size_t>(n));
		header_end = input.find("\r\n\r\n");
	}
	if (header_end == std::string::npos) {
		send_all(fd, json_error(400, "bad request"));
		return;
	}
	const std::string head = input.substr(0, header_end);
	std::string body = input.substr(header_end + 4);
	const std::size_t first_end = head.find("\r\n");
	const std::string first = head.substr(0, first_end == std::string::npos ? head.size() : first_end);
	const std::size_t sp1 = first.find(' '), sp2 = first.find(' ', sp1 == std::string::npos ? 0 : sp1 + 1);
	if (sp1 == std::string::npos || sp2 == std::string::npos) {
		send_all(fd, json_error(400, "bad request"));
		return;
	}
	const std::string method = first.substr(0, sp1);
	const std::string path = first.substr(sp1 + 1, sp2 - sp1 - 1);
	const std::string route = path.substr(0, path.find('?'));
	std::size_t content_length = 0;
	{
		std::size_t position = first_end == std::string::npos ? head.size() : first_end + 2;
		while (position < head.size()) {
			const std::size_t next = head.find("\r\n", position);
			const std::string line = head.substr(position, next == std::string::npos ? std::string::npos : next - position);
			const std::size_t colon = line.find(':');
			if (colon != std::string::npos) {
				std::string name = line.substr(0, colon);
				for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				if (name == "content-length") content_length = std::strtoul(line.c_str() + colon + 1, nullptr, 10);
			}
			if (next == std::string::npos) break;
			position = next + 2;
		}
	}
	if (content_length > kMaxBody) {
		send_all(fd, json_error(413, "body too large"));
		return;
	}
	while (body.size() < content_length) {
		ssize_t n = ::recv(fd, buffer, sizeof(buffer), 0);
		if (n <= 0) break;
		body.append(buffer, static_cast<std::size_t>(n));
	}
	if (body.size() > content_length) body.resize(content_length);

	if (route == "/health") {
		if (method != "GET") {
			send_all(fd, json_error(405, "method not allowed"));
			return;
		}
		const std::string json = std::string("{\"ok\":true,\"engine\":\"apple-auth-sap-200\",\"sap_ready\":") +
		                         (engine.ready() ? "true" : "false") + ",\"hits\":" + std::to_string(engine.hits.load()) +
		                         ",\"errors\":" + std::to_string(engine.errors.load()) + "}\n";
		send_all(fd, http_reply(200, "application/json", json));
		return;
	}
	if (route == "/readyz") {
		if (method != "GET") {
			send_all(fd, json_error(405, "method not allowed"));
			return;
		}
		if (engine.ready()) {
			send_all(fd, http_reply(200, "text/plain", "ok\n"));
		} else {
			send_all(fd, http_reply(503, "text/plain", "warming\n"));
		}
		return;
	}
	if (route == "/sap-reset") {
		if (method != "POST") {
			send_all(fd, json_error(405, "method not allowed"));
			return;
		}
		engine.reset();
		send_all(fd, http_reply(200, "application/json", "{\"ok\":true}\n"));
		return;
	}
	if (route == "/identity") {
		if (method != "GET") {
			send_all(fd, json_error(405, "method not allowed"));
			return;
		}
		const std::string guid = read_identity_guid();
		if (guid.empty()) {
			send_all(fd, json_error(404, "not provisioned"));
		} else {
			send_all(fd, http_reply(200, "application/json", "{\"ok\":true,\"store_guid\":\"" + guid + "\"}\n"));
		}
		return;
	}
	if (route == "/kbsync" || route == "/kbsync.bin") {
		if (method != "GET" && method != "POST") {
			send_all(fd, json_error(405, "method not allowed"));
			return;
		}
		const std::string dsidText = query_param(path, "dsid");
		const std::string guidText = query_param(path, "guid");
		char* end = nullptr;
		const unsigned long long dsid = dsidText.empty() ? 0 : std::strtoull(dsidText.c_str(), &end, 10);
		if (dsid == 0 || (end != nullptr && *end != 0)) {
			send_all(fd, json_error(400, "missing or invalid dsid"));
			return;
		}
		std::vector<std::uint8_t> hardware;
		const std::string guid = guidText.empty() ? read_identity_guid() : guidText;
		if (!hex_decode(guid, hardware) || (hardware.size() != 6 && hardware.size() != 20)) {
			send_all(fd, json_error(400, "guid must be 12 or 40 hex characters"));
			return;
		}
		try {
			const std::string hexHardware = guid;
			const auto kbsync = apple_auth::generate_kbsync(dsid, apple_auth::ByteView(hardware));
			if (route == "/kbsync.bin") {
				send_all(fd, http_reply(200, "application/octet-stream",
				                        std::string(reinterpret_cast<const char*>(kbsync.data()), kbsync.size())));
			} else {
				send_all(fd, http_reply(200, "application/json",
				                        "{\"ok\":true,\"bytes\":" + std::to_string(kbsync.size()) +
				                            ",\"dsid\":\"" + dsidText + "\",\"guid\":\"" + hexHardware +
				                            "\",\"kbsync\":\"" + base64_encode(apple_auth::ByteView(kbsync)) + "\"}\n"));
			}
		} catch (const std::exception& error) {
			send_all(fd, json_error(500, error.what()));
		}
		return;
	}
	if (route == "/sign" || route == "/v1/mescal-sign") {
		if (method != "POST") {
			send_all(fd, json_error(405, "method not allowed"));
			return;
		}
		try {
			const auto signature = engine.sign(apple_auth::ByteView(
			    reinterpret_cast<const std::uint8_t*>(body.data()), body.size()));
			send_all(fd, http_reply(200, "application/octet-stream",
			                        std::string(reinterpret_cast<const char*>(signature.data()), signature.size())));
		} catch (const std::exception& error) {
			send_all(fd, json_error(503, error.what()));
		}
		return;
	}
	send_all(fd, json_error(404, "unknown endpoint"));
}

int serve(int port)
{
	const int server = ::socket(AF_INET, SOCK_STREAM, 0);
	if (server < 0) {
		say("socket: %s", std::strerror(errno));
		return 1;
	}
	int one = 1;
	::setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons(static_cast<std::uint16_t>(port));
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1 only
	if (::bind(server, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
		say("bind 127.0.0.1:%d: %s", port, std::strerror(errno));
		::close(server);
		return 1;
	}
	if (::listen(server, 8) != 0) {
		say("listen: %s", std::strerror(errno));
		::close(server);
		return 1;
	}
	say("listening on 127.0.0.1:%d", port);
	Engine engine;
	for (;;) {
		const int client = ::accept(server, nullptr, nullptr);
		if (client < 0) {
			if (errno == EINTR) continue;
			say("accept: %s", std::strerror(errno));
			break;
		}
		handle_client(client, engine);
		::close(client);
	}
	::close(server);
	return 0;
}

}  // namespace

int main(int argc, char** argv)
{
	int port = kDefaultPort;
	bool test_once = false;
	for (int i = 1; i < argc; i++) {
		if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
			port = std::atoi(argv[++i]);
		} else if (std::strcmp(argv[i], "--test-once") == 0) {
			test_once = true;
		} else {
			std::fprintf(stderr, "usage: sapd [--port N] [--test-once]\n");
			return 2;
		}
	}
	@autoreleasepool {
		if (test_once) {
			Engine engine;
			try {
				const std::string body = "hakios-sap-test-once";
				const auto signature = engine.sign(apple_auth::ByteView(
				    reinterpret_cast<const std::uint8_t*>(body.data()), body.size()));
				const std::size_t blob = signature.size() >= 37
				                             ? (std::size_t(signature[33]) << 24) | (std::size_t(signature[34]) << 16) |
				                                   (std::size_t(signature[35]) << 8) | std::size_t(signature[36])
				                             : 0;
				const bool ok = signature.size() >= 37 && signature[0] == 2 &&
				                signature.size() == 37 + blob && (blob == 448 || blob == 464);
				say("test-once: sign(%zu) -> %zu bytes, blob %zu, framing %s", body.size(), signature.size(), blob,
				    ok ? "ok" : "BAD");
				return ok ? 0 : 1;
			} catch (const std::exception& error) {
				say("test-once: failed: %s", error.what());
				return 1;
			}
		}
		return serve(port);
	}
}
