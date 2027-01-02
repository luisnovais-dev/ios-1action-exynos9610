// sap-sign-probe.cpp: host-side X-Apple-ActionSignature for core/tools/gsa-srp-probe.py (fairplay-89,
// not a phone test). Reads the body to sign from stdin, does a real SAP-200 setup against Apple's
// public endpoints (same as sap-online-host-test.cpp, with fresh random SapEntropy -- no account, no
// device identity), and prints ONLY base64(signature) to stdout so the Python probe can capture it
// as a subprocess the way it already does for gsa-probe-adi. Diagnostics go to stderr.
#include "apple_auth/core.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using apple_auth::Bytes;
using apple_auth::ByteView;

static Bytes read_file(const std::string& path) {
	std::ifstream in(path, std::ios::binary);
	if (!in) throw std::runtime_error("cannot read " + path);
	return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static void write_file(const std::string& path, const std::string& data) {
	std::ofstream out(path, std::ios::binary);
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

static std::string base64_encode(ByteView bytes) {
	static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	std::size_t i = 0;
	while (i + 3 <= bytes.size()) {
		const std::uint32_t n = (bytes[i] << 16) | (bytes[i + 1] << 8) | bytes[i + 2];
		out += table[(n >> 18) & 63]; out += table[(n >> 12) & 63];
		out += table[(n >> 6) & 63]; out += table[n & 63];
		i += 3;
	}
	if (i + 1 == bytes.size()) {
		const std::uint32_t n = bytes[i] << 16;
		out += table[(n >> 18) & 63]; out += table[(n >> 12) & 63]; out += "==";
	} else if (i + 2 == bytes.size()) {
		const std::uint32_t n = (bytes[i] << 16) | (bytes[i + 1] << 8);
		out += table[(n >> 18) & 63]; out += table[(n >> 12) & 63]; out += table[(n >> 6) & 63]; out += '=';
	}
	return out;
}

static Bytes base64_decode(const std::string& text) {
	auto value = [](unsigned char c) -> int {
		if (c >= 'A' && c <= 'Z') return c - 'A';
		if (c >= 'a' && c <= 'z') return c - 'a' + 26;
		if (c >= '0' && c <= '9') return c - '0' + 52;
		if (c == '+') return 62;
		if (c == '/') return 63;
		return -1;
	};
	Bytes out;
	std::uint32_t accumulator = 0;
	int bits = 0;
	for (unsigned char c : text) {
		if (c == '=') break;
		const int v = value(c);
		if (v < 0) continue;
		accumulator = (accumulator << 6) | static_cast<std::uint32_t>(v);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			out.push_back(static_cast<std::uint8_t>((accumulator >> bits) & 0xff));
		}
	}
	return out;
}

static Bytes plist_data(const std::string& path, const std::string& key) {
	const Bytes raw = read_file(path);
	const std::string xml(raw.begin(), raw.end());
	const std::string needle = "<key>" + key + "</key>";
	const std::size_t at = xml.find(needle);
	if (at == std::string::npos) throw std::runtime_error("no key " + key + " in " + path);
	const std::size_t open = xml.find("<data>", at);
	const std::size_t close = open == std::string::npos ? std::string::npos : xml.find("</data>", open);
	if (open == std::string::npos || close == std::string::npos) throw std::runtime_error("no <data> for " + key);
	return base64_decode(xml.substr(open + 6, close - open - 6));
}

static int curl(const std::string& args) {
	const std::string command = "/usr/bin/curl -sS -m 40 " + args + " 2>&1";
	std::FILE* pipe = popen(command.c_str(), "r");
	if (pipe == nullptr) throw std::runtime_error("popen curl");
	int status = 0;
	std::string output;
	char buffer[256];
	while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
	const int wait_status = pclose(pipe);
	if (WIFEXITED(wait_status)) status = WEXITSTATUS(wait_status);
	if (status != 0) std::fprintf(stderr, "sap-sign-probe: curl failed (%d): %s\n", status, output.c_str());
	return output.empty() ? status : std::atoi(output.c_str());
}

/* fairplay-127f: --serve mode: create ONE SAP session, print READY to stderr, then loop reading
 * one base64-encoded body per line from stdin and printing one base64 signature per line to
 * stdout (flushed) until EOF. Lets the probe hold a continuous SAP session across attempts
 * (like ipatool's sap.Signer / our sapd on device) instead of a fresh subprocess per sign.
 * One-shot mode (no args) is unchanged. */
static int run_serve(void);

int main(int argc, char** argv) {
	if (argc > 1 && std::string(argv[1]) == "--serve") return run_serve();
	std::string body((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
	char directory[] = "/tmp/sap-sign.XXXXXX";
	if (mkdtemp(directory) == nullptr) { std::perror("mkdtemp"); return 1; }
	const std::string dir = directory;
	try {
		const std::string cert_file = dir + "/cert.plist";
		const int cert_http = curl("-o '" + cert_file + "' -w '%{http_code}' https://s.mzstatic.com/sap/setupCert.plist");
		if (cert_http != 200) { std::fprintf(stderr, "sap-sign-probe: certificate HTTP %d\n", cert_http); return 1; }
		const Bytes certificate = plist_data(cert_file, "sign-sap-setup-cert");

		apple_auth::SapSession session(ByteView(certificate), apple_auth::SapPlatform::macos);
		const auto request = session.request();

		const std::string request_xml =
		    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
		    "<plist version=\"1.0\"><dict><key>sign-sap-setup-buffer</key><data>" +
		    base64_encode(ByteView(request)) + "</data></dict></plist>\n";
		const std::string request_file = dir + "/setup-request.plist";
		const std::string reply_file = dir + "/setup-reply.plist";
		write_file(request_file, request_xml);
		const int setup_http = curl(
		    "-o '" + reply_file + "' -w '%{http_code}' -H 'Content-Type: application/x-plist' "
		    "-H 'Accept-Language: en-US' "
		    "-H 'User-Agent: MacAppStore/3.0 TestFlight/4.4.0 (Macintosh; OS X 13.1; 22C65) AppleWebKit/8614.3.7.1.5 AMS/1 (dt:1)' "
		    "--data-binary '@" + request_file + "' "
		    "https://fpinit.itunes.apple.com/v1/signSapSetup/legacy");
		if (setup_http != 200) { std::fprintf(stderr, "sap-sign-probe: setup HTTP %d\n", setup_http); return 1; }
		const Bytes reply = plist_data(reply_file, "sign-sap-setup-buffer");
		session.finish(ByteView(reply));
		if (!session.ready()) { std::fprintf(stderr, "sap-sign-probe: session not ready\n"); return 1; }

		const auto signature = session.sign(
		    ByteView(reinterpret_cast<const std::uint8_t*>(body.data()), body.size()));
		std::fprintf(stderr, "sap-sign-probe: signed %zu bytes -> %zu byte signature\n", body.size(), signature.size());
		std::fputs(base64_encode(ByteView(signature)).c_str(), stdout);
		return 0;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "sap-sign-probe: engine error: %s\n", error.what());
		return 1;
	}
}

static int run_serve(void) {
	char directory[] = "/tmp/sap-sign.XXXXXX";
	if (mkdtemp(directory) == nullptr) { std::perror("mkdtemp"); return 1; }
	const std::string dir = directory;
	try {
		const std::string cert_file = dir + "/cert.plist";
		const int cert_http = curl("-o '" + cert_file + "' -w '%{http_code}' https://s.mzstatic.com/sap/setupCert.plist");
		if (cert_http != 200) { std::fprintf(stderr, "sap-sign-probe: certificate HTTP %d\n", cert_http); return 1; }
		const Bytes certificate = plist_data(cert_file, "sign-sap-setup-cert");
		apple_auth::SapSession session(ByteView(certificate), apple_auth::SapPlatform::macos);
		const auto request = session.request();
		const std::string request_xml =
		    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
		    "<plist version=\"1.0\"><dict><key>sign-sap-setup-buffer</key><data>" +
		    base64_encode(ByteView(request)) + "</data></dict></plist>\n";
		const std::string request_file = dir + "/setup-request.plist";
		const std::string reply_file = dir + "/setup-reply.plist";
		write_file(request_file, request_xml);
		const int setup_http = curl(
		    "-o '" + reply_file + "' -w '%{http_code}' -H 'Content-Type: application/x-plist' "
		    "-H 'Accept-Language: en-US' "
		    "-H 'User-Agent: MacAppStore/3.0 TestFlight/4.4.0 (Macintosh; OS X 13.1; 22C65) AppleWebKit/8614.3.7.1.5 AMS/1 (dt:1)' "
		    "--data-binary '@" + request_file + "' "
		    "https://fpinit.itunes.apple.com/v1/signSapSetup/legacy");
		if (setup_http != 200) { std::fprintf(stderr, "sap-sign-probe: setup HTTP %d\n", setup_http); return 1; }
		const Bytes reply = plist_data(reply_file, "sign-sap-setup-buffer");
		session.finish(ByteView(reply));
		if (!session.ready()) { std::fprintf(stderr, "sap-sign-probe: session not ready\n"); return 1; }
		std::fprintf(stderr, "sap-sign-probe: READY (continuous session)\n");
		std::fflush(stderr);
		std::string line;
		while (std::getline(std::cin, line)) {
			if (!line.empty() && line.back() == '\r') line.pop_back();
			if (line.empty()) continue;
			const Bytes body = base64_decode(line);
			try {
				const auto signature = session.sign(ByteView(body));
				std::fputs(base64_encode(ByteView(signature)).c_str(), stdout);
				std::fputc('\n', stdout);
				std::fflush(stdout);
			} catch (const std::exception& error) {
				std::fprintf(stderr, "sap-sign-probe: sign failed: %s\n", error.what());
				std::fputs("\n", stdout); std::fflush(stdout);
			}
		}
		return 0;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "sap-sign-probe: engine error: %s\n", error.what());
		return 1;
	}
}
