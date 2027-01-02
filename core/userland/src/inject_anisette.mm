/*
 * libhakios.anisette.dylib: answers AuthKit's Anisette provisioning in-process, computed by the
 * vendored ADI module (core/userland/vendor/apple-auth/src/adi) over our own CommonCrypto backend
 * (inject_anisette_crypto.cpp), instead of going over XPC to `akd`, which asks `adid`
 * (docs/troika/FAIRPLAY-APPSTORE.md, "Avaliação do apple-auth para o Anisette"). build.sh's
 * ANISETTE=1 puts this inside appstored, AppStore, accountsd, amsaccountsd and akd (the processes
 * that load AuthKit and ask it for headers), the same INJECT mechanism as inject_store.c.
 *
 * The actual call AppleMediaServices makes for its own ("type: 2", Store-bound) Anisette is a
 * category method on NSMutableURLRequest, not an AuthKit class; found by reading this fork's own
 * notes.md and ios-hyper's injection table (melvincarroz/ios-hyper, selector and class only, its
 * code not copied) and confirmed against this fork's own cache reading -- see the comment above
 * our_ams_add_anisette. The four AuthKit-side hooks below answer a different ("type: 1", GrandSlam)
 * Anisette that this file's first version targeted; kept, since AuthKit still asks for that one too.
 *
 * The three AuthKit classes and the wire protocol this file drives were read, not guessed:
 *   - the classes and their method encodings, from the iOS 16.5 (20F66) dyld shared cache's own
 *     Objective-C metadata (AuthKit's AKAnisetteProvisioningController; see the method list this
 *     fork's own tooling read, kept out of the repository -- only the class/selector names and
 *     their C types, which are facts about the OS, are reused here, no Apple binary included);
 *   - the GrandSlam lookup / midStartProvisioning / midFinishProvisioning network sequence, from
 *     reading (not copying) apple-auth/apple-auth's own src/client/client.cpp, credited in
 *     core/userland/vendor/apple-auth/README.md; this file's own networking is written from scratch
 *     against Darwin's own NSURLSession and NSPropertyListSerialization, not apple-auth's HTTP/plist
 *     code (which was not vendored).
 *
 * The device identity (model, OS build, serial number, device id) is synthetic and generated here,
 * never copied from a real device (docs/troika/FAIRPLAY-SESSAO.md, the scope decision this already
 * follows for the storefront and FairPlay device type in inject_store.c).
 *
 * NOT TRIED ON A PHONE. Compiles for arm64-apple-ios (core/tools/anisette-mm-host-test.sh checks the
 * Objective-C++ glue compiles; it cannot run without the real AuthKit classes, so it is not run on
 * the host). No request has been sent to gsa.apple.com.
 */
#import <CommonCrypto/CommonCrypto.h>
#import <Foundation/Foundation.h>
#import <Security/SecRandom.h>
#import <objc/message.h>
#import <objc/runtime.h>

#include "apple_auth/core.hpp"
#include "apple_auth/store_core.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/uio.h>

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <optional>
#include <stdarg.h>
#include <unistd.h>

static int console = -1;
static const char *who = "?";
/* Store AMD (X-Apple-AMD*) is a different machine from the GrandSlam Anisette (X-Apple-I-MD*): type 2,
 * provisioned through GSA with ProfileKind::store and the bag's amd-finish-provisioning endpoint
 * (docs/troika/FAIRPLAY-APPSTORE.md; same sequence as apple-auth's StoreClient::provision). */
static const char *const kStoreAgent =
    "MacAppStore/3.0 TestFlight/4.4.0 (Macintosh; OS X 13.1; 22C65) AppleWebKit/8614.3.7.1.5 AMS/1 (dt:1)";
/* fairplay-107/109: the exact UA the ipatool reference client sends on auth/v1/native
 * (appstore_login.go) -- read from its source, not inferred. */
static const char *const kIpatoolAgent =
    "Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6";
static const char *const kIdentityFile = "/private/var/hakios-store/identity.json";

__attribute__((format(printf, 1, 2))) static void
say(const char *format, ...)
{
	char line[8192]; /* full SRP dump lines for the fairplay-42 replay (details: 400 was too short) */
	int n = snprintf(line, sizeof(line), "hakios-anisette: %s: ", who);
	va_list arguments;

	va_start(arguments, format);
	vsnprintf(line + n, sizeof(line) - (size_t)n - 1, format, arguments);
	va_end(arguments);
	n = (int)strlen(line);
	line[n++] = '\n';
	(void)write(console >= 0 ? console : 2, line, (size_t)n);
}

/*
 * The device this presents to Apple: a synthetic Mac, matching the one macOS/Mac model string
 * apple-auth's own README uses as an example, with a made-up serial that cannot be mistaken for a
 * real one (it is not the pattern Apple's serials use) -- never a real device's identity.
 */
namespace {
/* Apple GSA policy (Dec 2026) wants an up-to-date Mac OS X identity; this is the same one the
 * reference anisetted (OneiOS/AppleAuthStore) provisions with: "<MacBookPro13,3> <Mac OS X;26.6;25F84>
 * <com.apple.AuthKit/1 (com.apple.akd/1.0)>", User-Agent "akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0",
 * X-Apple-Client-App-Name "Setup", and X-Apple-I-SRL-NO "0" when there is no real serial.
 * (fairplay-40; see docs/troika/FAIRPLAY-APPSTORE.md.) */
constexpr const char *kModel = "MacBookPro13,3";
constexpr const char *kOSVersion = "26.6";
constexpr const char *kOSBuild = "25F84";
constexpr const char *kSerialNumber = "C02SYNTH0000"; // synthetic Mac-serial shape (isideload/StosSign send a placeholder serial when provisioning; fairplay-47)
constexpr const char *kClientInfo = "<MacBookPro13,3> <Mac OS X;26.6;25F84> <com.apple.AuthKit/1 (com.apple.akd/1.0)>";
constexpr const char *kUserAgent = "akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0";
constexpr const char *kAppName = "Setup";
constexpr const char *kStateDirectory = "/private/var/hakios-anisette";
/* Config for the login anisette (fairplay-59): "local" forces the built-in ADI; any other non-comment
 * line is a server URL (tried in order). Missing file -> the default list below. The GSA refused our
 * locally minted anisette lineage for this account (ec=-22421 / hsc 434, a resync demand no SRM ever
 * satisfied; apple-auth#3 has the same); with headers from a server that runs on real Mac hardware
 * (the Sideloader #133 path) the same account's srp-init returns ec=0 + i/s/B -- proved off-device
 * with core/tools/gsa-srp-probe.py "remote" (2026-12-31). The Apple ID itself is only ever sent to
 * gsa.apple.com; the anisette server only sees header fetches. */
static NSString *const kAnisetteUrlConfig = @"/redwood/etc/anisette-url";
static bool g_remote_resolved = false;
static bool g_remote_want = false;
static bool g_remote_active = false;
static NSDictionary *g_remote_headers = nil; /* v1 response + user_agent from /v3/client_info */
static std::int64_t g_remote_fetched_ms = 0; /* >0 fresh, <0 last failure (backoff), 0 never */
static NSArray<NSString *> *g_remote_urls = nil;
static std::mutex g_remote_mu;

/* GET a JSON object; the classic anisette servers 403 the urllib-style User-Agent (checked live),
 * so a browser one goes out. 10 s per request, like Sideloader's list timeout. */
static NSDictionary *request_json(NSString *url)
{
	if (![url hasPrefix:@"https://"]) {
		return nil;
	}
	NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:url]];
	[request setValue:@"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15"
	    forHTTPHeaderField:@"User-Agent"];
	__block NSData *body = nil;
	__block NSInteger status = 0;
	dispatch_semaphore_t done = dispatch_semaphore_create(0);
	NSURLSessionDataTask *task =
	    [[NSURLSession sharedSession] dataTaskWithRequest:request
	                                     completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
		                                     body = data;
		                                     if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
			                                     status = ((NSHTTPURLResponse *)response).statusCode;
		                                     }
		                                     dispatch_semaphore_signal(done);
	                                     }];
	[task resume];
	if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC)) != 0) {
		return nil;
	}
	if (status != 200 || body == nil) {
		return nil;
	}
	id json = [NSJSONSerialization JSONObjectWithData:body options:0 error:nil];
	return [json isKindOfClass:[NSDictionary class]] ? json : nil;
}

static void remote_resolve_locked(void)
{
	if (g_remote_resolved) {
		return;
	}
	g_remote_resolved = true;
	NSMutableArray<NSString *> *urls = [NSMutableArray array];
	NSString *cfg = [NSString stringWithContentsOfFile:kAnisetteUrlConfig encoding:NSUTF8StringEncoding error:nil];
	if (cfg != nil) {
		for (NSString *raw in [cfg componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]]) {
			NSString *line = [raw stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
			if (line.length == 0 || [line hasPrefix:@"#"]) {
				continue;
			}
			if ([line caseInsensitiveCompare:@"local"] == NSOrderedSame ||
			    [line caseInsensitiveCompare:@"none"] == NSOrderedSame) {
				g_remote_want = false;
				say("anisette remote: disabled by %s", kAnisetteUrlConfig.UTF8String);
				return;
			}
			[urls addObject:line];
		}
	}
	if (urls.count == 0) {
		[urls addObject:@"https://ani.iloader.app"];
		[urls addObject:@"https://mac-ani.jkcoxson.com"];
	}
	g_remote_urls = urls;
	g_remote_want = true;
}

/* True when remote headers are (or were just) available. Under g_remote_mu; may do HTTP on first use. */
static bool remote_ready(void)
{
	std::lock_guard<std::mutex> lock(g_remote_mu);
	remote_resolve_locked();
	if (!g_remote_want) {
		return false;
	}
	const std::int64_t now_ms = static_cast<std::int64_t>([[NSDate date] timeIntervalSince1970] * 1000.0);
	if (g_remote_active && now_ms - g_remote_fetched_ms < 60000) {
		return true; /* fresh for the length of a login */
	}
	if (!g_remote_active && g_remote_fetched_ms < 0 && now_ms + g_remote_fetched_ms < 30000) {
		return false; /* back off 30 s after a failure */
	}
	for (NSString *base in g_remote_urls) {
		NSDictionary *v1 = request_json([base stringByAppendingString:@"/"]);
		NSString *md = [v1 isKindOfClass:[NSDictionary class]] ? v1[@"X-Apple-I-MD"] : nil;
		NSString *mid = [v1 isKindOfClass:[NSDictionary class]] ? v1[@"X-Apple-I-MD-M"] : nil;
		NSString *rinfo = [v1 isKindOfClass:[NSDictionary class]] ? v1[@"X-Apple-I-MD-RINFO"] : nil;
		if (![md isKindOfClass:[NSString class]] || ![mid isKindOfClass:[NSString class]] ||
		    ![rinfo isKindOfClass:[NSString class]]) {
			continue;
		}
		NSMutableDictionary *merged = [v1 mutableCopy];
		NSDictionary *ci = request_json([base stringByAppendingString:@"/v3/client_info"]);
		NSString *ua = [ci isKindOfClass:[NSDictionary class]] ? ci[@"user_agent"] : nil;
		if ([ua isKindOfClass:[NSString class]] && ua.length > 0) {
			merged[@"user_agent"] = ua;
		}
		g_remote_headers = merged;
		g_remote_active = true;
		g_remote_fetched_ms = now_ms;
		say("anisette remote: %s answered (client-info %s, ua %s)", base.UTF8String,
		    [merged[@"X-MMe-Client-Info"] isKindOfClass:[NSString class]] ? [(NSString *)merged[@"X-MMe-Client-Info"] UTF8String] : "(none)",
		    [ua isKindOfClass:[NSString class]] ? ua.UTF8String : "(none)");
		return true;
	}
	g_remote_active = false;
	g_remote_fetched_ms = -now_ms;
	say("anisette remote: all servers failed; local fallback");
	return false;
}

static void remote_invalidate(void)
{
	std::lock_guard<std::mutex> lock(g_remote_mu);
	g_remote_fetched_ms = 0;
	g_remote_active = false;
}

NSString *
ns(const std::string &value)
{
	return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding];
}

std::string
std_string(NSString *value)
{
	return value != nil ? std::string(value.UTF8String) : std::string();
}

apple_auth::Bytes
bytes_of(NSData *data)
{
	const auto *p = static_cast<const std::uint8_t *>(data.bytes);
	return apple_auth::Bytes(p, p + data.length);
}

/* One synthetic device identity for the whole install. The state directory lives under /private/var,
 * but akd and the apps run as mobile and could not create it: the read missed every time and each
 * call returned a new UUID. In one SRP request (fairplay-42, 2026-12-30) the headers said device
 * 13644427... with MD-LU of 897B51D3..., the cpd said device CA475B0A..., and the ADI profile had
 * been provisioned under yet other values -- several machines in one request, which GSA answers
 * with ec=-80044 ("This action cannot be completed at this time."). A fixed, clearly synthetic UUID
 * (never a real device's identifier) is used whenever the file cannot be read or written, so every
 * process and every call names the same machine; when the file CAN be written its value wins. */
static NSString *
persistent_device_id(void)
{
	static NSString *const fallback = @"52454457-4F4F-4400-8000-000000000002"; /* "REDWOOD" + 0002: a NEW identity for fairplay-47 (the -29004 fix requires replacing the provisioned identity) */
	NSString *path = [NSString stringWithFormat:@"%s/device-id.txt", kStateDirectory];

	/* always the same synthetic UUID for every process and every call (fairplay-43); a saved file is
	 * rewritten best-effort, never trusted to override the versioned constant. */
	[[NSFileManager defaultManager] createDirectoryAtPath:@(kStateDirectory)
	                           withIntermediateDirectories:YES
	                                            attributes:@{NSFilePosixPermissions : @0777}
	                                                 error:nil];
	[fallback writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
	return fallback;
}

NSString *
local_user_hash(void)
{
	/* Mac and iPhone ADI profiles send X-Apple-I-MD-LU as the Base64 text of the device id
	 * (apple-auth src/client/client.cpp: "Mac and iPhone both store X-Apple-I-MD-LU as the Base64
	 * text of the device ID"); the other platforms send a hex digest. This fork presents a Mac. */
	NSData *seed = [persistent_device_id() dataUsingEncoding:NSUTF8StringEncoding];
	return [seed base64EncodedStringWithOptions:0];
}

/* Identity the LOGIN requests must claim: the one that minted the anisette actually served
 * (remote server when active -- AltSign PR #61: User-Agent and X-MMe-Client-Info have to match the
 * client that generated the anisette; the local synthetic pair otherwise). Serial stays ours: the
 * probe passed the -29004 gate with C02SYNTH0000 next to remote anisette. */
static NSString *login_client_info(void)
{
	if (remote_ready()) {
		id v = g_remote_headers[@"X-MMe-Client-Info"]; /* the v1 JSON key is X-MMe (confirmed live) */
		if ([v isKindOfClass:[NSString class]] && [(NSString *)v length] > 0) {
			return (NSString *)v;
		}
	}
	return @(kClientInfo);
}

static NSString *login_user_agent(void)
{
	if (remote_ready()) {
		id v = g_remote_headers[@"user_agent"];
		if ([v isKindOfClass:[NSString class]] && [(NSString *)v length] > 0) {
			return (NSString *)v;
		}
	}
	return @(kUserAgent);
}

static NSString *login_device_id(void)
{
	if (remote_ready()) {
		id v = g_remote_headers[@"X-Mme-Device-Id"];
		if ([v isKindOfClass:[NSString class]] && [(NSString *)v length] > 0) {
			return (NSString *)v;
		}
	}
	return persistent_device_id();
}

static NSString *login_lu(void)
{
	if (remote_ready()) {
		id v = g_remote_headers[@"X-Apple-I-MD-LU"];
		if ([v isKindOfClass:[NSString class]] && [(NSString *)v length] > 0) {
			return (NSString *)v;
		}
	}
	return local_user_hash();
}

static NSString *
keys_of(NSDictionary *dictionary)
{
	return [[[dictionary allKeys] sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@","];
}

/* GSA's plists carry these blobs either as <data> or as a Base64 <string>; apple-auth's
 * binary_field() accepts both. This fork saw midStartProvisioning return spim as a string. */
static NSData *
binary_field(NSDictionary *dictionary, NSString *key)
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

/* Minimal plist-over-HTTPS client, written from scratch against Foundation (not apple-auth's own
 * HTTP/plist code, which this fork did not vendor; see the top-of-file comment). Synchronous: the
 * methods this file hooks are already answered off the main thread by their real callers. */
struct HttpError : std::runtime_error {
	using std::runtime_error::runtime_error;
};

/* Headers of the last response through request_plist (fairplay-51: the syncMachine Set-Cookie has to
 * reach the retried srp-init, and akd's own session may not share the cookie jar).
 * fairplay-125b: also kept per-thread via NSThreadDictionary (thread_local does not compile
 * under ARC for __strong) -- the store sync reads its OWN response headers right after its POST,
 * so a concurrent request_plist on another thread cannot overwrite the RP check (review BAIXA-1).
 * The global above stays for the legacy readers. */
static NSDictionary *last_plist_response_headers;
static NSString *const kTlsLastPlistHeadersKey = @"hakios.lastPlistResponseHeaders";
static NSDictionary *tls_last_plist_response_headers(void)
{
	return [[NSThread currentThread].threadDictionary objectForKey:kTlsLastPlistHeadersKey];
}

/* fairplay-120: one continuous probe session (ephemeral config), shared by the RP/SP
 * probes and the otp/1.5/finish step of the same chain, like the validated host session. */
static NSURLSession *native_probe_session(void);

NSDictionary *
request_plist(NSString *url, NSDictionary *body, NSDictionary<NSString *, NSString *> *headers)
{
	if (![url hasPrefix:@"https://"] || ![[NSURL URLWithString:url].host hasSuffix:@".apple.com"]) {
		throw HttpError("refusing a non-apple.com endpoint");
	}
	NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:url]];

	for (NSString *name in headers) {
		[request setValue:headers[name] forHTTPHeaderField:name];
	}
	if (body != nil) {
		NSError *error = nil;
		NSData *plist = [NSPropertyListSerialization dataWithPropertyList:body
		                                                            format:NSPropertyListXMLFormat_v1_0
		                                                           options:0
		                                                             error:&error];
		if (plist == nil) {
			throw HttpError(std_string([NSString stringWithFormat:@"encoding the request: %@", error]));
		}
		request.HTTPMethod = @"POST";
		request.HTTPBody = plist;
	}
	__block NSData *responseBody = nil;
	__block NSInteger status = 0;
	__block NSError *transportError = nil;
	__block NSDictionary *responseHeaders = nil;
	dispatch_semaphore_t done = dispatch_semaphore_create(0);
	/* fairplay-120: the otp/1.5/finish step of the reactive chain rides the same continuous
	 * probe session as the RP/SP probes; every other plist caller keeps sharedSession. */
	NSURL *requestURL = [NSURL URLWithString:url];
	/* fairplay-123 (re-review): prefix match covers BOTH otp steps of the reactive chain
	 * (/otp/1.5/finish and /otp/1.5/sync) on the continuous probe session; every other
	 * plist caller keeps sharedSession. */
	NSURLSession *session = ([requestURL.host isEqualToString:@"auth.itunes.apple.com"] &&
	                         [requestURL.path hasPrefix:@"/auth/v1/otp/1.5/"])
	                          ? native_probe_session()
	                          : [NSURLSession sharedSession];
	NSURLSessionDataTask *task =
	    [session dataTaskWithRequest:request
	                                     completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
		                                     responseBody = data;
		                                     transportError = error;
		                                     if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
			                                     status = ((NSHTTPURLResponse *)response).statusCode;
			                                     responseHeaders = ((NSHTTPURLResponse *)response).allHeaderFields;
		                                     }
		                                     dispatch_semaphore_signal(done);
	                                     }];
	[task resume];
	if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_SEC)) != 0) {
		throw HttpError("timed out");
	}
	if (transportError != nil) {
		throw HttpError(std_string([transportError localizedDescription]));
	}
	if (status != 200) {
		throw HttpError("HTTP " + std::to_string((long)status));
	}
	id plist = [NSPropertyListSerialization propertyListWithData:responseBody options:0 format:nil error:nil];
	if (![plist isKindOfClass:[NSDictionary class]]) {
		throw HttpError("the response was not a plist dictionary");
	}
	last_plist_response_headers = responseHeaders;
	[[NSThread currentThread].threadDictionary setObject:(responseHeaders ?: @{})
	                                                 forKey:kTlsLastPlistHeadersKey];
	return plist;
}

NSDictionary<NSString *, NSString *> *
device_headers(void)
{
	NSString *clientInfo = @(kClientInfo);
	NSDateFormatter *formatter = [NSDateFormatter new];

	formatter.dateFormat = @"yyyy-MM-dd'T'HH:mm:ss'Z'";
	formatter.timeZone = [NSTimeZone timeZoneWithAbbreviation:@"UTC"];
	return @{
		@"User-Agent" : @(kUserAgent),
		@"Content-Type" : @"application/x-www-form-urlencoded",
		@"X-Apple-Client-App-Name" : @(kAppName),
		@"X-Mme-Device-Id" : persistent_device_id(),
		@"X-Apple-I-MD-LU" : local_user_hash(),
		@"X-MMe-Client-Info" : clientInfo,
		@"X-Apple-I-Client-Time" : [formatter stringFromDate:[NSDate date]],
		@"X-Apple-I-TimeZone" : @"UTC",
		@"X-Apple-Locale" : @"en_US",
		@"X-Apple-I-SRL-NO" : @(kSerialNumber),
	};
}

/* The synthetic store GUID (12 hex) written by store_identity in identity.json; used as the "guid"
 * of the Store AMD finish call (the same value AMSDevice.deviceGUID and kbsync use). */
static NSString *
store_guid(void)
{
	FILE *file = std::fopen(kIdentityFile, "rb");
	if (file == nullptr) return nil;
	char buffer[4096];
	const std::size_t length = std::fread(buffer, 1, sizeof(buffer) - 1, file);
	std::fclose(file);
	buffer[length] = 0;
	const char *key = "\"store_guid\"";
	const char *at = std::strstr(buffer, key);
	if (at == nullptr) return nil;
	at += std::strlen(key);
	while (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r' || *at == ':') at++;
	if (*at != '"') return nil;
	at++;
	const char *end = std::strchr(at, '"');
	if (end == nullptr || end - at != 12) return nil;
	for (const char *p = at; p < end; p++) {
		if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F'))) return nil;
	}
	return [[NSString alloc] initWithBytes:at length:12 encoding:NSUTF8StringEncoding];
}

/*
 * Caches the provisioned Profile, in memory for this process's lifetime (a cold restart provisions
 * again; file-backed caching, the way apple-auth's own Client does it, is not done here yet -- see
 * docs/troika/FAIRPLAY-APPSTORE.md).
 */
static NSString *keys_or_dash(id dictionary); /* definition is below, after the AIASSession hooks */
static id dict_get_ci(id dictionary, NSString *key); /* same: definition is below */

class AnisetteProvider {
  public:
	static AnisetteProvider &shared()
	{
		static AnisetteProvider instance;
		return instance;
	}

	struct Headers {
		std::string one_time_password;
		std::string machine_id;
		std::uint64_t routing_info;
	};

	Headers headers()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (remote_ready()) {
			NSString *md = g_remote_headers[@"X-Apple-I-MD"];
			NSString *mid = g_remote_headers[@"X-Apple-I-MD-M"];
			NSString *rinfo = g_remote_headers[@"X-Apple-I-MD-RINFO"];
			return {std::string(md.UTF8String), std::string(mid.UTF8String),
			        static_cast<std::uint64_t>([rinfo longLongValue])};
		}
		ensure_provisioned();
		const auto seconds = static_cast<std::int64_t>([[NSDate date] timeIntervalSince1970]);
		const auto counter = apple_auth::time_counter(seconds);
		return {profile_->otp_header(counter), profile_->machine_id_header(), routing_info_};
	}

	struct StoreHeaders {
		std::string one_time_password;
		std::string machine_id;
	};

	StoreHeaders store_headers()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		ensure_store_provisioned();
		const auto seconds = static_cast<std::int64_t>([[NSDate date] timeIntervalSince1970]);
		const auto counter = apple_auth::time_counter(seconds);
		return {store_profile_->otp_header(counter), store_profile_->machine_id_header()};
	}

	/*
	 * fairplay-116: ensure_store_provisioned() above self-starts its own SPIM/session via the bag's
	 * amd-finish-provisioning, independent of any particular auth/v1/native attempt -- that profile
	 * does not answer the challenge THIS attempt's own AMD-Action::SP carries, which is why
	 * fairplay-109b/114 got an empty reply on-device even though the body+signature were right.
	 * fairplay-115 proved, with a real account and a real 2FA code, that the working sequence is
	 * reactive: probe native first with no stale X-Apple-I-MD and X-Apple-Amd headers, then answer
	 * the SP challenge (x-apple-amd-data, a 347-byte SPIM) via this exact otp/1.5/finish exchange,
	 * and only then retry native with the resulting profile's headers. This mirrors
	 * core/tools/native-provision-probe.mm's already-proven logic (fairplay-111/113), run in-process
	 * instead of as a subprocess, so the real accountsd request itself carries the fresh headers.
	 */
	StoreHeaders store_headers_from_challenge(NSData *challenge, NSString *guid)
	{
		/* fairplay-120 (re-review): do NOT hold mutex_ across the synchronous finish
		 * network call -- that blocked every other anisette caller for up to 30s and risked
		 * reentrancy. The lock now only guards the store_profile_ assignment at the end;
		 * `session`/`hw` are locals, so concurrent finishes cannot corrupt each other. */
		if (challenge == nil || challenge.length != 347) {
			throw HttpError("SP challenge is " +
			                std::to_string(challenge != nil ? (long)challenge.length : -1) +
			                " bytes, need 347 (SPIM)");
		}
		/* fairplay-120-fix (device log, 2027-01-01): the guid in the ORIGINAL accountsd body
		 * is the AuthKit device identifier the stock client put there -- on device it is NOT
		 * the 12-hex store_guid, so gating the finish on it threw "guid must be 12 hex" twice
		 * and no AMD headers were ever produced. The finish/kbsync hardware must instead be
		 * the persistent 12-hex store_guid (identity.json, the same value AMSDevice.deviceGUID
		 * answers and the validated host chain derives from). The body guid is left untouched:
		 * rewriting it here would change the signed body the real attempt sends. Log only the
		 * body guid's length/class -- never its value. */
		NSString *persistentGuid = store_guid();
		if (persistentGuid == nil || persistentGuid.length != 12) {
			throw HttpError("store_headers_from_challenge: no persistent 12-hex store_guid");
		}
		bool bodyGuidIsStoreGuid = (guid != nil && [guid isEqualToString:persistentGuid]);
		say("store AMD: body guid matches persistent store_guid=%d (body len=%lu, class=%s)",
		    bodyGuidIsStoreGuid ? 1 : 0,
		    (unsigned long)(guid != nil ? guid.length : 0),
		    guid != nil && guid.length > 0 && [guid rangeOfCharacterFromSet:[[NSCharacterSet alphanumericCharacterSet] invertedSet]].location == NSNotFound &&
		    [guid componentsSeparatedByString:@"-"].count == 1 ? "plain" : "other");
		apple_auth::HardwareId hw{};
		{
			const char *hex = persistentGuid.UTF8String;
			for (size_t i = 0; i < 6; ++i) {
				unsigned int byte = 0;
				if (std::sscanf(hex + i * 2, "%2x", &byte) != 1) {
					throw HttpError("store_headers_from_challenge: persistent guid is not hex");
				}
				hw[i] = static_cast<std::uint8_t>(byte);
			}
		}
		apple_auth::ProvisioningSession session(
		    bytes_of(challenge), hw, static_cast<std::uint32_t>([[NSDate date] timeIntervalSince1970]),
		    apple_auth::ProfileKind::store);
		const std::string request64 = apple_auth::base64(session.request());
		NSString *clientData = [[NSString alloc] initWithBytes:request64.data()
		                                                 length:request64.size()
		                                               encoding:NSUTF8StringEncoding];
		/* fairplay-120: validated payload is {clientData, kbsync} -- no guid key; kbsync is
		 * generate_kbsync(ds_id=^0, hardware6) base64, same as ipatool's SP step. */
		const auto kbsync = apple_auth::generate_kbsync(~(std::uint64_t)0, apple_auth::ByteView(hw.data(), 6));
		NSString *kbsync64 = @(apple_auth::base64(kbsync).c_str());
		NSDictionary *finishReply = request_plist(
		    @"https://auth.itunes.apple.com/auth/v1/otp/1.5/finish", @{@"clientData" : clientData, @"kbsync" : kbsync64},
		    @{@"User-Agent" : @(kIpatoolAgent), @"Content-Type" : @"application/x-apple-plist",
		      @"Accept" : @"*/*"});
		NSDictionary *finish = [finishReply[@"Response"] isKindOfClass:[NSDictionary class]]
		                           ? finishReply[@"Response"]
		                           : finishReply;
		NSData *trust = binary_field(finish, @"transportKey");
		NSData *ptm = binary_field(finish, @"settingInfo");
		if (trust.length != 16 || ptm == nil) {
			throw HttpError("otp/1.5/finish answered without transportKey/settingInfo (keys: " +
			                std_string(keys_of(finish)) + ")");
		}
		apple_auth::Block trustKey{};
		[trust getBytes:trustKey.data() length:16];
		StoreHeaders result;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			store_profile_ = session.finish(bytes_of(ptm), trustKey);
			const auto seconds = static_cast<std::int64_t>([[NSDate date] timeIntervalSince1970]);
			const auto counter = apple_auth::time_counter(seconds);
			result = {store_profile_->otp_header(counter), store_profile_->machine_id_header()};
		}
		say("store AMD: SP challenge answered reactively (fairplay-116), profile persisted for "
		    "this process");
		return result;
	}


	/*
	 * fairplay-123: Store SM (sync) -- a NEW binding, not the GSA resync() above. The server's
	 * post-SP SM carries a 32-byte SIM in x-apple-amd-data; AdiSynchronize over the PERSISTED store
	 * profile (store_profile_, minted by the SP+finish step) produces the clientData for the bag's
	 * amd-sync-machine endpoint, with body {clientData, machineId, dsId}. dsId comes from the real
	 * accountsd request's X-DSID header when present (never logged); without it we do not invent
	 * one. Response handling follows the reference hierarchy: an RP action on the sync reply means
	 * erase + reprovision from SP (signalled to the caller); anything else keeps the synced profile
	 * and re-sends the attempt. syncState: a fresh blob on an ACCEPTED reply is persisted and echoed
	 * on later syncs; a refused reply keeps the previous state. The mutex is NOT held
	 * across the network call (same rule as the SP finish); a per-SIM guard prevents re-sync loops.
	 */
	struct StoreSyncResult {
		bool needs_reprovision = false; /* sync reply said RP: erase profile, redo SP */
		bool synced = false;
	};

	StoreSyncResult store_sync_from_challenge(NSData *sim, NSString *dsid)
	{
		StoreSyncResult out;
		if (sim == nil || sim.length != 32) {
			throw HttpError("store SM: challenge is " +
			                std::to_string(sim != nil ? (long)sim.length : -1) +
			                " bytes, need 32 (SIM)");
		}
		if (dsid == nil || dsid.length == 0) {
			throw HttpError("store SM: no dsId on the real request (X-DSID absent); not inventing one");
		}
		/* Snapshot the store profile (Profile copies are cheap shared_ptrs) without holding the
		 * lock across the network; bail if this exact SIM was already synced. */
		std::optional<apple_auth::Profile> profile;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			if (last_store_synced_sim_ != nil && [last_store_synced_sim_ isEqualToData:sim]) {
				say("store SM: this SIM was already synced; skipping duplicate sync");
				out.synced = true;
				return out;
			}
			profile = store_profile_;
		}
		if (!profile.has_value()) {
			throw HttpError("store SM: no store profile provisioned yet (run SP first)");
		}
		/* Live bag for the sync endpoint (same fetch as ensure_store_provisioned's finish). */
		NSDictionary *bag = request_plist(@"https://init.itunes.apple.com/bag.xml?ix=6", nil,
		                                   @{@"User-Agent" : @(kStoreAgent), @"Accept-Language" : @"en-US"});
		if ([bag[@"urlBag"] isKindOfClass:[NSDictionary class]]) {
			bag = bag[@"urlBag"];
		}
		NSString *amdSync = bag[@"amd-sync-machine"];
		if (![amdSync isKindOfClass:[NSString class]] || amdSync.length == 0) {
			throw HttpError("bag has no amd-sync-machine (keys: " + std_string(keys_of(bag)) + ")");
		}
		const auto *sim_bytes = static_cast<const std::uint8_t *>(sim.bytes);
		apple_auth::Bytes challenge(sim_bytes, sim_bytes + sim.length);
		const auto seconds = static_cast<std::uint32_t>([[NSDate date] timeIntervalSince1970]);
		apple_auth::Bytes srm = profile->synchronize(challenge, seconds);
		NSString *clientData = @(apple_auth::base64(srm).c_str());
		NSString *machineId = @(apple_auth::base64(profile->machine_id()).c_str());
		/* fairplay-125b: reference sends dsId in body AND as X-Dsid header when it is a real dsId
		 * (never the anonymous sentinel); ours is always a real value here (absent -> throw above). */
		NSMutableDictionary *syncBody = [@{@"clientData" : clientData, @"machineId" : machineId, @"dsId" : dsid} mutableCopy];
		{ std::lock_guard<std::mutex> lock(mutex_); if (last_store_sync_state_ != nil) syncBody[@"syncState"] = last_store_sync_state_; }
		NSDictionary *syncReply = request_plist(
		    amdSync, syncBody,
		    @{@"User-Agent" : @(kIpatoolAgent), @"Content-Type" : @"application/x-apple-plist",
		      @"Accept" : @"*/*", @"X-Dsid" : dsid});
		NSDictionary *sync = [syncReply[@"Response"] isKindOfClass:[NSDictionary class]]
		                       ? syncReply[@"Response"] : syncReply;
		if (![sync isKindOfClass:[NSDictionary class]]) {
			throw HttpError("amd-sync-machine answered without a dictionary");
		}
		/* fairplay-125b: RP (header or AMD-Action::RP in body) = erase + reprovision. Any other
		 * failureType/customerMessage (not an AMD action) is a REFUSAL -- distinct from synced:
		 * do not mark the SIM synced and do not claim success. Headers come from the thread-local
		 * copy of THIS call's response, never the shared global (which concurrent calls overwrite).
		 * The reply's syncState (when present) is persisted and echoed on later syncs. */
		id syncAction = dict_get_ci(tls_last_plist_response_headers(), @"x-apple-amd-action");
		id syncMsg = sync[@"customerMessage"];
		id syncFail = sync[@"failureType"];
		id newSyncState = sync[@"syncState"];
		/* fairplay-125c (device 125b): the store sync answer can carry RP AS the syncState value
		 * itself (230-byte plist => value is ~1-2 chars, not an opaque blob) -- the header/body
		 * checks above never see it, so it used to fall into accepted/synced. Compare literally
		 * (case-insensitive like the header path); log only length, never the value. */
		bool syncState_says_rp = [newSyncState isKindOfClass:[NSString class]] &&
		                        [(NSString *)newSyncState caseInsensitiveCompare:@"RP"] == NSOrderedSame;
		unsigned long syncState_len = [newSyncState isKindOfClass:[NSString class]] ? [(NSString *)newSyncState length]
		                        : ([newSyncState isKindOfClass:[NSData class]] ? [(NSData *)newSyncState length] : 0);
		/* fairplay-125c: literal validated form AMD-Action::RP only -- the loose two-substring
		 * match could false-positive on a refusal mentioning both tokens and erase a valid
		 * profile. Header RP (exact compare above) remains the other path. */
		bool body_says_rp = [syncMsg isKindOfClass:[NSString class]] &&
		                    [syncMsg rangeOfString:@"AMD-Action::RP" options:NSCaseInsensitiveSearch].location != NSNotFound;
		bool says_rp = ([syncAction isKindOfClass:[NSString class]] &&
		                [syncAction caseInsensitiveCompare:@"RP"] == NSOrderedSame) || body_says_rp || syncState_says_rp;
		bool body_is_action = [syncMsg isKindOfClass:[NSString class]] &&
		                      [syncMsg rangeOfString:@"AMD-Action" options:NSCaseInsensitiveSearch].location != NSNotFound;
		bool refused = !says_rp && !body_is_action &&
		               (([syncFail isKindOfClass:[NSString class]] && [(NSString *)syncFail length] > 0) ||
		                ([syncMsg isKindOfClass:[NSString class]] && [(NSString *)syncMsg length] > 0));
		{
			std::lock_guard<std::mutex> lock(mutex_);
			if (says_rp) {
				store_profile_.reset();
				last_store_synced_sim_ = nil;
				last_store_sync_state_ = nil;
			} else if (refused) {
				/* keep profile + previous syncState; do NOT mark this SIM synced */
			} else {
				last_store_synced_sim_ = [sim copy];
				if ([newSyncState isKindOfClass:[NSString class]] || [newSyncState isKindOfClass:[NSData class]]) {
					last_store_sync_state_ = [newSyncState copy];
				}
			}
		}
		out.needs_reprovision = says_rp;
		out.synced = !says_rp && !refused;
		say("store AMD: SM sync answered (reply keys=%s, needs_reprovision=%d, refused=%d, syncState_present=%d, syncState_len=%lu)",
		    keys_of(sync).UTF8String, says_rp ? 1 : 0, refused ? 1 : 0, newSyncState != nil ? 1 : 0, syncState_len);
		return out;
	}

	/* Anisette resynchronisation: GSA answers srp-init with ec=-22421 / hsc=434 and a 32-byte SIM
	 * challenge in Status.X-Apple-I-MD-DATA when the machine's anisette is out of sync. apple-auth
	 * 0.1.7's Profile::synchronize builds the ADISynchronize SRM (adapted from hyperion-cs/Appleseum)
	 * and midSyncMachine accepts it; the server then updates the machine's state (possibly a new
	 * routing info) and the sign-in retry proceeds. A successful sync is not repeated within 60 s:
	 * both the native AKSRPService path and the response hook can ask for it. */
	void resync(NSData *sim)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (remote_ready()) {
			/* The SIM belongs to the remote server's machine; we cannot build its SRM. Refresh the
			 * headers instead (a fresh MD is what the retried init needs) -- with remote anisette the
			 * GSA did not demand a resync at all in the probe. */
			remote_invalidate();
			(void)remote_ready();
			say("resync: remote anisette refreshed instead of midSyncMachine");
			return;
		}
		if (sim != nil && last_synced_sim_ != nil && [sim isEqualToData:last_synced_sim_]) {
			say("resync: skipped, this SIM was already accepted by midSyncMachine");
			return;
		}
		ensure_provisioned();
		if (sim == nil || sim.length != 32) {
			throw HttpError([[NSString stringWithFormat:@"resync: SIM challenge is %lu bytes, need 32",
			                                           (unsigned long)(sim != nil ? sim.length : 0)]
			                    UTF8String]);
		}
		const auto *sim_bytes = static_cast<const std::uint8_t *>(sim.bytes);
		apple_auth::Bytes challenge(sim_bytes, sim_bytes + sim.length);
		const auto seconds = static_cast<std::uint32_t>([[NSDate date] timeIntervalSince1970]);
		apple_auth::Bytes srm = profile_->synchronize(challenge, seconds);
		if (sync_url_.empty()) {
			const auto lookup_headers = device_headers();
			const auto lookup =
			    request_plist(@"https://gsa.apple.com/grandslam/GsService2/lookup", nil, lookup_headers);
			NSDictionary *urls = [lookup isKindOfClass:[NSDictionary class]] ? lookup[@"urls"] : nil;
			NSString *sync = [urls isKindOfClass:[NSDictionary class]] ? urls[@"midSyncMachine"] : nil;
			if (sync == nil) {
				throw HttpError("resync: the lookup response has no midSyncMachine url");
			}
			sync_url_ = std_string(sync);
		}
		say("resync: POST %s", sync_url_.c_str());
		NSString *rinfo = [NSString stringWithFormat:@"%llu", static_cast<unsigned long long>(routing_info_)];
		NSDictionary *body = @{
			@"Header" : @{},
			@"Request" : @{
				@"srm" : @(apple_auth::base64(srm).c_str()),
				@"X-Apple-I-MD-M" : ns(profile_->machine_id_header()),
				@"X-Apple-I-MD-RINFO" : rinfo
			}
		};
		NSDictionary *reply = request_plist(@(sync_url_.c_str()), body, device_headers());
		memset(srm.data(), 0, srm.size());
		id set_cookie = last_plist_response_headers != nil
		                    ? dict_get_ci(last_plist_response_headers, @"Set-Cookie")
		                    : nil;
		if (set_cookie != nil && [set_cookie isKindOfClass:[NSString class]] &&
		    [(NSString *)set_cookie length] > 0) {
			NSArray *sc_cookies = [NSHTTPCookie cookiesWithResponseHeaderFields:@{@"Set-Cookie" : (NSString *)set_cookie}
			                                                              forURL:[NSURL URLWithString:@(sync_url_.c_str())]];
			NSMutableString *names = [NSMutableString string];
			for (NSHTTPCookie *c in sc_cookies) {
				[names appendFormat:@"%@ ", c.name];
			}
			say("resync: syncMachine set cookies (%lu): %s", (unsigned long)[sc_cookies count],
			    names.length > 0 ? names.UTF8String : "(unparsed)");
		} else {
			say("resync: syncMachine set no Set-Cookie");
		}
		NSDictionary *resp = [reply isKindOfClass:[NSDictionary class]] ? reply[@"Response"] : nil;
		NSDictionary *status = [resp isKindOfClass:[NSDictionary class]] ? resp[@"Status"] : nil;
		id ec = [status isKindOfClass:[NSDictionary class]] ? status[@"ec"] : nil;
		/* fairplay-49: keys of what the server answered -- if midSyncMachine returns new anisette
		 * material (MD / MID), the retry has to adopt it and this line will show it. */
		say("resync: midSyncMachine Response keys=[%s] Status keys=[%s] ec=%s",
		    keys_or_dash(resp).UTF8String, keys_or_dash(status).UTF8String,
		    ec != nil ? [[ec description] UTF8String] : "(none)");
		if (ec == nil || [ec intValue] != 0) {
			throw HttpError([[NSString stringWithFormat:@"resync: midSyncMachine rejected (Status: %@)",
			                                           status]
			                    UTF8String]);
		}
		id updated = [resp isKindOfClass:[NSDictionary class]] ? resp[@"X-Apple-I-MD-RINFO"] : nil;
		if ([updated respondsToSelector:@selector(longLongValue)]) {
			routing_info_ = static_cast<std::uint64_t>([updated longLongValue]);
		}
		last_synced_sim_ = [sim copy];
		say("resync: midSyncMachine accepted (ec=0), routing info %llu",
		    static_cast<unsigned long long>(routing_info_));
	}

  private:
	std::mutex mutex_;
	std::optional<apple_auth::Profile> profile_;
	std::optional<apple_auth::Profile> store_profile_;
	std::uint64_t routing_info_ = 0;
	apple_auth::HardwareId hardware_{};
	std::string sync_url_; /* midSyncMachine from the provisioning lookup (anisette resync) */
	id last_store_sync_state_ = nil; /* fairplay-125b: syncState echoed by the last accepted store sync;
	                                  * sent back on later syncs (reference behaviour). Values never logged. */
	NSData *last_store_synced_sim_ = nil; /* fairplay-123: last SIM accepted by the STORE sync (amd-sync-machine);
	                                  * separate from the GSA resync guard below, never shared with it */
	NSData *last_synced_sim_ = nil; /* a SIM already accepted by midSyncMachine: fairplay-49 syncs every
	                                  * distinct challenge and skips only an identical SIM */

	AnisetteProvider()
	{
		/* Binds the (not yet implemented) on-disk profile cache to this install, not to a real
		 * device: any 20 fixed bytes work, since this fork does not export/re-import the file. */
		hardware_.fill(0x52); // 'R', for redwood
	}

	void ensure_provisioned()
	{
		if (profile_.has_value()) {
			return;
		}
		if (remote_ready()) {
			return; /* login anisette comes from the remote Mac; no local mint (no new machine) */
		}
		say("provisioning: starting (no cached profile)");
		const auto headers = device_headers();
		const auto lookup = request_plist(@"https://gsa.apple.com/grandslam/GsService2/lookup", nil, headers);
		NSDictionary *urls = lookup[@"urls"];
		NSString *start = urls[@"midStartProvisioning"];
		NSString *finishUrl = urls[@"midFinishProvisioning"];
		NSString *syncUrl = [urls isKindOfClass:[NSDictionary class]] ? urls[@"midSyncMachine"] : nil;
		if (syncUrl != nil) {
			sync_url_ = std_string(syncUrl);
		}

		if (start == nil || finishUrl == nil) {
			throw HttpError("the lookup response had no provisioning URLs (keys: " +
			                std_string(keys_of(lookup)) + ")");
		}
		NSDictionary *startReply = request_plist(
		    start, @{@"Header" : @{}, @"Request" : @{}}, headers);
		say("midStartProvisioning reply keys: %s", keys_of(startReply).UTF8String);
		NSDictionary *started = startReply[@"Response"];
		if (![started isKindOfClass:[NSDictionary class]]) {
			throw HttpError("midStartProvisioning had no Response dictionary (keys: " +
			                std_string(keys_of(startReply)) + ")");
		}
		NSData *spim = binary_field(started, @"spim");
		if (spim == nil) {
			NSString *status = [[started objectForKey:@"Status"] description];
			throw HttpError("midStartProvisioning did not return spim (Response keys: " +
			                std_string(keys_of(started)) + "; Status: " +
			                std_string(status ?: @"(none)") + ")");
		}
		apple_auth::ProvisioningSession session(bytes_of(spim), hardware_,
		                                        static_cast<std::uint32_t>([[NSDate date] timeIntervalSince1970]),
		                                        apple_auth::ProfilePlatform::mac);
		NSData *cpim = [NSData
		    dataWithBytes:apple_auth::base64(session.request()).data()
		           length:apple_auth::base64(session.request()).size()];
		NSDictionary *finished = request_plist(
		    finishUrl, @{@"Header" : @{}, @"Request" : @{@"cpim" : [[NSString alloc]
		                                                   initWithData:cpim
		                                                       encoding:NSUTF8StringEncoding]}},
		    headers)[@"Response"];
		NSData *trust = binary_field(finished, @"tk");
		NSData *ptm = binary_field(finished, @"ptm");
		NSString *routing = finished[@"X-Apple-I-MD-RINFO"];

		if (trust.length != 16 || ptm == nil || routing == nil) {
			throw HttpError("midFinishProvisioning answered without tk/ptm/routing info (Response keys: " +
			                std_string(keys_of(finished)) + "; Status: " +
			                std_string([[finished objectForKey:@"Status"] description] ?: @"(none)") + ")");
		}
		apple_auth::Block trustKey{};
		[trust getBytes:trustKey.data() length:16];
		profile_ = session.finish(bytes_of(ptm), trustKey);
		routing_info_ = static_cast<std::uint64_t>(routing.longLongValue);
		say("provisioning: done, routing info %llu", (unsigned long long)routing_info_);
	}

	void ensure_store_provisioned()
	{
		if (store_profile_.has_value()) {
			return;
		}
		say("store AMD provisioning: starting (no cached profile)");
		/* The bag names amd-finish-provisioning; its base is init.itunes.apple.com/bag.xml?ix=6. */
		NSDictionary *bag = request_plist(@"https://init.itunes.apple.com/bag.xml?ix=6", nil,
		                                   @{@"User-Agent" : @(kStoreAgent), @"Accept-Language" : @"en-US"});
		if ([bag[@"urlBag"] isKindOfClass:[NSDictionary class]]) {
			bag = bag[@"urlBag"];
		}
		NSString *amdFinish = bag[@"amd-finish-provisioning"];
		if (![amdFinish isKindOfClass:[NSString class]] || amdFinish.length == 0) {
			throw HttpError("bag has no amd-finish-provisioning (keys: " + std_string(keys_of(bag)) + ")");
		}
		const auto headers = device_headers();
		const auto lookup = request_plist(@"https://gsa.apple.com/grandslam/GsService2/lookup", nil, headers);
		NSString *start = lookup[@"urls"][@"midStartProvisioning"];
		if (![start isKindOfClass:[NSString class]] || start.length == 0) {
			throw HttpError("store lookup had no midStartProvisioning");
		}
		NSDictionary *startReply = request_plist(start, @{@"Header" : @{}, @"Request" : @{}}, headers);
		NSDictionary *started = startReply[@"Response"];
		NSData *spim = [started isKindOfClass:[NSDictionary class]] ? binary_field(started, @"spim") : nil;
		if (spim == nil) {
			throw HttpError("store midStartProvisioning returned no spim");
		}
		apple_auth::ProvisioningSession session(bytes_of(spim), hardware_,
		                                        static_cast<std::uint32_t>([[NSDate date] timeIntervalSince1970]),
		                                        apple_auth::ProfileKind::store);
		NSString *guid = store_guid();
		if (guid == nil) {
			throw HttpError("store provisioning: no store_guid in identity.json");
		}
		const std::string request64 = apple_auth::base64(session.request());
		NSString *clientData = [[NSString alloc] initWithBytes:request64.data()
		                                               length:request64.size()
		                                             encoding:NSUTF8StringEncoding];
		NSDictionary *finishReply = request_plist(
		    amdFinish, @{@"clientData" : clientData, @"guid" : guid},
		    @{@"User-Agent" : @(kStoreAgent), @"Content-Type" : @"application/x-apple-plist",
		      @"Accept-Language" : @"en-US"});
		/* The live amd-finish-provisioning answers transportKey/settingInfo at the top level of the
		 * plist (measured 2026-12-30 by core/tools/store-amd-host-test.sh); accept a Response wrapper too. */
		NSDictionary *finish = [finishReply[@"Response"] isKindOfClass:[NSDictionary class]] ? finishReply[@"Response"] : finishReply;
		if (![finish isKindOfClass:[NSDictionary class]]) {
			throw HttpError("amd-finish-provisioning had no dictionary");
		}
		NSData *trust = binary_field(finish, @"transportKey");
		NSData *ptm = binary_field(finish, @"settingInfo");
		if (trust.length != 16 || ptm == nil) {
			throw HttpError("amd-finish-provisioning answered without transportKey/settingInfo (Response keys: " +
			                std_string(keys_of(finish)) + "; Status: " +
			                std_string([[finish objectForKey:@"Status"] description] ?: @"(none)") + ")");
		}
		apple_auth::Block trustKey{};
		[trust getBytes:trustKey.data() length:16];
		store_profile_ = session.finish(bytes_of(ptm), trustKey);
		say("store AMD provisioning: done");
	}
};

/* Put ours in the place of a method, keeping the one that was there, as inject.c's own `watch`. */
IMP
swizzle(const char *class_name, const char *selector, IMP ours)
{
	Class cls = objc_getClass(class_name);
	SEL sel = sel_registerName(selector);
	Method method = cls ? class_getInstanceMethod(cls, sel) : NULL;

	if (method == NULL) {
		say("[%s %s] not found: left alone", class_name, selector);
		return NULL;
	}
	return method_setImplementation(method, ours);
}

static void (*original_fetch_async)(id, SEL, BOOL, id);
static id (*original_fetch_sync)(id, SEL, BOOL, id *);

id
make_anisette_data(const AnisetteProvider::Headers &headers)
{
	Class cls = objc_getClass("AKAnisetteData");
	id object = cls ? ((id (*)(id, SEL))objc_msgSend)(((id (*)(id, SEL))objc_msgSend)((id)cls, sel_registerName("alloc")),
	                                                   sel_registerName("init"))
	                 : nil;

	if (object == nil) {
		return nil;
	}
	((void (*)(id, SEL, id))objc_msgSend)(object, sel_registerName("setOneTimePassword:"), ns(headers.one_time_password));
	((void (*)(id, SEL, id))objc_msgSend)(object, sel_registerName("setMachineID:"), ns(headers.machine_id));
	((void (*)(id, SEL, unsigned long long))objc_msgSend)(object, sel_registerName("setRoutingInfo:"),
	                                                       headers.routing_info);
	return object;
}

void
our_fetch_async(id self, SEL cmd, BOOL provision, id completion)
{
	(void)self;
	(void)cmd;
	(void)provision;
	void (^block)(id, NSError *) = completion;

	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("fetchAnisetteDataAndProvisionIfNecessary: answered in-process");
		block(make_anisette_data(headers), nil);
	} catch (const std::exception &error) {
		say("fetchAnisetteDataAndProvisionIfNecessary: failed: %s", error.what());
		NSError *ns_error = [NSError errorWithDomain:@"com.hakios.anisette" code:1
		                                     userInfo:@{NSLocalizedDescriptionKey : @(error.what())}];
		block(nil, ns_error);
	}
}

id
our_fetch_sync(id self, SEL cmd, BOOL provision, id *error)
{
	(void)self;
	(void)cmd;
	(void)provision;
	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("fetchAnisetteDataAndProvisionIfNecessary:error: answered in-process");
		return make_anisette_data(headers);
	} catch (const std::exception &exception) {
		say("fetchAnisetteDataAndProvisionIfNecessary:error: failed: %s", exception.what());
		if (error != NULL) {
			*error = [NSError errorWithDomain:@"com.hakios.anisette" code:1
			                          userInfo:@{NSLocalizedDescriptionKey : @(exception.what())}];
		}
		return nil;
	}
}

/*
 * The log of 2026-12-29 08:02 showed the two hooks above installed but never called: AppleMediaServices
 * still failed its own "type: 2" (Store, not GrandSlam) Anisette with -45061. AMS has its own
 * provisioning classes (AMSAnisette, AMSAnisetteProvisionTask) that this file does not reach --
 * not yet reverse-engineered, see docs/troika/FAIRPLAY-APPSTORE.md. These three extra, DSID-scoped
 * entry points (read in the same cache dump) are the next most likely path AMS takes instead of
 * fetchAnisetteDataAndProvisionIfNecessary:; added to measure, not confirmed to be the right one.
 */
void
our_legacy_controller(id self, SEL cmd, id dsid, id completion)
{
	(void)self;
	(void)cmd;
	(void)dsid;
	void (^block)(id, NSError *) = completion;

	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("legacyAnisetteDataForDSID:withCompletion: answered in-process");
		block(make_anisette_data(headers), nil);
	} catch (const std::exception &error) {
		say("legacyAnisetteDataForDSID:withCompletion: failed: %s", error.what());
		block(nil, [NSError errorWithDomain:@"com.hakios.anisette" code:1
		                            userInfo:@{NSLocalizedDescriptionKey : @(error.what())}]);
	}
}

void
our_proxy_fetch(id self, SEL cmd, id context, BOOL provision, id completion)
{
	(void)self;
	(void)cmd;
	(void)context;
	(void)provision;
	void (^block)(id, NSError *) = completion;

	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("fetchAnisetteDataForContext:provisionIfNecessary:withCompletion: answered in-process");
		block(make_anisette_data(headers), nil);
	} catch (const std::exception &error) {
		say("fetchAnisetteDataForContext:provisionIfNecessary:withCompletion: failed: %s", error.what());
		block(nil, [NSError errorWithDomain:@"com.hakios.anisette" code:1
		                            userInfo:@{NSLocalizedDescriptionKey : @(error.what())}]);
	}
}

void
our_proxy_legacy(id self, SEL cmd, id context, id dsid, id completion)
{
	(void)self;
	(void)cmd;
	(void)context;
	(void)dsid;
	void (^block)(id, NSError *) = completion;

	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("legacyAnisetteDataForContext:DSID:withCompletion: answered in-process");
		block(make_anisette_data(headers), nil);
	} catch (const std::exception &error) {
		say("legacyAnisetteDataForContext:DSID:withCompletion: failed: %s", error.what());
		block(nil, [NSError errorWithDomain:@"com.hakios.anisette" code:1
		                            userInfo:@{NSLocalizedDescriptionKey : @(error.what())}]);
	}
}

static id
anisette_failure(id *error, const std::exception &exception)
{
	if (error != NULL) {
		*error = [NSError errorWithDomain:@"com.hakios.anisette"
		                             code:1
		                         userInfo:@{NSLocalizedDescriptionKey : @(exception.what())}];
	}
	return nil;
}

/* The login (GrandSlam/AuthKit) side of AKAnisetteProvisioningController: the classes above answer
 * the two fetch... variants that AMS uses; these answer the rest of the same controller's anisette
 * calls from the one in-process provider, so AuthKit's SRP login does not wait on akd/adid. */
void
our_anisette_data_async(id self, SEL cmd, id completion)
{
	(void)self;
	(void)cmd;
	void (^block)(id, NSError *) = completion;

	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("anisetteDataWithCompletion: answered in-process");
		block(make_anisette_data(headers), nil);
	} catch (const std::exception &error) {
		say("anisetteDataWithCompletion: failed: %s", error.what());
		block(nil, [NSError errorWithDomain:@"com.hakios.anisette" code:1
		                         userInfo:@{NSLocalizedDescriptionKey : @(error.what())}]);
	}
}

static id
our_anisette_data_sync(id self, SEL cmd, id *error)
{
	(void)self;
	(void)cmd;
	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("anisetteDataWithError: answered in-process");
		return make_anisette_data(headers);
	} catch (const std::exception &exception) {
		say("anisetteDataWithError: failed: %s", exception.what());
		return anisette_failure(error, exception);
	}
}

/*
 * The ADI profile is bound to the identity that provisioned it (device_headers(): the synthetic device
 * id from /private/var/hakios-anisette/device-id.txt, the Mac client info, the MD-LU). AuthKit's own
 * GSA requests describe the iPhone instead; without aligning the identity headers Apple answers
 * ec=-80009 "MID is invalid" (fairplay-18/19: AKAuthenticationError -7018). This is the same problem
 * OneiOS documents ("akd adds the password but describes this iPhone, so the server gets two machines
 * in one request") and the fix follows OneiOSGsaIdentity.mm and AppleAuthStore's
 * rw_apply_gsa_identity_to_mreq: align the device-description fields on the sign-in hosts only
 * (gsa.apple.com, gsas.apple.com, idmsa.apple.com), wherever AuthKit writes them. The MD/MD-M/RINFO
 * values are not set here: they come from the anisette hooks below (AKAnisetteData), and this code
 * must not call AnisetteProvider::shared().headers() because AuthKit invokes it while our own
 * provisioning HTTP requests are being built.
 */
static bool
signin_host(NSString *host)
{
	NSString *h = host.lowercaseString;
	return [h isEqualToString:@"gsa.apple.com"] || [h isEqualToString:@"gsas.apple.com"] ||
	       [h isEqualToString:@"idmsa.apple.com"];
}

static void (*original_set_value)(id, SEL, id, id);

static void
set_request_header(id request, id value, NSString *field)
{
	SEL sel = sel_registerName("setValue:forHTTPHeaderField:");
	if (original_set_value != NULL) {
		original_set_value(request, sel, value, field);
	} else {
		((void (*)(id, SEL, id, id))objc_msgSend)(request, sel, value, field);
	}
}

static void
align_auth_request(id request, const char *hook)
{
	if (request == nil || ![request isKindOfClass:[NSMutableURLRequest class]]) {
		return;
	}
	NSMutableURLRequest *mrequest = (NSMutableURLRequest *)request;
	NSURL *url = mrequest.URL;
	if (url == nil || !signin_host(url.host ?: @"")) {
		return;
	}
	NSString *host = url.host ?: @"";
	NSString *path = url.path ?: @"";
	id oldDevice = [mrequest valueForHTTPHeaderField:@"X-Mme-Device-Id"];
	NSString *oldSuffix = @"(none)";
	if ([oldDevice isKindOfClass:[NSString class]] && [(NSString *)oldDevice length] >= 4) {
		oldSuffix = [(NSString *)oldDevice substringFromIndex:[(NSString *)oldDevice length] - 4];
	}
	set_request_header(mrequest, login_device_id(), @"X-Mme-Device-Id");
	set_request_header(mrequest, login_lu(), @"X-Apple-I-MD-LU");
	set_request_header(mrequest, login_client_info(), @"X-MMe-Client-Info");
	set_request_header(mrequest, @(kSerialNumber), @"X-Apple-I-SRL-NO");
	/* User-Agent has to be the one the anisette was minted with (device_headers -> midStart/
	 * finishMachineProvisioning and midSyncMachine all send kUserAgent). Since 2026-10-12 Apple
	 * accepts a GrandSlam sign-in only when User-Agent and X-MMe-Client-Info match the client that
	 * generated the anisette (rileytestut/AltSign PR #61, the reference behind AltStore/SideStore/
	 * iloader); akd's own session UA is the iOS-16.5 CFNetwork one, so leaving it unaligned makes
	 * the srp-init claim a different client than the MD -- the -22421/hsc 434 "environment" family.
	 * X-Apple-Client-App-Name stays AuthKit's (the references mix it between mint and login). */
	set_request_header(mrequest, login_user_agent(), @"User-Agent");
	set_request_header(mrequest, login_device_id(), @"X-Apple-I-Provisioning-Device-Id");
	static int logged = 0;
	if (logged++ < 40) {
		say("%s: auth request %s%s: aligned (was ...%s) to the provisioning identity", hook, host.UTF8String,
		    path.UTF8String, oldSuffix.UTF8String);
	}
}

/* AuthKit writes the device-description headers through NSMutableURLRequest (AuthKit) category methods
 * (ak_addClientInfoHeader, ak_addDeviceUDIDHeader, ak_addLocalUserUUIDHashHeader, ...), some of them
 * after anisetteDataForURLRequest: has already been answered. Wrapping the raw setter makes the last
 * write win on sign-in hosts whatever order those methods run in; the category wrappers below log once
 * per add method. Everything else (App Store/AMS catalog, store fronts, setup) is left untouched. */
static void
our_set_value(id self, SEL cmd, id value, NSString *field)
{
	if (original_set_value != NULL) {
		original_set_value(self, cmd, value, field);
	}
	if (self == nil || ![self isKindOfClass:[NSMutableURLRequest class]] || ![field isKindOfClass:[NSString class]]) {
		return;
	}
	id ours = nil;
	if ([field isEqualToString:@"X-Mme-Device-Id"] || [field isEqualToString:@"X-Apple-I-Provisioning-Device-Id"]) {
		ours = login_device_id();
	} else if ([field isEqualToString:@"X-Apple-I-MD-LU"]) {
		ours = login_lu();
	} else if ([field isEqualToString:@"X-MMe-Client-Info"]) {
		ours = login_client_info();
	} else if ([field isEqualToString:@"X-Apple-I-SRL-NO"]) {
		ours = @(kSerialNumber);
	} else {
		return;
	}
	NSURL *url = [(NSMutableURLRequest *)self URL];
	if (url == nil || !signin_host(url.host ?: @"")) {
		return;
	}
	if (value == nil || ![value isEqual:ours]) {
		original_set_value(self, cmd, ours, field);
	}
}

static void (*original_set_all_headers)(id, SEL, id);
static void
our_set_all_headers(id self, SEL cmd, id fields)
{
	if (original_set_all_headers != NULL) {
		original_set_all_headers(self, cmd, fields);
	}
	align_auth_request(self, "setAllHTTPHeaderFields");
}

/* fairplay-71: the IDMS check-in (gsas.../Gsservice2/postdata) dies without a push token in the
 * body -- proved on the host (fairplay-70): no ptkn -> -800012 "Push token is invalid.", any
 * well-formed 64-hex ptkn -> HTTP 200 {interval:{liveness:86400000}}. If the device's apsd never
 * got a token, akd posts an empty ptkn and the login is reported as failed (forums853158,
 * "Failed to check in with IDMS" -7026). Inject a synthetic ptkn only when the body has none,
 * keep everything else akd wrote, and log what was there either way.
 *
 * fairplay-84 (host, gsa-srp-probe.py GSA_PROBE_POSTDATA=1, real account): forcing the Anisette
 * headers (fairplay-83) did NOT fix the device's empty 200 (confirmed live, fairplay-75b) -- and
 * a new pair of host experiments ruled out `sn` too: the device's own full 18-key body (cdpStatus,
 * circleStatus, clbg, clcg, clhs, dc, dec, dn, event, loc, otStatus, prkgen, prtn, rep, services,
 * ut, plus ptkn/sn) got an empty 200 whether `sn` matched the header's serial or not. The one
 * thing that flips success/failure in every experiment run so far is the BODY's size: the minimal
 * shape (just ptkn+sn) always answers {interval:...}; the rich shape always answers empty. Those
 * extra fields are real iOS subsystem state (iCloud Keychain circle/CDP status, provisioning
 * generation counters, call-log bag generation) that a device freshly booted into RAM every time
 * never accumulates -- akd sends them zeroed/uninitialized, and the server silently drops the
 * check-in instead of erroring. Strip them before the request leaves, keeping only what the host
 * probe proved sufficient (ptkn, and sn if present). */
/* fairplay-88 (host research: majd/ipatool#522/#525): the App Store's native sign-in
 * (auth.itunes.apple.com/auth/v1/native) answers every body/header variant we tried with an
 * identical empty HTTP 200 -- the same symptom ipatool hit until it started sending a SAP-200
 * "X-Apple-ActionSignature" header (SHA1(session_blob||body) + AES128 CBC-MAC, base64). This fork
 * already has that engine working end-to-end against real Apple servers (core/tools/sap-online-
 * host-test.cpp) and a local signer daemon for it, sapd (127.0.0.1:8099, src/sapd.mm), already
 * used by inject_mescal.mm for the App Store catalog (0 verificationFailure there). Reuse sapd's
 * /sign here for the login POST's body too: best-effort (no header at all if sapd is not running
 * or the sign fails), since this is still unconfirmed on-device.
 */
static int
sapd_sign_socket(const void *body, size_t length, NSMutableData **out)
{
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) {
		return -1;
	}
	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_port = htons(8099);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	struct timeval timeout = {5, 0};
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
	if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
		close(fd);
		return -1;
	}
	char header[256];
	int n = snprintf(header, sizeof(header),
	                 "POST /sign HTTP/1.1\r\nHost: 127.0.0.1:8099\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
	                 length);
	struct iovec parts[2] = {{header, (size_t)n}, {(void *)body, length}};
	if (writev(fd, parts, 2) < 0) {
		close(fd);
		return -1;
	}
	NSMutableData *response = [NSMutableData data];
	char chunk[4096];
	for (;;) {
		ssize_t got = recv(fd, chunk, sizeof(chunk), 0);
		if (got <= 0) break;
		[response appendBytes:chunk length:(NSUInteger)got];
	}
	close(fd);
	*out = response;
	return 0;
}

static NSData *
sapd_sign_action(NSData *body)
{
	NSMutableData *response = nil;
	if (sapd_sign_socket(body.bytes, body.length, &response) != 0 || response == nil) {
		return nil;
	}
	const char *bytes = (const char *)response.bytes;
	const NSUInteger length = response.length;
	if (length < 12 || memcmp(bytes, "HTTP/1.1 200", 12) != 0) {
		return nil;
	}
	NSRange crlf2 = [response rangeOfData:[@"\r\n\r\n" dataUsingEncoding:NSUTF8StringEncoding]
	                               options:0 range:NSMakeRange(0, length)];
	if (crlf2.location == NSNotFound) {
		return nil;
	}
	NSUInteger start = crlf2.location + 4;
	return [response subdataWithRange:NSMakeRange(start, length - start)];
}

/* fairplay-116: guards the reactive-provisioning probe below from re-entering itself -- the probe's
 * own NSMutableURLRequest/NSURLSession calls go through these same swizzles (setHTTPBody:,
 * dataTaskWithRequest:completionHandler:), and without this flag that would recurse. */
static thread_local bool g_native_probe_in_flight = false;

struct NativeProbeResult {
	long status = 0;
	NSDictionary *headers = nil;
	NSDictionary *plist = nil;
};

/* A bare, synchronous POST to auth/v1/native with an already-shaped+signed plist body: used only by
 * the reactive RP/SP probe, never by the real login attempt (that one goes out through the
 * original, now-hooked NSMutableURLRequest the real caller built). */
/* fairplay-120: one continuous probe session (its own ephemeral configuration, so the
 * RP -> SP -> finish -> retry steps share cookies/proxy state like the validated host
 * chain, instead of the process-shared session the standalone probe used). */
static NSURLSession *native_probe_session(void)
{
	static NSURLSession *session = nil;
	static dispatch_once_t once;
	dispatch_once(&once, ^{
		NSURLSessionConfiguration *cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
		cfg.connectionProxyDictionary = @{};
		cfg.URLCache = nil;
		cfg.requestCachePolicy = NSURLRequestReloadIgnoringCacheData;
		session = [NSURLSession sessionWithConfiguration:cfg];
		/* fairplay-120: ephemeral config keeps cookie storage in memory for this process only;
		 * with no URLCache and reload-ignoring-cache, responses are not replayed from disk. */
	});
	return session;
}

/* fairplay-120 (re-review): RAII so an exception mid-probe can never leave the
 * reentrancy flag set for the rest of the thread's life (which would silently
 * disable both the body rewrite and the final strip). */
struct NativeProbeGuard {
	~NativeProbeGuard() { g_native_probe_in_flight = false; }
};

static NativeProbeResult
post_native_signed(NSData *bodyPlist, NSDictionary *extraHeaders)
{
	NativeProbeResult result;
	NativeProbeGuard probe_guard; (void)probe_guard;
	NSData *signature = sapd_sign_action(bodyPlist);
	NSMutableURLRequest *request =
	    [NSMutableURLRequest requestWithURL:[NSURL URLWithString:@"https://auth.itunes.apple.com/auth/v1/native"]];
	g_native_probe_in_flight = true;
	request.HTTPMethod = @"POST";
	[request setValue:@"application/x-apple-plist" forHTTPHeaderField:@"Content-Type"];
	[request setValue:@(kIpatoolAgent) forHTTPHeaderField:@"User-Agent"];
	/* fairplay-120: client-identity headers the validated chain carries on every native
	 * attempt (fairplay-115 wirelog) -- the probe previously sent none of these. */
	[request setValue:@"me.majd.ipatool" forHTTPHeaderField:@"X-Apple-Client-Application"];
	[request setValue:@"0" forHTTPHeaderField:@"X-Apple-Tz"];
	[request setValue:@"en_US" forHTTPHeaderField:@"X-Apple-Locale"];
	[request setValue:@"Local" forHTTPHeaderField:@"X-Apple-I-TimeZone"];
	[request setValue:@"en" forHTTPHeaderField:@"Accept-Language"];
	for (NSString *field in extraHeaders) {
		[request setValue:extraHeaders[field] forHTTPHeaderField:field];
	}
	if (signature != nil) {
		[request setValue:[signature base64EncodedStringWithOptions:0] forHTTPHeaderField:@"X-Apple-ActionSignature"];
	}
	request.HTTPBody = bodyPlist;
	__block NSData *responseBody = nil;
	__block NSInteger status = 0;
	__block NSDictionary *responseHeaders = nil;
	__block NSError *transportError = nil;
	dispatch_semaphore_t done = dispatch_semaphore_create(0);
	NSURLSessionDataTask *task = [native_probe_session()
	    dataTaskWithRequest:request
	      completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
		      responseBody = data;
		      transportError = error;
		      if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
			      status = ((NSHTTPURLResponse *)response).statusCode;
			      responseHeaders = ((NSHTTPURLResponse *)response).allHeaderFields;
		      }
		      dispatch_semaphore_signal(done);
	      }];
	[task resume];
	bool timed_out = dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_SEC)) != 0;
	g_native_probe_in_flight = false;
	if (timed_out) {
		say("auth/v1/native probe: timed out (fairplay-116)");
		return result;
	}
	if (transportError != nil) {
		say("auth/v1/native probe: transport failed: %s (fairplay-116)",
		    transportError.localizedDescription.UTF8String);
		return result;
	}
	result.status = (long)status;
	result.headers = responseHeaders;
	result.plist = responseBody != nil
	                   ? [NSPropertyListSerialization propertyListWithData:responseBody options:0 format:NULL error:NULL]
	                   : nil;
	return result;
}

static void (*original_set_http_body)(id, SEL, id);
static void
our_set_http_body(id self, SEL cmd, id body)
{
	if (g_native_probe_in_flight) {
		/* our own reactive probe (already minimal, signed, and headered) -- pass through untouched */
		if (original_set_http_body != NULL) {
			original_set_http_body(self, cmd, body);
		}
		return;
	}
	@try {
		if ([self isKindOfClass:[NSMutableURLRequest class]] && [body isKindOfClass:[NSData class]]) {
			NSURL *url = [(NSMutableURLRequest *)self URL];
			if (url != nil && [url.host isEqualToString:@"auth.itunes.apple.com"] &&
			    [url.path containsString:@"/auth/v1/native"]) {
				/* fairplay-109: fairplay-107 (host) found the blocker was the SHAPE of the body, not
				 * the signature -- our device sends 10 fields (passwordSettings/serialNumber/...) as
				 * text/x-xml-plist and the edge answers empty before validating anything; the
				 * ipatool-shape minimal body (6 fields, application/x-apple-plist) got a real
				 * AMD-Action::SM response on the host. Rewrite to that shape here, then sign it. */
				id plist = [NSPropertyListSerialization propertyListWithData:body options:0 format:NULL error:NULL];
				id appleId = [plist isKindOfClass:[NSDictionary class]] ? dict_get_ci(plist, @"appleId") : nil;
				id guid = [plist isKindOfClass:[NSDictionary class]] ? dict_get_ci(plist, @"guid") : nil;
				id password = [plist isKindOfClass:[NSDictionary class]] ? dict_get_ci(plist, @"password") : nil;
				if ([appleId isKindOfClass:[NSString class]] && [guid isKindOfClass:[NSString class]] &&
				    [password isKindOfClass:[NSString class]]) {
					/* fairplay-122 (Option A, decided with the maintainer): rewrite the body's
					 * guid to the persistent 12-hex store_guid BEFORE serializing/signing, so body,
					 * SAP session, kbsync and finish all bind one hardware identity -- the validated
					 * host chain (fairplay-115) has exactly one guid everywhere (synthetic but
					 * consistent). Without a persistent guid we keep the original field and log it;
					 * we never invent an identity. The finish already derives from store_guid(), so
					 * after this the log line in store_headers_from_challenge should read matches=1. */
					NSString *persistentGuid = store_guid();
					id bodyGuid = guid;
					if (persistentGuid != nil && persistentGuid.length == 12) {
						bodyGuid = persistentGuid;
						say("auth/v1/native: body guid rewritten to persistent store_guid "
						    "(was len=%lu, fairplay-122)", (unsigned long)[guid length]);
					} else {
						say("auth/v1/native: no persistent store_guid; keeping original body guid "
						    "(len=%lu, fairplay-122)", (unsigned long)[guid length]);
					}
					/* fairplay-120: the wire-validated body (fairplay-115) is the full
					 * AppleMediaServices shape (11 fields), NOT the 6-field minimum -- the
					 * 6-field body reaches SP on a probe but is not what the authenticated
					 * attempts carried. Types copied from the validated wirelog. */
					NSDictionary *minimal = @{
						@"appleId" : appleId,
						@"attempt" : @"1",
						@"createSession" : @YES,
						@"credentialSource" : @0,
						@"deviceOffersCheck" : @"true",
						@"guid" : bodyGuid,
						@"isSilentAuthentication" : @NO,
						@"password" : password,
						@"passwordSettings" : @{@"free" : @"always", @"paid" : @"always"},
						@"rmp" : @"0",
						@"why" : @"signIn",
					};
					NSData *rewritten = [NSPropertyListSerialization dataWithPropertyList:minimal
					    format:NSPropertyListXMLFormat_v1_0 options:0 error:NULL];
					if (rewritten != nil) {
						say("auth/v1/native: body rewritten to ipatool shape (%lu -> %lu bytes, fairplay-109)",
						    (unsigned long)[(NSData *)body length], (unsigned long)rewritten.length);
						body = rewritten;
						[(NSMutableURLRequest *)self setValue:@"application/x-apple-plist"
						                    forHTTPHeaderField:@"Content-Type"];
						[(NSMutableURLRequest *)self setValue:@(kIpatoolAgent) forHTTPHeaderField:@"User-Agent"];

						/* fairplay-120: mirror the validated order (fairplay-115): (1) probe WITH the
						 * stale AMD pair already on self, expecting RP; (2) retry WITHOUT the I-MD trio
						 * (keeping Md-Lu), expecting SP; (3) finish with kbsync; (4) the real attempt then
						 * carries the fresh pair. The old self-started profiles are captured first, then
						 * cleared from self so the real attempt does not double-send them. */
						NSString *staleAmd = [(NSMutableURLRequest *)self valueForHTTPHeaderField:@"X-Apple-Amd"];
						NSString *staleAmdM = [(NSMutableURLRequest *)self valueForHTTPHeaderField:@"X-Apple-Amd-M"];
						NSString *staleMd = [(NSMutableURLRequest *)self valueForHTTPHeaderField:@"X-Apple-I-Md"];
						NSString *staleMdM = [(NSMutableURLRequest *)self valueForHTTPHeaderField:@"X-Apple-I-Md-M"];
						NSString *staleMdR = [(NSMutableURLRequest *)self valueForHTTPHeaderField:@"X-Apple-I-Md-Rinfo"];
						NSString *mdLu = [(NSMutableURLRequest *)self valueForHTTPHeaderField:@"X-Apple-I-Md-Lu"];
						NSString *clientTime = [(NSMutableURLRequest *)self valueForHTTPHeaderField:@"X-Apple-I-Client-Time"];
						NSString *srlNo = [(NSMutableURLRequest *)self valueForHTTPHeaderField:@"X-Apple-I-Srl-No"];
						[(NSMutableURLRequest *)self setValue:nil forHTTPHeaderField:@"X-Apple-I-Md"];
						[(NSMutableURLRequest *)self setValue:nil forHTTPHeaderField:@"X-Apple-I-Md-M"];
						[(NSMutableURLRequest *)self setValue:nil forHTTPHeaderField:@"X-Apple-I-Md-Rinfo"];
						[(NSMutableURLRequest *)self setValue:nil forHTTPHeaderField:@"X-Apple-Amd"];
						[(NSMutableURLRequest *)self setValue:nil forHTTPHeaderField:@"X-Apple-Amd-M"];
						try {
							NSMutableDictionary *firstHeaders = [NSMutableDictionary dictionary];
							if (staleAmd != nil) firstHeaders[@"X-Apple-Amd"] = staleAmd;
							if (staleAmdM != nil) firstHeaders[@"X-Apple-Amd-M"] = staleAmdM;
							/* fairplay-120 (re-review): the RP-winning attempt carried Md-Lu +
							 * Md-Rinfo but NOT Md/Md-M -- do not re-add those two here. */
							(void)staleMd; (void)staleMdM;
							if (staleMdR != nil) firstHeaders[@"X-Apple-I-Md-Rinfo"] = staleMdR;
							if (mdLu != nil) firstHeaders[@"X-Apple-I-Md-Lu"] = mdLu;
							if (clientTime != nil) firstHeaders[@"X-Apple-I-Client-Time"] = clientTime;
							if (srlNo != nil) firstHeaders[@"X-Apple-I-Srl-No"] = srlNo;
							NativeProbeResult probe = post_native_signed(rewritten, firstHeaders);
							NSString *action = dict_get_ci(probe.headers, @"x-apple-amd-action");
							say("auth/v1/native probe 1/2 (fairplay-120): HTTP %ld, AMD-Action=%s",
							    probe.status, action != nil ? action.UTF8String : "(none)");
							if ([action isKindOfClass:[NSString class]] &&
							    [action caseInsensitiveCompare:@"RP"] == NSOrderedSame) {
								/* RP: drop the I-MD trio, keep only Md-Lu, retry -- SP next (validated order) */
								NSMutableDictionary *secondHeaders = [NSMutableDictionary dictionary];
								if (mdLu != nil) secondHeaders[@"X-Apple-I-Md-Lu"] = mdLu;
								if (clientTime != nil) secondHeaders[@"X-Apple-I-Client-Time"] = clientTime;
								if (srlNo != nil) secondHeaders[@"X-Apple-I-Srl-No"] = srlNo;
								probe = post_native_signed(rewritten, secondHeaders);
								action = dict_get_ci(probe.headers, @"x-apple-amd-action");
								say("auth/v1/native probe 2/2 after RP (fairplay-120): HTTP %ld, "
								    "AMD-Action=%s",
								    probe.status, action != nil ? action.UTF8String : "(none)");
							}
							if ([action isKindOfClass:[NSString class]] &&
							    [action caseInsensitiveCompare:@"SP"] == NSOrderedSame) {
								id challengeB64 = dict_get_ci(probe.headers, @"x-apple-amd-data");
								NSData *challenge =
								    [challengeB64 isKindOfClass:[NSString class]]
								        ? [[NSData alloc]
								              initWithBase64EncodedString:challengeB64
								                                  options:NSDataBase64DecodingIgnoreUnknownCharacters]
								        : nil;
								if (challenge != nil) {
									auto amd = AnisetteProvider::shared().store_headers_from_challenge(
									    challenge, bodyGuid);
									[(NSMutableURLRequest *)self setValue:ns(amd.one_time_password)
									                    forHTTPHeaderField:@"X-Apple-Amd"];
									[(NSMutableURLRequest *)self setValue:ns(amd.machine_id)
									                    forHTTPHeaderField:@"X-Apple-Amd-M"];
									say("auth/v1/native: SP challenge completed reactively "
									    "(fairplay-116), fresh AMD headers set on the real attempt");
								} else {
									say("auth/v1/native: SP with no usable x-apple-amd-data challenge "
									    "(fairplay-116)");
								}
							} else if ([action isKindOfClass:[NSString class]] &&
							           [action caseInsensitiveCompare:@"RP"] != NSOrderedSame) {
								say("auth/v1/native: probe AMD-Action was %s, not RP/SP -- leaving "
								    "headers clean (fairplay-116)",
								    action.UTF8String);
							}
						} catch (const std::exception &error) {
							say("auth/v1/native: reactive provisioning probe failed: %s "
							    "(fairplay-116, continuing with no AMD headers)",
							    error.what());
						}
						/* fairplay-117/118: a strip attempted here (inside -setHTTPBody:) did not
						 * survive to the wire -- accountsd re-decorates the request with its own
						 * identity/session headers (Cookie, X-DSID, X-Apple-Store-Front, ...) some
						 * time AFTER -setHTTPBody: returns. The strip that matters is
						 * native_login_strip_extra_headers(), run at task-creation time (the true
						 * last mile), not here; see fairplay-118. */
					}
				} else {
					say("auth/v1/native: body rewrite skipped (appleId/guid/password missing/non-string)");
				}
				NSData *signature = sapd_sign_action(body);
				if (signature != nil) {
					[(NSMutableURLRequest *)self setValue:[signature base64EncodedStringWithOptions:0]
					                    forHTTPHeaderField:@"X-Apple-ActionSignature"];
					say("auth/v1/native: sapd signed the body (%lu bytes -> %lu byte signature, fairplay-88)",
					    (unsigned long)[(NSData *)body length], (unsigned long)signature.length);
				} else {
					say("auth/v1/native: sapd did not answer (not running, or sign failed) -- "
					    "sending without X-Apple-ActionSignature, fairplay-88");
				}
			} else if (url != nil && [url.host isEqualToString:@"gsas.apple.com"] &&
			    [url.path containsString:@"postdata"]) {
				id plist = [NSPropertyListSerialization propertyListWithData:body options:0 format:NULL error:NULL];
				id req = [plist isKindOfClass:[NSDictionary class]] ? dict_get_ci(plist, @"Request") : nil;
				id ptkn = [req isKindOfClass:[NSDictionary class]] ? dict_get_ci(req, @"ptkn") : nil;
				id sn = [req isKindOfClass:[NSDictionary class]] ? dict_get_ci(req, @"sn") : nil;
				NSUInteger had_keys = [req isKindOfClass:[NSDictionary class]] ? [(NSDictionary *)req count] : 0;

				NSMutableDictionary *request = [NSMutableDictionary dictionary];
				if (sn != nil) {
					request[@"sn"] = sn;
				}
				if (ptkn != nil) {
					request[@"ptkn"] = ptkn;
					say("postdata body: ptkn present (%lu chars); stripped to ptkn+sn (had %lu keys, fairplay-84)",
					    (unsigned long)[[ptkn description] length], (unsigned long)had_keys);
				} else {
					request[@"ptkn"] = @"C0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DEC0DE";
					say("postdata body: ptkn ABSENT -> injected synthetic64-hex; stripped to ptkn+sn "
					    "(had %lu keys, fairplay-84)", (unsigned long)had_keys);
				}
				NSMutableDictionary *top = [plist isKindOfClass:[NSDictionary class]]
				    ? [plist mutableCopy] : [NSMutableDictionary dictionary];
				top[@"Request"] = request;
				id rewritten = [NSPropertyListSerialization dataWithPropertyList:top
				    format:NSPropertyListXMLFormat_v1_0 options:0 error:NULL];
				if (rewritten != nil) {
					body = rewritten;
				}
			}
		}
	} @catch (NSException *exception) {
		say("postdata body inspection failed: %s", exception.reason.UTF8String ?: "(no reason)");
	}
	if (original_set_http_body != NULL) {
		original_set_http_body(self, cmd, body);
	}
}

/* fairplay-75: setup/signin/v2/login demands a REAL NAC v7 stamp (host-proven: no stamp ->
 * HTTP400/3005, fake597B -> HTTP409 ICLOUD_UNSUPPORTED_DEVICE "Cannot create another iCloud
 * account with this device") and minting NAC is not available yet. The v1 endpoint
 * iosbuddy/loginDelegates needs no stamp (host-proven HTTP200, com.apple.mobileme and
 * com.apple.private.ids both status=0) and authenticates with the very same Authorization
 * Basic email:PET the device already sends in v2 -- so rewrite the request on the wire: same
 * headers, URL -> loginDelegates, body -> the v1 shape. The response keeps the delegates/dsid/
 * status envelope AALoginDelegatesResponse parses. */
static id
mme_v1_rewrite(id request)
{
	@try {
		if (![request isKindOfClass:[NSURLRequest class]]) {
			return request;
		}
		NSURLRequest *req = (NSURLRequest *)request;
		if (![req.URL.host isEqualToString:@"setup.icloud.com"] ||
		    ![req.URL.path isEqualToString:@"/setup/signin/v2/login"]) {
			return request;
		}
		id body = req.HTTPBody != nil
		    ? [NSPropertyListSerialization propertyListWithData:req.HTTPBody options:0 format:NULL error:NULL]
		    : nil;
		if (![body isKindOfClass:[NSDictionary class]] || dict_get_ci(body, @"protocolVersion") == nil) {
			return request;
		}
		NSString *auth = [req valueForHTTPHeaderField:@"Authorization"];
		NSString *email = nil, *pet = nil;
		if ([auth hasPrefix:@"Basic "]) {
			NSData *decoded = [[NSData alloc] initWithBase64EncodedString:[auth substringFromIndex:6] options:0];
			NSString *pair = decoded != nil ? [[NSString alloc] initWithData:decoded encoding:NSUTF8StringEncoding] : nil;
			NSRange colon = [pair rangeOfString:@":"];
			if (colon.location != NSNotFound) {
				email = [pair substringToIndex:colon.location];
				pet = [pair substringFromIndex:colon.location + 1];
			}
			/* structure only: never the credential itself */
			say("mme: v2/login Authorization structure: email %lu chars, secret %lu chars (has-colon=%d)",
			    (unsigned long)(email.length), (unsigned long)(pet.length),
			    [pet rangeOfString:@":"].location != NSNotFound);
		}
		if (email == nil || pet == nil) {
			say("mme: v2/login rewrite skipped (no Basic email:PET in Authorization)");
			return request;
		}
		id userInfo = dict_get_ci(body, @"userInfo");
		id delegates = dict_get_ci(body, @"delegates");
		NSMutableDictionary *v1 = [NSMutableDictionary dictionary];
		v1[@"apple-id"] = email;
		v1[@"password"] = pet;
		v1[@"delegates"] = [delegates isKindOfClass:[NSDictionary class]] ? delegates : @{};
		/* fairplay-78: the v2 userInfo client-id is the phone's native UDID, but this request
		 * goes out as the provisioning identity (X-Mme-Device-Id = login_device_id) -- the host
		 * v1 that passed sent client-id equal to X-Mme-Device-Id. Align it. */
		id client = [userInfo isKindOfClass:[NSDictionary class]] ? dict_get_ci(userInfo, @"client-id") : nil;
		id adsid_hdr = [req valueForHTTPHeaderField:@"X-Apple-ADSID"];
		say("mme: body client-id was %s native (%lu chars); ADSID %lu chars; using the aligned device id",
		    ([client isKindOfClass:[NSString class]] ? "the" : "no"),
		    (unsigned long)([client isKindOfClass:[NSString class]] ? [(NSString *)client length] : 0),
		    (unsigned long)([adsid_hdr isKindOfClass:[NSString class]] ? [(NSString *)adsid_hdr length] : 0));
		v1[@"client-id"] = login_device_id();
		NSData *v1body = [NSPropertyListSerialization dataWithPropertyList:v1
		    format:NSPropertyListXMLFormat_v1_0 options:0 error:NULL];
		if (v1body == nil) {
			return request;
		}
		NSMutableURLRequest *rewritten = [req mutableCopy];
		[rewritten setURL:[NSURL URLWithString:@"https://setup.icloud.com/setup/iosbuddy/loginDelegates"]];
		[rewritten setHTTPBody:v1body];
		/* the v2 request carried no anisette headers, while v1 wants them (host run: the same
		 * headers+body login answered with delegates; the rewritten request answered {status,
		 * status-message}); add the in-process provider's identity+anisette here */
		@try {
			const auto ah = AnisetteProvider::shared().headers();
			NSString *md = ns(ah.one_time_password);
			NSString *mdm = ns(ah.machine_id);
			NSString *rinfo = [NSString stringWithFormat:@"%llu", (unsigned long long)ah.routing_info];
			set_request_header(rewritten, md, @"X-Apple-I-MD");
			set_request_header(rewritten, mdm, @"X-Apple-I-MD-M");
			set_request_header(rewritten, rinfo, @"X-Apple-I-MD-RINFO");
			set_request_header(rewritten, login_device_id(), @"X-Mme-Device-Id");
			set_request_header(rewritten, login_device_id(), @"X-Apple-I-Provisioning-Device-Id");
			set_request_header(rewritten, login_lu(), @"X-Apple-I-MD-LU");
			set_request_header(rewritten, login_client_info(), @"X-MMe-Client-Info");
			set_request_header(rewritten, @(kSerialNumber), @"X-Apple-I-SRL-NO");
			set_request_header(rewritten, login_user_agent(), @"User-Agent");
			set_request_header(rewritten, @"com.apple.Preferences", @"X-Apple-Client-App-Name");
			/* the v2 request carries Device-UDID = the phone's native UDID; the host v1 that
			 * passed had no such header at all -- align it to the identity like X-Mme-Device-Id */
			if ([rewritten valueForHTTPHeaderField:@"Device-UDID"] != nil) {
				set_request_header(rewritten, login_device_id(), @"Device-UDID");
			}
			/* the v2 body only had Device-Configuration-Mode; v1 needs the clock headers that
			 * anchor the OTP of X-Apple-I-MD (the host request carried them) */
			NSDateFormatter *clock = [NSDateFormatter new];
			clock.dateFormat = @"yyyy-MM-dd'T'HH:mm:ss'Z'";
			clock.timeZone = [NSTimeZone timeZoneWithAbbreviation:@"UTC"];
			clock.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
			set_request_header(rewritten, [clock stringFromDate:[NSDate date]], @"X-Apple-I-Client-Time");
			set_request_header(rewritten, @"UTC", @"X-Apple-I-TimeZone");
			set_request_header(rewritten, @"en_US", @"X-Apple-Locale");
			say("mme: v1 request now carries anisette+identity headers (MD %lu chars, machine ...%s)",
			    (unsigned long)md.length, [login_device_id() substringFromIndex:MAX(0, login_device_id().length - 4)].UTF8String);
		} @catch (NSException *exception) {
			say("mme: anisette headers for v1 failed: %s", exception.reason.UTF8String ?: "(no reason)");
		}
		say("mme: signin/v2/login rewritten to iosbuddy/loginDelegates (v1, no NAC stamp needed)");
		return rewritten;
	} @catch (NSException *exception) {
		say("mme: v2/login rewrite failed: %s", exception.reason.UTF8String ?: "(no reason)");
		return request;
	}
}

/* The SRP ("cpd") sign-in requests in akd go through AppleIDAuthSupport's AIASSession, not through the
 * NSMutableURLRequest adders: -[AIASSession requestWithURL:data:clientInfo:proxiedClientInfo:
 * companionClientInfo:appleITeamId:appleIClientId:additionalHeaders:] (iOS 16.5 signature read from the
 * 20F66 AppleIDAuthSupport: @80@0:8@16^{__CFDictionary=}24@32@40@48@56@64@72). AppleAuthStore documents
 * that GSA checks both the headers (X-MMe-Client-Info, X-Mme-Device-Id, X-Apple-I-MD*) and Request.cpd
 * against the ADI provisioning identity; OneiOS's OneiOSGsaIdentity.mm and AppleAuthStore's
 * hook_aias_request_with_url align the same fields there. This does the same for akd and GSA hosts.
 */
static void
dict_set_ci(NSMutableDictionary *dict, NSString *key, id value)
{
	if (dict == nil || key == nil) {
		return;
	}
	for (id existing in [dict allKeys]) {
		if ([existing isKindOfClass:[NSString class]] &&
		    [(NSString *)existing caseInsensitiveCompare:key] == NSOrderedSame) {
			[dict removeObjectForKey:existing];
		}
	}
	if (value != nil) {
		dict[key] = value;
	}
}

static void
dict_set_ci_if_absent(NSMutableDictionary *dict, NSString *key, id value)
{
	if (dict == nil || key == nil || value == nil) {
		return;
	}
	for (id existing in [dict allKeys]) {
		if ([existing isKindOfClass:[NSString class]] &&
		    [(NSString *)existing caseInsensitiveCompare:key] == NSOrderedSame) {
			return;
		}
	}
	dict[key] = value;
}

/* What akd's own AKNativeAnisetteService returned (its provisioning = MidService): captured in the
 * wrapper below so the SRP request can carry the anisette data of the machine akd provisioned. */
static NSString *captured_native_mid;
static NSString *captured_native_otp;
static unsigned long long captured_native_rinfo;

static void (*original_native_fetch)(id, SEL, BOOL, id);
static NSString *suffix4_or_none(id value);
static void
our_native_fetch_async(id self, SEL cmd, BOOL provision, id completion)
{
	void (^orig)(id, NSError *) = completion;
	captured_native_mid = nil;
	captured_native_otp = nil;
	captured_native_rinfo = 0;
	if (original_native_fetch == NULL) {
		if (orig != nil) {
			orig(nil, [NSError errorWithDomain:@"com.hakios.anisette" code:1
			                         userInfo:@{NSLocalizedDescriptionKey : @"native fetch not hooked"}]);
		}
		return;
	}
	void (^wrapped)(id, NSError *) = ^(id data, NSError *error) {
		@try {
			if (data != nil) {
				id (*get)(id, SEL) = (id (*)(id, SEL))objc_msgSend;
				id mid = get(data, sel_registerName("machineID"));
				id otp = get(data, sel_registerName("oneTimePassword"));
				id rinfo = get(data, sel_registerName("routingInfo"));
				if ([mid isKindOfClass:[NSString class]]) {
					captured_native_mid = [(NSString *)mid copy];
				}
				if ([otp isKindOfClass:[NSString class]]) {
					captured_native_otp = [(NSString *)otp copy];
				}
				if ([rinfo respondsToSelector:@selector(unsignedLongLongValue)]) {
					captured_native_rinfo = [rinfo unsignedLongLongValue];
				}
				say("AKNativeAnisetteService fetch: data mid=...%s otp=%s rinfo=%llu", suffix4_or_none(mid).UTF8String,
				    otp != nil ? "yes" : "no", captured_native_rinfo);
			} else {
				say("AKNativeAnisetteService fetch: data nil error=%s desc=%s", error != nil ? "yes" : "no",
				    error != nil ? ([[error description] UTF8String] ?: "?") : "(none)");
			}
		} @catch (NSException *exception) {
			say("AKNativeAnisetteService fetch: inspect failed: %s", exception.reason.UTF8String ?: "(no reason)");
		}
		if (orig != nil) {
			orig(data, error);
		}
	};
	original_native_fetch(self, cmd, provision, wrapped);
}

/* The resync chain of the SRP: AKSRPService sees ec=-22421 / hsc=434 in the srp-init response and
 * calls -[AKNativeAnisetteService syncAnisetteWithSIMData:completion:] with the 32-byte SIM
 * challenge. The native implementation needs the machine state of Apple's own ADI (absent here, the
 * same reason native provisioning fails with -8008), so ours answers: midSyncMachine through
 * apple-auth's Profile::synchronize, then fresh anisette data for the retry. */
static void (*original_native_sync)(id, SEL, id, id);
static void
our_native_sync(id self, SEL cmd, id sim, id completion)
{
	void (^block)(id, NSError *) = completion;
	(void)self;
	(void)cmd;
	if (block == nil) {
		return;
	}
	try {
		NSData *simData = nil;
		if ([sim isKindOfClass:[NSData class]]) {
			simData = (NSData *)sim;
		} else if ([sim isKindOfClass:[NSString class]]) {
			simData = [[NSData alloc] initWithBase64EncodedString:(NSString *)sim options:0];
		}
		say("AKNativeAnisetteService syncAnisetteWithSIMData: sim=%lu bytes",
		    (unsigned long)(simData != nil ? simData.length : 0));
		AnisetteProvider::shared().resync(simData);
		block(make_anisette_data(AnisetteProvider::shared().headers()), nil);
		say("AKNativeAnisetteService syncAnisetteWithSIMData: answered fresh anisette data");
	} catch (const std::exception &error) {
		say("AKNativeAnisetteService syncAnisetteWithSIMData: resync failed: %s", error.what());
		block(nil, [NSError errorWithDomain:@"com.hakios.anisette" code:2
		                            userInfo:@{NSLocalizedDescriptionKey : @(error.what())}]);
	}
}

/* Where the native chain starts: log it (pass-through) so the log shows whether AKSRPService asks
 * for the resync at all and with which response object. */
static void (*original_srp_resync)(id, SEL, id, id, id);
static void
our_srp_resync_diag(id self, SEL cmd, id response, id context, id completion)
{
	static int calls;
	if (calls++ < 4) {
		say("AKSRPService _resyncAnisetteWithServerResponse: called (response=%s context=%s)",
		    response != nil ? "yes" : "nil", context != nil ? "yes" : "nil");
	}
	if (original_srp_resync != NULL) {
		original_srp_resync(self, cmd, response, context, completion);
	}
}

static id (*original_aias_request)(id, SEL, id, id, id, id, id, id, id, id);
static __thread int inside_aias_request = 0;

static NSString *
suffix4_or_none(id value)
{
	if ([value isKindOfClass:[NSString class]] && [(NSString *)value length] >= 4) {
		return [(NSString *)value substringFromIndex:[(NSString *)value length] - 4];
	}
	return @"(none)";
}

static NSString *
keys_or_dash(id dictionary)
{
	return [dictionary isKindOfClass:[NSDictionary class]] ? keys_of((NSDictionary *)dictionary) : @"(not a dict)";
}

static id
dict_get_ci(id dictionary, NSString *key)
{
	if (![dictionary isKindOfClass:[NSDictionary class]] || key == nil) {
		return nil;
	}
	for (id k in (NSDictionary *)dictionary) {
		if ([k isKindOfClass:[NSString class]] && [(NSString *)k caseInsensitiveCompare:key] == NSOrderedSame) {
			return [(NSDictionary *)dictionary objectForKey:k];
		}
	}
	return nil;
}

static id
our_aias_request(id self, SEL cmd, id url, id data, id clientInfo, id proxied, id companion, id team, id client, id headers)
{
	id effective_data = data;
	id effective_client_info = clientInfo;
	id effective_headers = headers;

	if (inside_aias_request == 0 && who != NULL && strcmp(who, "akd") == 0 && [url isKindOfClass:[NSURL class]] &&
	    signin_host([(NSURL *)url host] ?: @"")) {
		inside_aias_request++;
		try {
			NSString *op = @"(none)";
			if ([data isKindOfClass:[NSDictionary class]]) {
				id o = [(NSDictionary *)data objectForKey:@"o"];
				if ([o isKindOfClass:[NSString class]]) {
					op = o;
				}
			}
			id cpd_in = [data isKindOfClass:[NSDictionary class]] ? [(NSDictionary *)data objectForKey:@"cpd"] : nil;
			say("AIASSession: SRP op=%s data-keys=[%s] cpd-keys=[%s] header-keys=[%s]", op.UTF8String,
			    keys_or_dash(data).UTF8String, keys_or_dash(cpd_in).UTF8String, keys_or_dash(headers).UTF8String);
			/* The SRP request's anisette data belongs to the machine akd's own daemon-side provisioning
			 * just created (MidService start/finish); do not replace its MD/MD-M/RINFO with the anisette
			 * data our controller hooks serve (a different ADI profile) or GSA sees two machines in one
			 * request and answers ec=-80044. Align only the device description fields. */
			const auto anisette = AnisetteProvider::shared().headers();
			id h_mdm = dict_get_ci(headers, @"X-Apple-I-MD-M");
			id c_mdm = dict_get_ci(cpd_in, @"X-Apple-I-MD-M");
			id c_ri = dict_get_ci(cpd_in, @"X-Apple-I-MD-RINFO");
			say("AIASSession: anisette in request: header-mdm=...%s cpd-mdm=...%s header-md=%s cpd-md=%s cpd-rinfo-class=%s (ours mdm=...%s)",
			    suffix4_or_none(h_mdm).UTF8String, suffix4_or_none(c_mdm).UTF8String,
			    dict_get_ci(headers, @"X-Apple-I-MD") != nil ? "yes" : "no",
			    dict_get_ci(cpd_in, @"X-Apple-I-MD") != nil ? "yes" : "no",
			    c_ri != nil ? [NSStringFromClass([c_ri class]) UTF8String] : "none",
			    suffix4_or_none(ns(anisette.machine_id)).UTF8String);
			NSString *ci = login_client_info();
			NSString *dev = login_device_id();
			NSString *lu = login_lu();
			NSString *md = ns(anisette.one_time_password);
			NSString *mdm = ns(anisette.machine_id);
			NSString *rinfo = [NSString stringWithFormat:@"%llu", (unsigned long long)anisette.routing_info];
			const char *md_source = "ours";
			if (captured_native_mid.length > 0 && captured_native_otp.length > 0) {
				mdm = captured_native_mid;
				md = captured_native_otp;
				rinfo = [NSString stringWithFormat:@"%llu", captured_native_rinfo];
				md_source = "akd";
			}
			effective_client_info = ci;
			NSMutableDictionary *mh = [headers isKindOfClass:[NSDictionary class]]
			                              ? [headers mutableCopy]
			                              : [NSMutableDictionary dictionary];
			dict_set_ci(mh, @"X-MMe-Client-Info", ci);
			/* fairplay-54: the srp-init has to claim the User-Agent the anisette was minted with
			 * (device_headers/kUserAgent on midStart/finishMachineProvisioning and midSyncMachine).
			 * Since 2026-10-12 Apple accepts GrandSlam only when User-Agent and X-MMe-Client-Info
			 * match the client that generated the anisette (rileytestut/AltSign PR #61, the reference
			 * behind AltStore/SideStore/iloader); without this the request went out on akd's session
			 * UA (iOS-16.5 CFNetwork) -- the -22421/hsc 434 "environment" family. fairplay-53 proved
			 * the UA was absent from the final headers (align_auth_request covers only the ak_add*
			 * path, not AIASSession). */
			dict_set_ci(mh, @"User-Agent", login_user_agent());
			dict_set_ci(mh, @"X-Mme-Device-Id", dev);
			dict_set_ci(mh, @"X-Apple-I-MD-LU", lu);
			dict_set_ci_if_absent(mh, @"X-Apple-I-MD", md);
			dict_set_ci_if_absent(mh, @"X-Apple-I-MD-M", mdm);
			dict_set_ci_if_absent(mh, @"X-Apple-I-MD-RINFO", rinfo);
			if (mh[@"X-Apple-I-Provisioning-Device-Id"] != nil) {
				dict_set_ci(mh, @"X-Apple-I-Provisioning-Device-Id", dev);
			}
			if (mh[@"X-Apple-I-SRL-NO"] != nil) {
				dict_set_ci(mh, @"X-Apple-I-SRL-NO", @(kSerialNumber));
			}
			/* fairplay-51: akd's own session may not share NSURLSession's cookie jar, while the
			 * midSyncMachine Set-Cookie (appleseum asserts sync-stage=complete is kept) has to ride
			 * the retried srp-init. Send whatever the shared jar holds for this URL explicitly. */
			NSArray *jar = [[NSHTTPCookieStorage sharedHTTPCookieStorage] cookiesForURL:(NSURL *)url];
			if ([jar count] > 0) {
				NSMutableArray *pairs = [NSMutableArray arrayWithCapacity:[jar count]];
				NSMutableString *names = [NSMutableString string];
				for (NSHTTPCookie *cookie in jar) {
					[pairs addObject:[NSString stringWithFormat:@"%@=%@", cookie.name, cookie.value]];
					[names appendFormat:@"%@ ", cookie.name];
				}
				dict_set_ci(mh, @"Cookie", [pairs componentsJoinedByString:@"; "]);
				say("AIASSession: Cookie header set from the shared jar (%lu cookies: %s)",
				    (unsigned long)[jar count], names.UTF8String);
			}
			effective_headers = [mh copy];
			if (strcmp(op.UTF8String, "init") == 0) {
				NSMutableString *dv = [NSMutableString string];
				for (NSString *k in [[mh allKeys] sortedArrayUsingSelector:@selector(compare:)]) {
					id v = mh[k];
					if ([k isEqualToString:@"X-Apple-I-MD"] || [k isEqualToString:@"X-Apple-I-MD-M"] ||
					    [k isEqualToString:@"X-Apple-I-MD-RINFO"]) {
						v = @"<md>";
					}
					[dv appendFormat:@" %@=[%@]", k, v];
				}
				say("SRP-REQ headers:%s", dv.UTF8String);
			}
			bool has_cpd = false;
			id cpd = [data isKindOfClass:[NSDictionary class]] ? [(NSDictionary *)data objectForKey:@"cpd"] : nil;
			if ([cpd isKindOfClass:[NSDictionary class]]) {
				has_cpd = true;
				NSMutableDictionary *mc = [(NSDictionary *)cpd mutableCopy];
				dict_set_ci(mc, @"X-Mme-Device-Id", dev);
				/* No X-Apple-I-MD-LU in cpd: AuthKit's own client-provided data does not carry it in 16.5
				 * (only the HTTP header does); fairplay-39 tests whether adding it made GSA refuse. */
				dict_set_ci_if_absent(mc, @"X-Apple-I-MD", md);
				dict_set_ci_if_absent(mc, @"X-Apple-I-MD-M", mdm);
				dict_set_ci_if_absent(mc, @"X-Apple-I-MD-RINFO", rinfo);
				if (mc[@"X-MMe-Client-Info"] != nil) {
					dict_set_ci(mc, @"X-MMe-Client-Info", ci);
				}
				if (mc[@"X-Apple-I-Provisioning-Device-Id"] != nil) {
					dict_set_ci(mc, @"X-Apple-I-Provisioning-Device-Id", dev);
				}
				if (mc[@"X-Apple-I-SRL-NO"] != nil) {
					dict_set_ci(mc, @"X-Apple-I-SRL-NO", @(kSerialNumber));
				}
				if (strcmp(op.UTF8String, "init") == 0) {
					NSMutableString *dv = [NSMutableString string];
					for (NSString *k in [[mc allKeys] sortedArrayUsingSelector:@selector(compare:)]) {
						id v = mc[k];
						if ([k isEqualToString:@"X-Apple-I-MD"] || [k isEqualToString:@"X-Apple-I-MD-M"] ||
						    [k isEqualToString:@"X-Apple-I-MD-RINFO"]) {
							v = @"<md>";
						}
						[dv appendFormat:@" %@=[%@]", k, v];
					}
					id psObj = [(NSDictionary *)data objectForKey:@"ps"];
					id uObj = [(NSDictionary *)data objectForKey:@"u"];
					NSString *psStr = psObj != nil ? [NSString stringWithFormat:@"%@", psObj] : @"(none)";
					/* the Apple ID is the user's: only its length is logged (fairplay-44) */
					NSString *uStr = uObj != nil ? [NSString stringWithFormat:@"<redacted %lu chars>",
					                                                   (unsigned long)[[uObj description] length]]
					                             : @"(none)";
					say("SRP-REQ body: o=%s ps=%s u=%s cpd:%s", op.UTF8String, psStr.UTF8String, uStr.UTF8String,
					    dv.UTF8String);
				}
				NSMutableDictionary *mdict = [(NSDictionary *)data mutableCopy];
				mdict[@"cpd"] = [mc copy];
				effective_data = [mdict copy];
			}
			id cpd_after = [effective_data isKindOfClass:[NSDictionary class]] ? [(NSDictionary *)effective_data objectForKey:@"cpd"] : nil;
			NSURL *u = (NSURL *)url;
			say("AIASSession: aligned GSA SRP request %s%s (op=%s cpd=%d md-source=%s cpd-keys=[%s] dev=...%s lu=...%s)", (u.host ?: @"").UTF8String,
			    (u.path ?: @"").UTF8String, op.UTF8String, has_cpd ? 1 : 0, md_source, keys_or_dash(cpd_after).UTF8String,
			    suffix4_or_none([cpd_after isKindOfClass:[NSDictionary class]] ? [(NSDictionary *)cpd_after objectForKey:@"X-Mme-Device-Id"] : nil).UTF8String,
			    suffix4_or_none([cpd_after isKindOfClass:[NSDictionary class]] ? [(NSDictionary *)cpd_after objectForKey:@"X-Apple-I-MD-LU"] : nil).UTF8String);
		} catch (const std::exception &error) {
			say("AIASSession: alignment failed: %s", error.what());
		}
		inside_aias_request--;
	}
	id session = original_aias_request == NULL
	                  ? nil
	                  : original_aias_request(self, cmd, url, effective_data, effective_client_info, proxied, companion, team,
	                                          client, effective_headers);
	/* fairplay-55: AuthKit builds the srp-init URLRequest from its own session configuration and drops
	 * the User-Agent carried in the additionalHeaders (fairplay-53/54 proved the final request had no
	 * User-Agent key at all), while our anisette was minted with kUserAgent (device_headers on
	 * midStart/finishMachineProvisioning and midSyncMachine). Since 2026-10-12 Apple accepts GrandSlam
	 * only when User-Agent and X-MMe-Client-Info match the client that generated the anisette
	 * (rileytestut/AltSign PR #61; their PR #47 notes the Mojave-era akd value -- which is exactly what
	 * OUR mint uses, so consistency with the mint is what matters). Force it on the final request
	 * object; the final-headers dump below shows whether it stuck. */
	if (session != nil && effective_headers != headers) {
		@try {
			id final_request = [session isKindOfClass:[NSObject class]] ? [session valueForKey:@"URLRequest"] : nil;
			if ([final_request isKindOfClass:[NSMutableURLRequest class]]) {
				NSMutableURLRequest *mreq = (NSMutableURLRequest *)final_request;
				NSString *before = [mreq valueForHTTPHeaderField:@"User-Agent"];
				[mreq setValue:login_user_agent() forHTTPHeaderField:@"User-Agent"];
				say("AIASSession: final User-Agent set to the mint's (was %s)",
				    before != nil ? before.UTF8String : "(none)");
			} else {
				say("AIASSession: final URLRequest not mutable (%s)", final_request != nil ? "other" : "nil");
			}
		} @catch (NSException *exception) {
			say("AIASSession: final User-Agent set failed: %s", exception.reason.UTF8String ?: "(no reason)");
		}
	}
	if (session != nil && effective_data != data) {
		@try {
			id request = [session isKindOfClass:[NSObject class]] ? [session valueForKey:@"URLRequest"] : nil;
			if ([request isKindOfClass:[NSURLRequest class]]) {
				NSURLRequest *req = (NSURLRequest *)request;
				say("AIASSession: final URLRequest %s %s header-keys=[%s]", (req.HTTPMethod ?: @"?").UTF8String,
				    (req.URL.absoluteString ?: @"?").UTF8String, keys_or_dash(req.allHTTPHeaderFields).UTF8String);
				@try {
					NSMutableString *fh = [NSMutableString string];
					NSDictionary *hf = req.allHTTPHeaderFields;
					for (NSString *k in [[hf allKeys] sortedArrayUsingSelector:@selector(compare:)]) {
						id v = hf[k];
						if ([k isEqualToString:@"X-Apple-I-MD"] || [k isEqualToString:@"X-Apple-I-MD-M"] ||
						    [k isEqualToString:@"X-Apple-I-MD-RINFO"]) {
							v = @"<md>";
						}
						[fh appendFormat:@" %@=[%@]", k, v];
					}
					say("AIASSession: final URLRequest headers:%s", fh.UTF8String);
				} @catch (NSException *exception) {
					say("AIASSession: final headers dump failed");
				}
				if (req.HTTPBody.length > 0) {
					id plist = [NSPropertyListSerialization propertyListWithData:req.HTTPBody
					                                                     options:0
					                                                      format:NULL
					                                                       error:NULL];
					if ([plist isKindOfClass:[NSDictionary class]]) {
						id requestDict = [(NSDictionary *)plist objectForKey:@"Request"];
						id cpd_out = [requestDict isKindOfClass:[NSDictionary class]] ? [(NSDictionary *)requestDict objectForKey:@"cpd"] : nil;
						say("AIASSession: final body Request-keys=[%s] cpd-keys=[%s] cpd-dev=...%s", keys_or_dash(requestDict).UTF8String,
						    keys_or_dash(cpd_out).UTF8String,
						    suffix4_or_none([cpd_out isKindOfClass:[NSDictionary class]] ? [(NSDictionary *)cpd_out objectForKey:@"X-Mme-Device-Id"] : nil).UTF8String);
						@try {
							if ([requestDict isKindOfClass:[NSDictionary class]]) {
								NSMutableString *bv = [NSMutableString string];
								NSDictionary *rd = (NSDictionary *)requestDict;
								for (NSString *k in [[rd allKeys] sortedArrayUsingSelector:@selector(compare:)]) {
									id v = rd[k];
									if ([k isEqualToString:@"A2k"]) {
										v = [NSString stringWithFormat:@"<data %lu bytes>",
										                              (unsigned long)[(NSData *)v length]];
									} else if ([k isEqualToString:@"u"]) {
										/* the Apple ID is the user's: only its length is logged (fairplay-45) */
										v = [NSString stringWithFormat:@"<redacted %lu chars>",
										                              (unsigned long)[[v description] length]];
									} else if ([k isEqualToString:@"cpd"] && [v isKindOfClass:[NSDictionary class]]) {
										NSMutableString *cv = [NSMutableString string];
										for (NSString *ck in [[(NSDictionary *)v allKeys] sortedArrayUsingSelector:@selector(compare:)]) {
											id cval = ((NSDictionary *)v)[ck];
											if ([ck isEqualToString:@"X-Apple-I-MD"] || [ck isEqualToString:@"X-Apple-I-MD-M"] ||
											    [ck isEqualToString:@"X-Apple-I-MD-RINFO"]) {
												cval = @"<md>";
											}
											[cv appendFormat:@" %@=[%@]", ck, cval];
										}
										v = cv;
									}
									[bv appendFormat:@" %@=[%@]", k, v];
								}
								say("AIASSession: final body:%s", bv.UTF8String);
							}
						} @catch (NSException *exception) {
							say("AIASSession: final body dump failed");
						}
					}
				}
			} else {
				say("AIASSession: session URLRequest not available (%s)", request != nil ? "other class" : "nil");
			}
		} @catch (NSException *exception) {
			say("AIASSession: URLRequest inspection failed: %s", exception.reason.UTF8String ?: "(no reason)");
		}
	}
	return session;
}

/* Diagnostics for the SRP exchange: the URLSession delegate methods AIASSession implements. The
 * response plist's Status (ec/em/hsc) is logged from the task's accumulated data before the original
 * didCompleteWithError: parses or releases it; only the status code/text and key names are kept. */
static void (*original_aias_did_receive_response)(id, SEL, id, id, id, id);
static void
our_aias_did_receive_response(id self, SEL cmd, id session, id dataTask, id response, id completionHandler)
{
	if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
		NSHTTPURLResponse *http = (NSHTTPURLResponse *)response;
		id location = http.allHeaderFields[@"Location"];
		say("AIASSession: SRP HTTP %ld %s Location=%s", (long)http.statusCode,
		    (http.URL.absoluteString ?: @"?").UTF8String,
		    ([location isKindOfClass:[NSString class]] ? (NSString *)location : @"(none)").UTF8String);
	}
	if (original_aias_did_receive_response != NULL) {
		original_aias_did_receive_response(self, cmd, session, dataTask, response, completionHandler);
	}
}

static void (*original_aias_did_receive_data)(id, SEL, id, id, id);
/* The SRP response is accumulated here so didCompleteWithError: can log its Status (ec/em/hsc) and key
 * names: AIASSession is not KVC compliant for its data property (fairplay-31: valueForUndefinedKey data). */
static NSMutableData *srp_response_buffer;
static void
our_aias_did_receive_data(id self, SEL cmd, id session, id task, id data)
{
	if (original_aias_did_receive_data != NULL) {
		original_aias_did_receive_data(self, cmd, session, task, data);
	}
	if ([data isKindOfClass:[NSData class]]) {
		if (srp_response_buffer == nil) {
			srp_response_buffer = [NSMutableData data];
		}
		if (srp_response_buffer.length + [(NSData *)data length] <= 262144) {
			[srp_response_buffer appendData:(NSData *)data];
		}
		say("AIASSession: SRP response chunk %lu bytes (total %lu)", (unsigned long)[(NSData *)data length],
		    (unsigned long)srp_response_buffer.length);
	}
}

static void (*original_aias_did_complete)(id, SEL, id, id, id);
static void
our_aias_did_complete(id self, SEL cmd, id session, id task, id error)
{
	@try {
		NSData *data = srp_response_buffer;
		srp_response_buffer = nil;
		if (data != nil && data.length > 0 && data.length < 262144) {
			id plist = [NSPropertyListSerialization propertyListWithData:data options:0 format:NULL error:NULL];
			if ([plist isKindOfClass:[NSDictionary class]]) {
				id response = [(NSDictionary *)plist objectForKey:@"Response"];
				id status = [response isKindOfClass:[NSDictionary class]]
				                ? [(NSDictionary *)response objectForKey:@"Status"]
				                : [(NSDictionary *)plist objectForKey:@"Status"];
				say("AIASSession: SRP response %lu bytes top=[%s] Response=[%s]", (unsigned long)data.length,
				    keys_or_dash(plist).UTF8String, keys_or_dash(response).UTF8String);
				if ([status isKindOfClass:[NSDictionary class]]) {
					id ec = [(NSDictionary *)status objectForKey:@"ec"];
					id em = [(NSDictionary *)status objectForKey:@"em"];
					id hsc = [(NSDictionary *)status objectForKey:@"hsc"];
					say("AIASSession: SRP response Status ec=%s hsc=%s em=%s", [[ec description] UTF8String] ?: "?",
					    [[hsc description] UTF8String] ?: "?", [[em description] UTF8String] ?: "?");
					say("AIASSession: SRP response Status keys=[%s]", keys_or_dash(status).UTF8String);
					id ed_v = dict_get_ci(status, @"ed");
					id rsh_v = dict_get_ci(status, @"rsh");
					id ptx_v = dict_get_ci(status, @"ptxid");
					id au_v = dict_get_ci(status, @"au");
					say("AIASSession: SRP response detail au=[%s] ed=[%s] rsh=[%s] ptxid=[%s]",
					    au_v != nil ? [[au_v description] UTF8String] : "(none)",
					    ed_v != nil ? [[ed_v description] UTF8String] : "(none)",
					    rsh_v != nil ? [[rsh_v description] UTF8String] : "(none)",
					    ptx_v != nil ? [[ptx_v description] UTF8String] : "(none)");
					/* ec=-22421 / hsc=434 = anisette resync challenge (Status.X-Apple-I-MD-DATA).
					 * Ask for midSyncMachine ourselves as well: even if the native path never gets
					 * there, the server-side state is updated and the next attempt can proceed. */
					if ([ec respondsToSelector:@selector(longLongValue)] && [ec longLongValue] == -22421 &&
					    [hsc respondsToSelector:@selector(longLongValue)] && [hsc longLongValue] == 434) {
						id md_data = dict_get_ci(status, @"X-Apple-I-MD-DATA");
						NSData *simData = nil;
						if ([md_data isKindOfClass:[NSData class]]) {
							simData = (NSData *)md_data;
						} else if ([md_data isKindOfClass:[NSString class]]) {
							simData = [[NSData alloc] initWithBase64EncodedString:(NSString *)md_data options:0];
						}
						id cmd_target = dict_get_ci(status, @"X-Apple-I-MD-Cmd-Target");
						unsigned sim_head = 0;
						if (simData != nil && simData.length >= 4) {
							const unsigned char *b = (const unsigned char *)simData.bytes;
							sim_head = ((unsigned)b[0] << 24) | ((unsigned)b[1] << 16) |
							           ((unsigned)b[2] << 8) | (unsigned)b[3];
						}
						say("AIASSession: resync challenge present (Cmd-Target=%s MD-DATA %lu bytes "
						    "sim-head=%08x): requesting midSyncMachine",
						    cmd_target != nil ? [[cmd_target description] UTF8String] : "(none)",
						    (unsigned long)(simData != nil ? simData.length : 0), sim_head);
						if (simData != nil) {
							dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
								@autoreleasepool {
									try {
										AnisetteProvider::shared().resync(simData);
									} catch (const std::exception &error) {
										say("AIASSession: resync after -22421 failed: %s", error.what());
									}
								}
							});
						}
					}
				} else {
					say("AIASSession: SRP response has no Status");
				}
			} else {
				const unsigned char *bytes = (const unsigned char *)data.bytes;
				char snippet[200];
				size_t n = data.length < sizeof(snippet) - 1 ? data.length : sizeof(snippet) - 1;
				for (size_t i = 0; i < n; i++) {
					unsigned char c = bytes[i];
					snippet[i] = (c >= 32 && c < 127) ? (char)c : (c == '\n' || c == '\r' || c == '\t') ? ' ' : '.';
				}
				snippet[n] = 0;
				say("AIASSession: SRP response %lu bytes not a plist: [%s]", (unsigned long)data.length, snippet);
			}
		} else if (data == nil || data.length == 0) {
			say("AIASSession: SRP response empty");
		}
		if (error != nil) {
			say("AIASSession: SRP task completed with error: %s", [[error description] UTF8String] ?: "?");
		}
	} @catch (NSException *exception) {
		say("AIASSession: response inspection failed: %s", exception.reason.UTF8String ?: "(no reason)");
	}
	if (original_aias_did_complete != NULL) {
		original_aias_did_complete(self, cmd, session, task, error);
	}
}

/* fairplay-61: capture of the sign-in responses that do NOT pass through AIASSession's delegate
 * (gsas.apple.com/grandslam/GsService2/postdata, gsa.apple.com/auth/verify/trusteddevice/securitycode):
 * until now the log could only show that the request went out and that StoreServices mapped the
 * answer to "Unknown dialog from error: (null)". The completion handlers of NSURLSession are wrapped
 * for the auth hosts -- pass-through, the request and the response are only read -- and the plain
 * (delegate) constructor logs the request body, which is all it can see. */
static const char kAuthCaptureWrappedKey = 0;
/* fairplay-124b: X-DSID captured pre-strip on the plain/delegate path (the wrapped path
 * already passes it via capturedDsid); keyed on the TASK here (the complete callback only
 * has the task, whose originalRequest may be an immutable copy without our headers).
 * Declared here, BEFORE our_data_task_plain, so the association compiles in order. */
static const char kNativeStoreDsidKey = 0;

static bool
auth_capture_want(id request)
{
	if (![request isKindOfClass:[NSURLRequest class]]) {
		return false;
	}
	NSString *host = [[(NSURLRequest *)request URL] host].lowercaseString;
	if (host == nil) {
		return false;
	}
	if ([host isEqualToString:@"gsa.apple.com"] || [host isEqualToString:@"gsas.apple.com"] ||
	    [host isEqualToString:@"idmsa.apple.com"] || [host isEqualToString:@"appleid.apple.com"] ||
	    [host isEqualToString:@"setup.icloud.com"]) {
		return true;
	}
	/* fairplay-68: capture (never align) the App Store's own call after the IDMS check-in */
	if ([host isEqualToString:@"apple.com"] || [host isEqualToString:@"www.apple.com"] ||
	    [host isEqualToString:@"itunes.apple.com"] || [host isEqualToString:@"buy.itunes.apple.com"] ||
	    [host isEqualToString:@"sandbox.itunes.apple.com"] || [host isEqualToString:@"apps.apple.com"] ||
	    [host isEqualToString:@"amp-api.apps.apple.com"] || [host hasSuffix:@".itunes.apple.com"]) {
		return true;
	}
	/* fairplay-73: the NAC/Absinthe certificate path (imsg docs03) that may gate qualify/cert */
	return [host hasSuffix:@".ess.apple.com"];
}

static void
auth_capture_snippet(NSMutableString *line, NSData *data)
{
	const unsigned char *bytes = (const unsigned char *)data.bytes;
	char snippet[300];
	size_t n = data.length < sizeof(snippet) - 1 ? data.length : sizeof(snippet) - 1;
	for (size_t i = 0; i < n; i++) {
		unsigned char c = bytes[i];
		snippet[i] = (c >= 32 && c < 127) ? (char)c : (c == '\n' || c == '\r' || c == '\t') ? ' ' : '.';
	}
	snippet[n] = 0;
	[line appendFormat:@" [%s]", snippet];
}

static void
auth_capture_value(NSMutableString *line, NSString *key, id value)
{
	NSString *text = [value isKindOfClass:[NSData class]]
	                       ? [NSString stringWithFormat:@"<%luB>", (unsigned long)[(NSData *)value length]]
	                       : [value description];
	if (text.length > 160) {
		text = [[text substringToIndex:160] stringByAppendingString:@"..."];
	}
	[line appendFormat:@" %s=%s", key.UTF8String, text.UTF8String];
}

static void
auth_capture_status(NSMutableString *line, id dict, const char *where)
{
	if (![dict isKindOfClass:[NSDictionary class]]) {
		return;
	}
	[line appendFormat:@" %s={%s}", where, keys_or_dash(dict).UTF8String];
	for (NSString *key in @[@"ec", @"hsc", @"em", @"ed", @"au", @"rsh"]) {
		id value = dict_get_ci(dict, key);
		if (value != nil && ![value isKindOfClass:[NSData class]]) {
			auth_capture_value(line, key, value);
		}
	}
}

static void
auth_capture_log(id request, id data, id response, id error, id upload_body, const char *phase)
{
	@try {
		NSURLRequest *req = (NSURLRequest *)request;
		NSMutableString *line = [NSMutableString stringWithFormat:@"auth-capture %s: %s %s", phase,
		    (req.HTTPMethod ?: @"?").UTF8String, (req.URL.absoluteString ?: @"?").UTF8String];
		/* names only: header values carry the identity token and anisette material */
		NSArray *req_names = [[[req allHTTPHeaderFields] allKeys] sortedArrayUsingSelector:@selector(compare:)];
		if (req_names.count > 0) {
			[line appendFormat:@" req-h=[%s]",
			    [[req_names componentsJoinedByString:@", "] UTF8String]];
		}
		id reqbody = upload_body != nil ? upload_body : req.HTTPBody;
		if ([reqbody isKindOfClass:[NSData class]] && [(NSData *)reqbody length] > 0) {
			id plist = [NSPropertyListSerialization propertyListWithData:reqbody options:0 format:NULL error:NULL];
			if ([plist isKindOfClass:[NSDictionary class]]) {
				[line appendFormat:@" req-keys=%s", keys_or_dash(plist).UTF8String];
				for (NSString *key in (NSDictionary *)plist) { /* second level: what the request carries */
					id sub = [(NSDictionary *)plist objectForKey:key];
					if ([sub isKindOfClass:[NSDictionary class]]) {
						[line appendFormat:@" %s={%s}", key.UTF8String, keys_or_dash(sub).UTF8String];
					}
				}
			} else {
				[line appendFormat:@" req=%luB", (unsigned long)[(NSData *)reqbody length]];
				auth_capture_snippet(line, reqbody);
			}
		}
		if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
			NSHTTPURLResponse *http = response;
			[line appendFormat:@" HTTP=%ld", (long)http.statusCode];
			/* fairplay-105: these two go BEFORE resp-h -- on a response with an unusually long
			 * header-name list, resp-h alone can run the line past the console's length limit, and
			 * the capture is read back on-device over serial truncated before Content-Length ever gets
			 * appended; the fields that settle whether this capture caught a rejection matter more than
			 * the full header-name list, so they go first now. (fairplay-68: the edge explains a
			 * rejection in these two, not in the body.) */
			for (NSString *want in @[@"x-apple-reason-code", @"Content-Length"]) {
				for (NSString *key in http.allHeaderFields) {
					if ([key caseInsensitiveCompare:want] == NSOrderedSame) {
						[line appendFormat:@" %s=%s", want.UTF8String,
						    [[http.allHeaderFields[key] description] UTF8String]];
						break;
					}
				}
			}
			NSArray *resp_names = [[[http allHeaderFields] allKeys]
			    sortedArrayUsingSelector:@selector(compare:)];
			if (resp_names.count > 0) {
				[line appendFormat:@" resp-h=[%s]",
				    [[resp_names componentsJoinedByString:@", "] UTF8String]];
			}
			id cookie = http.allHeaderFields[@"Set-Cookie"];
			if ([cookie isKindOfClass:[NSString class]]) {
				/* names only: the values are session material */
				NSMutableString *names = [NSMutableString string];
				for (NSString *piece in [(NSString *)cookie componentsSeparatedByString:@","]) {
					NSRange eq = [piece rangeOfString:@"="];
					if (eq.location == NSNotFound) {
						continue;
					}
					NSString *name = [[piece substringToIndex:eq.location]
					    stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
					if (name.length > 0) {
						[names appendFormat:@"%@ ", name];
					}
				}
				[line appendFormat:@" set-cookie=[%s]", names.UTF8String];
			}
		}
		if (error != nil) {
			auth_capture_value(line, @"error", error);
		}
		if ([data isKindOfClass:[NSData class]] && [(NSData *)data length] > 0) {
			NSData *d = data;
			[line appendFormat:@" body=%lu", (unsigned long)d.length];
			id plist = [NSPropertyListSerialization propertyListWithData:d options:0 format:NULL error:NULL];
			if (![plist isKindOfClass:[NSDictionary class]]) {
				plist = [NSJSONSerialization JSONObjectWithData:d options:0 error:NULL];
			}
			if ([plist isKindOfClass:[NSDictionary class]]) {
				[line appendFormat:@" top=%s", keys_or_dash(plist).UTF8String];
				id resp = dict_get_ci(plist, @"Response");
				auth_capture_status(line, dict_get_ci(plist, @"Status"), "Status");
				if ([resp isKindOfClass:[NSDictionary class]]) {
					auth_capture_status(line, dict_get_ci(resp, @"Status"), "Response.Status");
				}
				for (NSString *key in @[@"dialog", @"user-intervention", @"customerMessage", @"errorMessage",
				                         @"title", @"message", @"status", @"status-message", @"ErrorID",
				                         @"localizedError", @"description"]) {
					id value = dict_get_ci(plist, key);
					if (value != nil && ![value isKindOfClass:[NSDictionary class]]) {
						auth_capture_value(line, key, value);
					}
				}
			} else {
				auth_capture_snippet(line, d);
			}
		}
		say("%s", line.UTF8String);
	} @catch (NSException *exception) {
		say("auth-capture: inspection failed: %s", exception.reason.UTF8String ?: "(no reason)");
	}
}

static id (*original_data_task_wrapped)(id, SEL, id, id);
static id (*original_upload_task_wrapped)(id, SEL, id, id, id);
static id (*original_data_task_plain)(id, SEL, id);
static void auth_capture_watch(id session, id request); /* defined after our_data_task_plain */

/* fairplay-67: setup.icloud.com/setup/qualify/cert is created ("sent") but its completion never
 * fires on the device while the same URL answers 200/2385 in0.4 s from a host -- log every resume
 * of an auth task to tell "never resumed" (caller logic) from "resumed, connection swallowed". */
static void (*original_task_resume)(id, SEL);
static void
our_task_resume(id self, SEL cmd)
{
	@try {
		id req = [(NSURLSessionTask *)self originalRequest];
		if (auth_capture_want(req)) {
			NSURLRequest *rq = (NSURLRequest *)req;
			say("auth-capture resume: %s %s state=%ld",
			    (rq.HTTPMethod ?: @"?").UTF8String, (rq.URL.absoluteString ?: @"?").UTF8String,
			    (long)[(NSURLSessionTask *)self state]);
		}
	} @catch (NSException *exception) {
		say("auth-capture resume log failed: %s", exception.reason.UTF8String ?: "(no reason)");
	}
	if (original_task_resume != NULL) {
		original_task_resume(self, cmd);
	}
}

/* fairplay-68: qualify/cert is created but never resumed -- a cancel here means the caller gave up
 * on it (logic), neither resume nor cancel means the task is stuck suspended. */
static void (*original_task_cancel)(id, SEL);
static void
our_task_cancel(id self, SEL cmd)
{
	@try {
		id req = [(NSURLSessionTask *)self originalRequest];
		if (auth_capture_want(req)) {
			say("auth-capture cancel: %s",
			    ([(NSURLRequest *)req URL].absoluteString ?: @"?").UTF8String);
		}
	} @catch (NSException *exception) {
		say("auth-capture cancel log failed: %s", exception.reason.UTF8String ?: "(no reason)");
	}
	if (original_task_cancel != NULL) {
		original_task_cancel(self, cmd);
	}
}

/* fairplay-79: the device's postdata (gsas.../Gsservice2/postdata) carries HB-Token, MD-LU,
 * SRL-NO, Client-Info, Device-Id -- but NOT X-Apple-I-MD/MD-M/MD-RINFO; host run fairplay-79:
 * dropping those three turns 200/interval into 200 {ec=-22410, sec=-1}, the payload StoreServices
 * cannot map (Unknown dialog). The akd asked anisetteDataForURLRequest for this URL but never
 * copied the OTP/MID/rinfo into the headers: put them there at task creation.
 *
 * fairplay-83 (host, gsa-srp-probe.py GSA_PROBE_POSTDATA=1, real account): confirmed off-device
 * that the three headers being PRESENT is what turns the server's answer into 200/interval,
 * independent of the rest of the body -- and that replaying the device's own first postdata body
 * (no cfuids/noptkn) reproduces its exact 200/empty symptom. On the device (fairplay-81) this
 * function logged "headers added" yet the reply stayed empty: the old code only set a header when
 * `valueForHTTPHeaderField:` was nil, so if akd had already put ANY value there -- even one that
 * does not match the session the request is actually going out for -- ours was skipped, while the
 * log below fired unconditionally either way and claimed "added" regardless. Now the three headers
 * are always forced to the provisioning identity's own values for this request, and the log says
 * plainly whether each one replaced akd's own or filled an empty slot. */
static id
postdata_add_anisette_headers(id request)
{
	@try {
		if (![request isKindOfClass:[NSMutableURLRequest class]]) {
			return request;
		}
		NSMutableURLRequest *rq = (NSMutableURLRequest *)request;
		if (![rq.URL.host isEqualToString:@"gsas.apple.com"] ||
		    ![rq.URL.path containsString:@"postdata"]) {
			return request;
		}
		const auto ah = AnisetteProvider::shared().headers();
		NSString *had_md = [rq valueForHTTPHeaderField:@"X-Apple-I-MD"];
		NSString *had_mid = [rq valueForHTTPHeaderField:@"X-Apple-I-MD-M"];
		NSString *had_rinfo = [rq valueForHTTPHeaderField:@"X-Apple-I-MD-RINFO"];

		set_request_header(rq, ns(ah.one_time_password), @"X-Apple-I-MD");
		set_request_header(rq, ns(ah.machine_id), @"X-Apple-I-MD-M");
		set_request_header(rq, [NSString stringWithFormat:@"%llu", (unsigned long long)ah.routing_info],
		                   @"X-Apple-I-MD-RINFO");
		say("postdata: anisette headers forced (MD %lu chars, MID %lu chars, rinfo present; akd had "
		    "MD=%s MID=%s RINFO=%s before)",
		    (unsigned long)ns(ah.one_time_password).length, (unsigned long)ns(ah.machine_id).length,
		    had_md != nil ? "yes" : "no", had_mid != nil ? "yes" : "no", had_rinfo != nil ? "yes" : "no");
	} @catch (NSException *exception) {
		say("postdata: anisette header add failed: %s", exception.reason.UTF8String ?: "(no reason)");
	}
	return request;
}

/*
 * fairplay-118: fairplay-117's header strip, done inside our_set_http_body (-setHTTPBody:), did
 * not survive to the wire -- the "auth-capture sent" log (read right here, at task-creation time,
 * the true last mile before the task goes out) still showed Cookie/X-DSID/X-Apple-Store-Front/
 * X-Apple-ADSID/etc. back on the request. accountsd evidently finishes decorating the request
 * with its own identity/session headers (most likely through -setAllHTTPHeaderFields:, which this
 * file already wraps for logging as our_set_all_headers but did not use to strip) AFTER -
 * setHTTPBody: returns and BEFORE the data/upload task is created. Strip them again here, once
 * more, at the one point nothing else runs after: this is the same header set fairplay-117 named,
 * kept in one place so both strips cannot drift apart.
 */
static id
native_login_strip_extra_headers(id request)
{
	/* fairplay-120 (review): our own probe tasks go through these same swizzles; the probe's
	 * first step must reach the wire WITH the stale I-MD trio to earn RP, so never strip it. */
	if (g_native_probe_in_flight) {
		return request;
	}
	@try {
		if (![request isKindOfClass:[NSMutableURLRequest class]]) {
			return request;
		}
		NSMutableURLRequest *rq = (NSMutableURLRequest *)request;
		if (![rq.URL.host isEqualToString:@"auth.itunes.apple.com"] ||
		    ![rq.URL.path containsString:@"/auth/v1/native"]) {
			return request;
		}
		/* fairplay-120: strip ONLY the session/identity excess the validated chain never
		 * carries. The client-identity headers it DOES carry are kept (and normalized
		 * below): Client-Application is not in the wirelog's native attempts as sent by the
		 * stock client, but Tz/Locale/TimeZone/Accept-Language/Md-Lu are -- fairplay-118
		 * removed them all, which the host-validated wire contradicts. */
		NSArray<NSString *> *extra = @[
		    @"Cookie", @"X-DSID", @"X-Apple-Store-Front", @"X-Apple-ADSID",
		    @"X-Apple-Ignore-Account-Conversion",
		    @"X-Apple-I-MD", @"X-Apple-I-MD-M", @"X-Apple-I-MD-RINFO",
		    @"X-Apple-I-Md-Lu", @"X-Apple-I-Md-Rinfo",
		    @"X-Apple-I-TimeZone", @"X-Apple-Locale", @"X-Apple-I-Locale",
		    @"X-Apple-I-Client-Time", @"X-Apple-I-Srl-No",
		];
		NSUInteger removed = 0;
		for (NSString *field in extra) {
			if ([rq valueForHTTPHeaderField:field] != nil) {
				removed++;
			}
			[rq setValue:nil forHTTPHeaderField:field];
		}
		/* fairplay-120: normalize the client-identity headers the validated chain carries
		 * (fairplay-115 wirelog) instead of deleting them (fairplay-118's mistake). */
		[rq setValue:@(kIpatoolAgent) forHTTPHeaderField:@"User-Agent"];
		[rq setValue:@"application/x-apple-plist" forHTTPHeaderField:@"Content-Type"];
		[rq setValue:@"me.majd.ipatool" forHTTPHeaderField:@"X-Apple-Client-Application"];
		[rq setValue:@"0" forHTTPHeaderField:@"X-Apple-Tz"];
		if ([rq valueForHTTPHeaderField:@"Accept-Language"] != nil) {
			[rq setValue:@"en" forHTTPHeaderField:@"Accept-Language"];
		}
		if (removed > 0) {
			say("auth/v1/native: re-stripped %lu header(s) accountsd re-added after setHTTPBody: "
			    "(fairplay-118) and normalized client identity (fairplay-120)",
			    (unsigned long)removed);
		}
	} @catch (NSException *exception) {
		say("auth/v1/native: header re-strip failed: %s", exception.reason.UTF8String ?: "(no reason)");
	}
	return request;
}


/* fairplay-126: store SM handling with RESEND (maintainer decision, following tiann/iauth's
 * post_with_amd_retry precedent -- same NSURLSession layer). The SM arrives on the real
 * attempt's own response with its SIM in x-apple-amd-data. We sync the persisted store profile,
 * then RE-SEND the identical body ourselves (fresh AMD from the synced profile, re-signed, on
 * the continuous probe session, synchronously) and return THAT response -- the caller sees
 * exactly one response. Explicit trade-off: the same password body goes out twice within one
 * user attempt (server attempt-counting, not credential exposure); the caller's own retry
 * policy still applies to the delivered response. Guarded to once per request OBJECT via
 * kNativeSmResentKey, so a second SM is delivered as-is instead of looping. Returns nil when
 * there is no resend (not SM / RP / refused / error): deliver the original response. */
static const char kNativeSmResentKey = 0;
static const char kNativeReqBodyKey = 0;

static NSDictionary *
native_sm_resend(NSURLRequest *request, NSData *body)
{
	NSDictionary *result = nil;
	@try {
		if (body == nil || body.length == 0) {
			say("store SM resend: no captured body for this request -- resend skipped (first response delivered)");
			return nil;
		}
		NSMutableURLRequest *retry = [request mutableCopy];
		if (retry == nil) return nil;
		retry.HTTPBody = body;
		retry = native_login_strip_extra_headers(retry);
		if (![retry isKindOfClass:[NSMutableURLRequest class]]) return nil;
		const auto amd = AnisetteProvider::shared().store_headers();
		[retry setValue:ns(amd.one_time_password) forHTTPHeaderField:@"X-Apple-Amd"];
		[retry setValue:ns(amd.machine_id) forHTTPHeaderField:@"X-Apple-Amd-M"];
		NSData *sig = sapd_sign_action(body);
		if (sig != nil) {
			[retry setValue:[sig base64EncodedStringWithOptions:0] forHTTPHeaderField:@"X-Apple-ActionSignature"];
		}
		objc_setAssociatedObject(retry, (const void *)&kNativeSmResentKey, @YES,
		                         OBJC_ASSOCIATION_RETAIN_NONATOMIC);
		__block NSData *rData = nil;
		__block NSInteger rStatus = 0;
		__block NSDictionary *rHeaders = nil;
		__block NSError *rError = nil;
		dispatch_semaphore_t done = dispatch_semaphore_create(0);
		NSURLSessionDataTask *task = [native_probe_session()
		    dataTaskWithRequest:retry
		      completionHandler:^(NSData *d, NSURLResponse *r, NSError *e) {
			      rData = d; rError = e;
			      if ([r isKindOfClass:[NSHTTPURLResponse class]]) {
				      rStatus = ((NSHTTPURLResponse *)r).statusCode;
				      rHeaders = ((NSHTTPURLResponse *)r).allHeaderFields;
			      }
			      dispatch_semaphore_signal(done);
		      }];
		[task resume];
		bool ok = dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_SEC)) == 0 &&
		          rError == nil && rStatus > 0;
		if (!ok) {
			say("store SM resend: no usable second response (status=%ld)", (long)rStatus);
			return nil;
		}
		NSMutableDictionary *info = [NSMutableDictionary dictionary];
		info[@"__status"] = @(rStatus);
		if (rData != nil) info[@"__data"] = rData;
		if (rHeaders != nil) info[@"__headers"] = rHeaders;
		result = info;
	} @catch (NSException *exception) {
		say("store SM resend failed: %s", exception.reason.UTF8String ?: "(no reason)");
		return nil;
	}
	return result;
}

static NSDictionary *
native_handle_store_sm(NSURLRequest *request, id response, id data, NSString *dsidPreStrip, NSData *reqBody)
{
	@try {
		if (![response isKindOfClass:[NSHTTPURLResponse class]] || data == nil) return nil;
		NSURL *url = [(NSURLRequest *)request URL];
		if (url == nil || ![url.host isEqualToString:@"auth.itunes.apple.com"] ||
		    ![url.path containsString:@"/auth/v1/native"]) return nil;
		if (objc_getAssociatedObject(request, (const void *)&kNativeSmResentKey) != nil) {
			say("store SM resend: already resent for this request object; delivering as-is");
			return nil;
		}
		NSHTTPURLResponse *resp = (NSHTTPURLResponse *)response;
		NSString *action = nil;
		id challengeB64 = nil;
		for (NSString *name in resp.allHeaderFields) {
			if ([name caseInsensitiveCompare:@"x-apple-amd-action"] == NSOrderedSame) action = resp.allHeaderFields[name];
			if ([name caseInsensitiveCompare:@"x-apple-amd-data"] == NSOrderedSame) challengeB64 = resp.allHeaderFields[name];
		}
		if (![action isKindOfClass:[NSString class]] ||
		    [action caseInsensitiveCompare:@"SM"] != NSOrderedSame) return nil;
		NSData *sim = [challengeB64 isKindOfClass:[NSString class]]
		                  ? [[NSData alloc] initWithBase64EncodedString:challengeB64 options:NSDataBase64DecodingIgnoreUnknownCharacters] : nil;
		if (sim == nil || sim.length != 32) {
			say("store SM: action SM but data is %lu bytes, need 32 -- not syncing", (unsigned long)(sim != nil ? sim.length : 0));
			return nil;
		}
		NSString *dsid = dsidPreStrip;
		/* fairplay-126 (re-review ALTA): mark the ENTRY request as resent BEFORE sync/resend,
		 * so a reused original request object can never trigger a second resend. The retry
		 * object keeps its own mark as before. */
		objc_setAssociatedObject(request, (const void *)&kNativeSmResentKey, @YES,
		                         OBJC_ASSOCIATION_RETAIN_NONATOMIC);
		try {
			auto sync = AnisetteProvider::shared().store_sync_from_challenge(sim, dsid);
			if (sync.needs_reprovision) {
				say("store SM: sync answered RP -- profile erased, next attempt re-provisions via SP");
				return nil;
			}
			if (!sync.synced) {
				say("store SM: sync refused by server -- keeping profile as-is, no resend, no AMD refresh");
				return nil;
			}
			say("store SM: sync done (synced=1); resending the same body once with fresh AMD");
		} catch (const std::exception &error) {
			say("store SM handling failed (C++): %s", error.what());
			return nil;
		}
		return native_sm_resend(request, reqBody);
	} @catch (NSException *exception) {
		say("store SM handling failed: %s", exception.reason.UTF8String ?: "(no reason)");
		return nil;
	}
}

static id
our_data_task_wrapped(id self, SEL cmd, id request, id handler)
{
	request = mme_v1_rewrite(request);
	request = postdata_add_anisette_headers(request);
	/* fairplay-123 (re-review ALTA-1): capture X-DSID BEFORE the strip removes it; the SM
	 * handler needs it long after the strip has run. Never logged. */
	NSString *dsidPreStrip = [request isKindOfClass:[NSURLRequest class]]
	                             ? [(NSURLRequest *)request valueForHTTPHeaderField:@"X-DSID"] : nil;
	request = native_login_strip_extra_headers(request);
	if (handler != nil && auth_capture_want(request)) {
		objc_setAssociatedObject(request, (const void *)&kAuthCaptureWrappedKey, @YES,
		                         OBJC_ASSOCIATION_RETAIN_NONATOMIC);
		void (^original)(id, id, id) = (void (^)(id, id, id))handler;
		id captured = request;
		NSString *capturedDsid = dsidPreStrip;
		/* fairplay-126: capture the exact body bytes to resend (never logged). */
		NSData *capturedBody = [(NSURLRequest *)request HTTPBody];
		handler = [^(id data, id response, id error) {
			auth_capture_log(captured, data, response, error, nil, "reply");
			NSDictionary *resent = native_handle_store_sm(captured, response, data, capturedDsid, capturedBody);
			if (resent != nil) {
				NSData *data2 = resent[@"__data"] ?: data;
				id response2 = response;
				NSDictionary *hdrs2 = resent[@"__headers"];
				NSNumber *status2 = resent[@"__status"];
				if ([hdrs2 isKindOfClass:[NSDictionary class]] && status2 != nil) {
					NSURL *u2 = [(NSURLRequest *)captured URL];
					response2 = [[NSHTTPURLResponse alloc] initWithURL:u2 statusCode:[status2 integerValue] HTTPVersion:@"HTTP/1.1" headerFields:hdrs2];
				}
				say("store SM resend delivered (status=%ld, bytes=%lu); original completion gets the second response", (long)(status2 ? [status2 integerValue] : 0), (unsigned long)(data2 ? data2.length : 0));
				original(data2, response2, nil);
				return;
			}
			original(data, response, error);
		} copy];
	}
	return ((id (*)(id, SEL, id, id))original_data_task_wrapped)(self, cmd, request, handler);
}

static id
our_upload_task_wrapped(id self, SEL cmd, id request, id body, id handler)
{
	request = mme_v1_rewrite(request);
	request = postdata_add_anisette_headers(request);
	request = native_login_strip_extra_headers(request);
	if (handler != nil && auth_capture_want(request)) {
		objc_setAssociatedObject(request, (const void *)&kAuthCaptureWrappedKey, @YES,
		                         OBJC_ASSOCIATION_RETAIN_NONATOMIC);
		void (^original)(id, id, id) = (void (^)(id, id, id))handler;
		id captured = request;
		handler = [^(id data, id response, id error) {
			auth_capture_log(captured, data, response, error, body, "reply");
			original(data, response, error);
		} copy];
	}
	return ((id (*)(id, SEL, id, id, id))original_upload_task_wrapped)(self, cmd, request, body, handler);
}

static id
our_data_task_plain(id self, SEL cmd, id request)
{
	request = mme_v1_rewrite(request);
	request = postdata_add_anisette_headers(request);
	/* fairplay-124b: capture X-DSID pre-strip for the SM handler on this path (see
	 * kNativeStoreDsidKey); associated to the TASK below once it exists. Never logged. */
	NSString *dsidPreStripPlain = [request isKindOfClass:[NSURLRequest class]]
	                                  ? [(NSURLRequest *)request valueForHTTPHeaderField:@"X-DSID"] : nil;
	request = native_login_strip_extra_headers(request);
	if (auth_capture_want(request) &&
	    objc_getAssociatedObject(request, (const void *)&kAuthCaptureWrappedKey) == nil) {
		auth_capture_log(request, nil, nil, nil, nil, "sent");
		auth_capture_watch(self, request);
	}
	id task = ((id (*)(id, SEL, id))original_data_task_plain)(self, cmd, request);
	if (task != nil && dsidPreStripPlain != nil) {
		objc_setAssociatedObject(task, (const void *)&kNativeStoreDsidKey, dsidPreStripPlain,
		                         OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
	/* fairplay-126: exact body bytes for a possible SM resend on this path (never logged);
	 * associated to the TASK because originalRequest.HTTPBody may be nil/stripped by then. */
	NSData *reqBodyPlain = [request isKindOfClass:[NSURLRequest class]] ? [(NSURLRequest *)request HTTPBody] : nil;
	if (task != nil && reqBodyPlain != nil) {
		objc_setAssociatedObject(task, (const void *)&kNativeReqBodyKey, reqBodyPlain,
		                         OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
	return task;
}

/* fairplay-62: the akd sign-in tasks (lookup/v2, postdata) are built with the plain, delegate-based
 * constructor, so the completion wrapper never sees the reply (first fairplay-62 run: "sent" with
 * no "reply"). The first auth task of a session names its delegate; that class's URLSession
 * callbacks are then wrapped once per class, reading the reply exactly like the completion wrapper
 * and still calling whatever was there. Only real implementations are wrapped (an inherited one is
 * shadowed on this class alone); a forwarding proxy or a class with no URLSession methods is left
 * untouched -- never break akd's own delegate to read a log line. */
static const char kAuthCaptureDataKey = 0;
static const char kAuthCaptureResponseKey = 0;

struct auth_capture_class {
	Class cls;
	IMP receive_response;
	IMP receive_data;
	IMP complete;
};
static auth_capture_class auth_capture_classes[8];
static int auth_capture_class_count = 0;
static std::mutex auth_capture_mu;

static auth_capture_class *
auth_capture_find(Class cls)
{
	for (int i = 0; i < auth_capture_class_count; i++) {
		if (auth_capture_classes[i].cls == cls) {
			return &auth_capture_classes[i];
		}
	}
	return NULL;
}

static void our_aic_receive_response(id, SEL, id, id, id, void (^)(id, long));
static void our_aic_receive_data(id, SEL, id, id, id);
static void our_aic_complete(id, SEL, id, id, id);

/* Put ours in place of the class's own (or inherited) implementation, returning what was there. */
static IMP
auth_capture_install(Class cls, SEL sel, IMP ours)
{
	Method method = class_getInstanceMethod(cls, sel);
	IMP inherited = method != NULL ? method_getImplementation(method) : NULL;
	const char *types = method != NULL ? method_getTypeEncoding(method) : "v@:@@?";
	if (class_addMethod(cls, sel, ours, types)) {
		return inherited;
	}
	return method_setImplementation(class_getInstanceMethod(cls, sel), ours);
}

static void
auth_capture_watch(id session, id request)
{
	if (![session isKindOfClass:[NSURLSession class]]) {
		return;
	}
	id delegate = nil;
	@try {
		delegate = [(NSURLSession *)session delegate];
	} @catch (NSException *exception) {
		return;
	}
	if (delegate == nil) {
		say("auth-capture: no delegate on the session for %s",
		    ([(NSURLRequest *)request URL].absoluteString ?: @"?").UTF8String);
		return;
	}
	SEL sel_resp = sel_registerName("URLSession:dataTask:didReceiveResponse:completionHandler:");
	SEL sel_data = sel_registerName("URLSession:dataTask:didReceiveData:");
	SEL sel_done = sel_registerName("URLSession:task:didCompleteWithError:");
	Class cls = object_getClass(delegate);
	/* Only wrap selectors the delegate really implements: adding one it does not have would change
	 * what the session calls (and a pure forwarder has no Method to wrap). */
	bool any = class_getInstanceMethod(cls, sel_resp) != NULL ||
	           class_getInstanceMethod(cls, sel_data) != NULL || class_getInstanceMethod(cls, sel_done) != NULL;
	if (!any) {
		/* fairplay-97/98: AMSURLDelegateProxy has none of the three selectors in ITS OWN method
		 * list (class_getInstanceMethod finds nothing, which is what blocked this until now) --
		 * fairplay-97 assumed that meant it was an NSProxy, but the on-device log (fairplay-97
		 * run) showed the opposite: this exact "has no URLSession methods" message fired for it,
		 * which only happens AFTER the isKindOfClass:[NSProxy class] branch, meaning the class is
		 * NOT an NSProxy subclass at all -- it is a plain NSObject overriding
		 * -forwardingTargetForSelector: by itself (a common, lighter alternative to NSProxy for
		 * exactly this kind of delegate-forwarding). Ask it the same question regardless of what
		 * it derives from: if it hands back a different, real object whose class implements at
		 * least one of the three, switch to watching THAT class with the same, already-proven
		 * auth_capture_install() below; otherwise fall back to the old honest log line. */
		id real = nil;
		if ([delegate respondsToSelector:@selector(forwardingTargetForSelector:)]) {
			@try {
				real = [delegate forwardingTargetForSelector:sel_resp];
				if (real == nil) {
					real = [delegate forwardingTargetForSelector:sel_data];
				}
				if (real == nil) {
					real = [delegate forwardingTargetForSelector:sel_done];
				}
			} @catch (NSException *exception) {
				real = nil;
			}
		}
		Class real_cls = real != nil ? object_getClass(real) : Nil;
		bool real_any = real_cls != Nil && real != delegate &&
		                (class_getInstanceMethod(real_cls, sel_resp) != NULL ||
		                 class_getInstanceMethod(real_cls, sel_data) != NULL ||
		                 class_getInstanceMethod(real_cls, sel_done) != NULL);
		if (!real_any) {
			say("auth-capture: delegate %s has no URLSession methods (forwardingTargetForSelector: %s): "
			    "reply not captured", class_getName(cls),
			    real == nil ? "nil" : class_getName(real_cls));
			return;
		}
		say("auth-capture: delegate %s forwards to %s -- watching that instead",
		    class_getName(cls), class_getName(real_cls));
		delegate = real;
		cls = real_cls;
	}
	std::lock_guard<std::mutex> guard(auth_capture_mu);
	if (auth_capture_find(cls) != NULL || auth_capture_class_count >= 8) {
		return;
	}
	auth_capture_class *slot = &auth_capture_classes[auth_capture_class_count];
	slot->cls = cls;
	slot->receive_response = class_getInstanceMethod(cls, sel_resp) != NULL
	                             ? auth_capture_install(cls, sel_resp, (IMP)our_aic_receive_response)
	                             : NULL;
	slot->receive_data = class_getInstanceMethod(cls, sel_data) != NULL
	                         ? auth_capture_install(cls, sel_data, (IMP)our_aic_receive_data)
	                         : NULL;
	slot->complete = class_getInstanceMethod(cls, sel_done) != NULL
	                     ? auth_capture_install(cls, sel_done, (IMP)our_aic_complete)
	                     : NULL;
	auth_capture_class_count++;
	say("auth-capture: delegate %s watched (reply capture)", class_getName(cls));
}

static void
our_aic_receive_response(id self, SEL cmd, id session, id task, id response, void (^handler)(id, long))
{
	if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
		objc_setAssociatedObject(task, (const void *)&kAuthCaptureResponseKey, response,
		                         OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	}
	IMP original = NULL;
	{
		std::lock_guard<std::mutex> guard(auth_capture_mu);
		auth_capture_class *slot = auth_capture_find(object_getClass(self));
		original = slot != NULL ? slot->receive_response : NULL;
	}
	if (original != NULL) {
		((void (*)(id, SEL, id, id, id, id))original)(self, cmd, session, task, response, handler);
	} else if (handler != nil) {
		handler(response, 1); /* NSURLSessionResponseAllow, as the default */
	}
}

static void
our_aic_receive_data(id self, SEL cmd, id session, id task, id data)
{
	if ([data isKindOfClass:[NSData class]]) {
		NSMutableData *buffer = objc_getAssociatedObject(task, (const void *)&kAuthCaptureDataKey);
		if (buffer == nil) {
			buffer = [NSMutableData data];
			objc_setAssociatedObject(task, (const void *)&kAuthCaptureDataKey, buffer,
			                         OBJC_ASSOCIATION_RETAIN_NONATOMIC);
		}
		if (buffer.length + [(NSData *)data length] <= 262144) {
			[buffer appendData:(NSData *)data];
		}
	}
	IMP original = NULL;
	{
		std::lock_guard<std::mutex> guard(auth_capture_mu);
		auth_capture_class *slot = auth_capture_find(object_getClass(self));
		original = slot != NULL ? slot->receive_data : NULL;
	}
	if (original != NULL) {
		((void (*)(id, SEL, id, id, id))original)(self, cmd, session, task, data);
	}
}

static void
our_aic_complete(id self, SEL cmd, id session, id task, id error)
{
	@try {
		id request = nil;
		@try {
			request = [(NSURLSessionTask *)task originalRequest];
		} @catch (NSException *exception) {
			request = nil;
		}
		if (auth_capture_want(request)) {
			/* fairplay-124b: handle store SM on THIS path too (delegate/plain is what accountsd
			 * actually uses -- the wrapped completion handler never sees its reply). Runs BEFORE
			 * the original complete below, exactly like the wrapped handler; exceptions are
			 * contained inside native_handle_store_sm. */
			id storedDsid = objc_getAssociatedObject(task, (const void *)&kNativeStoreDsidKey);
			id preStripDsid = storedDsid ?: [(NSURLRequest *)request valueForHTTPHeaderField:@"X-DSID"];
			id completeResponse = objc_getAssociatedObject(task, (const void *)&kAuthCaptureResponseKey);
			id completeData = objc_getAssociatedObject(task, (const void *)&kAuthCaptureDataKey);
			if (completeResponse == nil) { @try { completeResponse = [(NSURLSessionTask *)task response]; } @catch (NSException *e) { completeResponse = nil; } }
			/* fairplay-126 (re-review MÉDIA-1): the delegate path CANNOT deliver a second response
			 * (didReceiveData already ran with the first body's bytes; task.response is fixed).
			 * So here we sync ONLY (reqBody=nil => handler never resends) and let the caller's next
			 * attempt read the synced profile via our_ams_add_anisette. The buffer/response swap
			 * below is kept only for the auth-capture LOG, not for delivery, and is a no-op in
			 * practice (resentInfo is nil on this path). Resend delivery lives in the wrapped path. */
			id reqBodyStored = objc_getAssociatedObject(task, (const void *)&kNativeReqBodyKey);
			(void)reqBodyStored;
			id resentInfo = native_handle_store_sm(request, completeResponse, completeData, preStripDsid, nil);
			if (resentInfo != nil) {
				id data2 = resentInfo[@"__data"];
				NSDictionary *hdrs2 = resentInfo[@"__headers"];
				NSNumber *status2 = resentInfo[@"__status"];
				id response2 = completeResponse;
				if ([hdrs2 isKindOfClass:[NSDictionary class]] && status2 != nil) {
					response2 = [[NSHTTPURLResponse alloc] initWithURL:[(NSURLRequest *)request URL] statusCode:[status2 integerValue] HTTPVersion:@"HTTP/1.1" headerFields:hdrs2];
				}
				if ([data2 isKindOfClass:[NSData class]]) {
					objc_setAssociatedObject(task, (const void *)&kAuthCaptureDataKey, [data2 mutableCopy], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
				}
				if (response2 != nil) {
					objc_setAssociatedObject(task, (const void *)&kAuthCaptureResponseKey, response2, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
				}
				say("store SM resend delivered on delegate path (status=%ld, bytes=%lu)", (long)(status2 ? [status2 integerValue] : 0), (unsigned long)(data2 ? [data2 length] : 0));
			}
			id buffer = objc_getAssociatedObject(task, (const void *)&kAuthCaptureDataKey);
			id response = objc_getAssociatedObject(task, (const void *)&kAuthCaptureResponseKey);
			if (response == nil) {
				/* the response property survives even when didReceiveResponse was not ours */
				@try {
					response = [(NSURLSessionTask *)task response];
				} @catch (NSException *exception) {
					response = nil;
				}
			}
			auth_capture_log(request, buffer, response, error, nil, "reply");
		}
	} @catch (NSException *exception) {
		say("auth-capture: reply inspection failed: %s", exception.reason.UTF8String ?: "(no reason)");
	}
	objc_setAssociatedObject(task, (const void *)&kAuthCaptureDataKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	objc_setAssociatedObject(task, (const void *)&kAuthCaptureResponseKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	objc_setAssociatedObject(task, (const void *)&kNativeStoreDsidKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	objc_setAssociatedObject(task, (const void *)&kNativeReqBodyKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
	IMP original = NULL;
	{
		std::lock_guard<std::mutex> guard(auth_capture_mu);
		auth_capture_class *slot = auth_capture_find(object_getClass(self));
		original = slot != NULL ? slot->complete : NULL;
	}
	if (original != NULL) {
		((void (*)(id, SEL, id, id, id))original)(self, cmd, session, task, error);
	}
}

#define HAKIOS_AK_HEADER_ADDER(name)                                                           \
	static void (*original_##name)(id, SEL);                                               \
	static void our_##name(id self, SEL cmd)                                               \
	{                                                                                      \
		if (original_##name != NULL) {                                                 \
			original_##name(self, cmd);                                            \
		}                                                                              \
		align_auth_request(self, #name);                                               \
	}
HAKIOS_AK_HEADER_ADDER(ak_addAnisetteHeaders)
HAKIOS_AK_HEADER_ADDER(ak_addAttestationDataHeaders)
HAKIOS_AK_HEADER_ADDER(ak_addClientInfoHeader)
HAKIOS_AK_HEADER_ADDER(ak_addDeviceUDIDHeader)
HAKIOS_AK_HEADER_ADDER(ak_addProvisioningUDIDHeader)
HAKIOS_AK_HEADER_ADDER(ak_addDeviceSerialNumberHeader)
HAKIOS_AK_HEADER_ADDER(ak_addLocalUserUUIDHashHeader)
#undef HAKIOS_AK_HEADER_ADDER


void
our_anisette_url_async(id self, SEL cmd, id request, id completion)
{
	(void)self;
	(void)cmd;
	align_auth_request(request, "anisetteDataForURLRequest");
	void (^block)(id, NSError *) = completion;

	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("anisetteDataForURLRequest:completion: answered in-process");
		block(make_anisette_data(headers), nil);
	} catch (const std::exception &error) {
		say("anisetteDataForURLRequest:completion: failed: %s", error.what());
		block(nil, [NSError errorWithDomain:@"com.hakios.anisette" code:1
		                         userInfo:@{NSLocalizedDescriptionKey : @(error.what())}]);
	}
}

static id
our_anisette_url_sync(id self, SEL cmd, id request, id *error)
{
	(void)self;
	(void)cmd;
	align_auth_request(request, "anisetteDataForURLRequest");
	try {
		const auto headers = AnisetteProvider::shared().headers();
		say("anisetteDataForURLRequest:error: answered in-process");
		return make_anisette_data(headers);
	} catch (const std::exception &exception) {
		say("anisetteDataForURLRequest:error: failed: %s", exception.what());
		return anisette_failure(error, exception);
	}
}

/* Provisioning happens lazily inside headers(); the completion just reports success. */
void
our_provision_async(id self, SEL cmd, id completion)
{
	(void)self;
	(void)cmd;
	void (^block)(id) = completion;

	say("provisionWithCompletion: answered in-process");
	block(nil);
}

/* eraseWithCompletion: is deliberately NOT hooked: calling its completion inside akd made akd SIGBUS
 * on the sign-in attempt (fairplay-17, 01:44:59 and 01:45:09); the original is left alone. */

/*
 * The real one, found by reading two sources, not by guessing: this fork's own notes.md (the
 * category method pattern on NSMutableURLRequest, `ams_addCookiesForAccount:...`,
 * core/docs/ru/notes.md) and ios-hyper's own injection table (melvincarroz/ios-hyper,
 * components/apple-id/src/inject_store.c, read for the selector and class it names -- its C
 * function body is not read or copied, only the fact of where AMS puts the Anisette headers on).
 * Confirmed independently against this fork's own reading of the iOS 16.5 cache
 * (docs/troika/FAIRPLAY-APPSTORE.md): `-[NSMutableURLRequest(AppleMediaServices)
 * ams_addAnisetteHeadersForAccount:type:bag:]`, a category method that mutates the request in
 * place (void return) -- not any of the four hooks above, which answer AuthKit's own account-level
 * (GrandSlam) Anisette, a different "type" from AMS's own Store-bound one ("type: 2" in the log this
 * is answering). ios-hyper's own trick (reuse a header the real adid produced for one request on
 * another) does not apply here: nothing in the troika's own adid produces one at all yet
 * (-45052/-45061). This sets the three headers directly on the request instead.
 */
void
our_ams_add_anisette(id self, SEL cmd, id account, long type, id bag)
{
	(void)cmd;
	(void)account;
	(void)bag;
	try {
		const auto headers = AnisetteProvider::shared().headers();

		((void (*)(id, SEL, id, id))objc_msgSend)(self, sel_registerName("setValue:forHTTPHeaderField:"),
		                                          ns(headers.one_time_password), @"X-Apple-I-MD");
		((void (*)(id, SEL, id, id))objc_msgSend)(self, sel_registerName("setValue:forHTTPHeaderField:"),
		                                          ns(headers.machine_id), @"X-Apple-I-MD-M");
		((void (*)(id, SEL, id, id))objc_msgSend)(
		    self, sel_registerName("setValue:forHTTPHeaderField:"),
		    [NSString stringWithFormat:@"%llu", (unsigned long long)headers.routing_info], @"X-Apple-I-MD-RINFO");
		/*
		 * Stock AMS merges both machines here: type 1 (X-Apple-MD*) and type 2 (X-Apple-AMD*, the store
		 * machine). Add the Store AMD pair too; if its provisioning fails (e.g. offline) keep the MD
		 * headers and say so, never drop the request.
		 */
		try {
			const auto amd = AnisetteProvider::shared().store_headers();
			((void (*)(id, SEL, id, id))objc_msgSend)(self, sel_registerName("setValue:forHTTPHeaderField:"),
			                                          ns(amd.one_time_password), @"X-Apple-AMD");
			((void (*)(id, SEL, id, id))objc_msgSend)(self, sel_registerName("setValue:forHTTPHeaderField:"),
			                                          ns(amd.machine_id), @"X-Apple-AMD-M");
			say("ams_addAnisetteHeadersForAccount:type:bag: (type %ld) answered in-process (MD+AMD)", type);
		} catch (const std::exception &error) {
			say("ams_addAnisetteHeadersForAccount:type:bag: (type %ld) answered in-process (MD only; store AMD: %s)",
			    type, error.what());
		}
	} catch (const std::exception &error) {
		say("ams_addAnisetteHeadersForAccount:type:bag: (type %ld) failed: %s", type, error.what());
	}
}

} // namespace

__attribute__((constructor)) static void
hakios_anisette_init(void)
{
	static const char *targets[] = {"appstored", "AppStore", "accountsd", "amsaccountsd", "akd", "Preferences", "appleaccountd"};
	const char *name = getprogname();
	bool ours = false;

	if (name == NULL) {
		return;
	}
	for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
		if (strcmp(name, targets[i]) == 0) {
			ours = true;
			break;
		}
	}
	if (!ours) {
		return;
	}
	who = name;
	console = open("/dev/console", O_WRONLY | O_NOCTTY);
	say("in");
	original_fetch_async =
	    (void (*)(id, SEL, BOOL, id))swizzle("AKAnisetteProvisioningController",
	                                        "fetchAnisetteDataAndProvisionIfNecessary:withCompletion:",
	                                        (IMP)our_fetch_async);
	original_fetch_sync =
	    (id(*)(id, SEL, BOOL, id *))swizzle("AKAnisetteProvisioningController",
	                                        "fetchAnisetteDataAndProvisionIfNecessary:error:",
	                                        (IMP)our_fetch_sync);
	if (original_fetch_async != NULL) {
		say("[AKAnisetteProvisioningController fetchAnisetteDataAndProvisionIfNecessary:withCompletion:] replaced");
	}
	if (original_fetch_sync != NULL) {
		say("[AKAnisetteProvisioningController fetchAnisetteDataAndProvisionIfNecessary:error:] replaced");
	}
	if (swizzle("AKAnisetteProvisioningController", "legacyAnisetteDataForDSID:withCompletion:",
	           (IMP)our_legacy_controller) != NULL) {
		say("[AKAnisetteProvisioningController legacyAnisetteDataForDSID:withCompletion:] replaced");
	}
	if (swizzle("_AKAnisetteProviderProxy", "fetchAnisetteDataForContext:provisionIfNecessary:withCompletion:",
	           (IMP)our_proxy_fetch) != NULL) {
		say("[_AKAnisetteProviderProxy fetchAnisetteDataForContext:provisionIfNecessary:withCompletion:] replaced");
	}
	if (swizzle("_AKAnisetteProviderProxy", "legacyAnisetteDataForContext:DSID:withCompletion:",
	           (IMP)our_proxy_legacy) != NULL) {
		say("[_AKAnisetteProviderProxy legacyAnisetteDataForContext:DSID:withCompletion:] replaced");
	}
	if (swizzle("AKAnisetteProvisioningController", "provisionWithCompletion:",
	           (IMP)our_provision_async) != NULL) {
		say("[AKAnisetteProvisioningController provisionWithCompletion:] replaced");
	}
	if (swizzle("AKNativeAnisetteService", "fetchAnisetteDataAndProvisionIfNecessary:withCompletion:",
	           (IMP)our_fetch_async) != NULL) {
		say("[AKNativeAnisetteService fetchAnisetteDataAndProvisionIfNecessary:withCompletion:] replaced");
	}
	if (swizzle("AKNativeAnisetteService", "legacyAnisetteDataForDSID:withCompletion:",
	           (IMP)our_legacy_controller) != NULL) {
		say("[AKNativeAnisetteService legacyAnisetteDataForDSID:withCompletion:] replaced");
	}
	if (swizzle("AKNativeAnisetteService", "provisionAnisetteWithCompletion:",
	           (IMP)our_provision_async) != NULL) {
		say("[AKNativeAnisetteService provisionAnisetteWithCompletion:] replaced");
	}
	original_native_sync = (void (*)(id, SEL, id, id))swizzle("AKNativeAnisetteService",
	                                                          "syncAnisetteWithSIMData:completion:",
	                                                          (IMP)our_native_sync);
	if (original_native_sync != NULL) {
		say("[AKNativeAnisetteService syncAnisetteWithSIMData:completion:] replaced (resync via our provider)");
	}
	original_srp_resync = (void (*)(id, SEL, id, id, id))swizzle("AKSRPService",
	                                                            "_resyncAnisetteWithServerResponse:context:completion:",
	                                                            (IMP)our_srp_resync_diag);
	if (original_srp_resync != NULL) {
		say("[AKSRPService _resyncAnisetteWithServerResponse:context:completion:] replaced (diagnostic)");
	}
	if (swizzle("AKAnisetteProvisioningController", "anisetteDataWithCompletion:",
	           (IMP)our_anisette_data_async) != NULL) {
		say("[AKAnisetteProvisioningController anisetteDataWithCompletion:] replaced");
	}
	if (swizzle("AKAnisetteProvisioningController", "anisetteDataWithError:",
	           (IMP)our_anisette_data_sync) != NULL) {
		say("[AKAnisetteProvisioningController anisetteDataWithError:] replaced");
	}
	if (swizzle("AKAnisetteProvisioningController", "anisetteDataForURLRequest:completion:",
	           (IMP)our_anisette_url_async) != NULL) {
		say("[AKAnisetteProvisioningController anisetteDataForURLRequest:completion:] replaced");
	}
	if (swizzle("AKAnisetteProvisioningController", "anisetteDataForURLRequest:error:",
	           (IMP)our_anisette_url_sync) != NULL) {
		say("[AKAnisetteProvisioningController anisetteDataForURLRequest:error:] replaced");
	}
	if (swizzle("NSMutableURLRequest", "ams_addAnisetteHeadersForAccount:type:bag:",
	           (IMP)our_ams_add_anisette) != NULL) {
		say("[NSMutableURLRequest ams_addAnisetteHeadersForAccount:type:bag:] replaced");
	}
	/* The sign-in path: NSMutableURLRequest (AuthKit) adders and the raw setter, aligned to the
	 * provisioning identity on gsa.apple.com/gsas.apple.com/idmsa.apple.com only. */
	original_set_value =
	    (void (*)(id, SEL, id, id))swizzle("NSMutableURLRequest", "setValue:forHTTPHeaderField:", (IMP)our_set_value);
	if (original_set_value != NULL) {
		say("[NSMutableURLRequest setValue:forHTTPHeaderField:] replaced (sign-in identity alignment)");
	}
	original_set_all_headers =
	    (void (*)(id, SEL, id))swizzle("NSMutableURLRequest", "setAllHTTPHeaderFields:", (IMP)our_set_all_headers);
	if (original_set_all_headers != NULL) {
		say("[NSMutableURLRequest setAllHTTPHeaderFields:] replaced (sign-in identity alignment)");
	}
	original_set_http_body =
	    (void (*)(id, SEL, id))swizzle("NSMutableURLRequest", "setHTTPBody:", (IMP)our_set_http_body);
	if (original_set_http_body != NULL) {
		say("[NSMutableURLRequest setHTTPBody:] replaced (postdata ptkn check-in)");
	}
	original_aias_request =
	    (id (*)(id, SEL, id, id, id, id, id, id, id, id))swizzle("AIASSession",
	        "requestWithURL:data:clientInfo:proxiedClientInfo:companionClientInfo:appleITeamId:appleIClientId:additionalHeaders:",
	        (IMP)our_aias_request);
	if (original_aias_request != NULL) {
		say("[AIASSession requestWithURL:data:clientInfo:...] replaced (GSA SRP identity alignment)");
	}
	original_aias_did_receive_response = (void (*)(id, SEL, id, id, id, id))swizzle(
	    "AIASSession", "URLSession:dataTask:didReceiveResponse:completionHandler:", (IMP)our_aias_did_receive_response);
	original_aias_did_receive_data = (void (*)(id, SEL, id, id, id))swizzle(
	    "AIASSession", "URLSession:dataTask:didReceiveData:", (IMP)our_aias_did_receive_data);
	original_aias_did_complete = (void (*)(id, SEL, id, id, id))swizzle(
	    "AIASSession", "URLSession:task:didCompleteWithError:", (IMP)our_aias_did_complete);
	if (original_aias_did_complete != NULL) {
		say("[AIASSession URLSession:task:didCompleteWithError:] replaced (SRP response diagnostics)");
	}
	original_data_task_wrapped = (id (*)(id, SEL, id, id))swizzle(
	    "NSURLSession", "dataTaskWithRequest:completionHandler:", (IMP)our_data_task_wrapped);
	if (original_data_task_wrapped != NULL) {
		say("[NSURLSession dataTaskWithRequest:completionHandler:] replaced (auth response capture)");
	}
	original_upload_task_wrapped = (id (*)(id, SEL, id, id, id))swizzle(
	    "NSURLSession", "uploadTaskWithRequest:fromData:completionHandler:", (IMP)our_upload_task_wrapped);
	if (original_upload_task_wrapped != NULL) {
		say("[NSURLSession uploadTaskWithRequest:fromData:completionHandler:] replaced (auth response capture)");
	}
	original_data_task_plain = (id (*)(id, SEL, id))swizzle("NSURLSession", "dataTaskWithRequest:",
	                                                        (IMP)our_data_task_plain);
	if (original_data_task_plain != NULL) {
		say("[NSURLSession dataTaskWithRequest:] replaced (auth request capture)");
	}
	original_task_resume = (void (*)(id, SEL))swizzle("NSURLSessionTask", "resume", (IMP)our_task_resume);
	if (original_task_resume != NULL) {
		say("[NSURLSessionTask resume] replaced (auth task resume log)");
	}
	original_task_cancel = (void (*)(id, SEL))swizzle("NSURLSessionTask", "cancel", (IMP)our_task_cancel);
	if (original_task_cancel != NULL) {
		say("[NSURLSessionTask cancel] replaced (auth task cancel log)");
	}
#define HAKIOS_INSTALL_ADDER(name)                                                         \
	original_##name = (void (*)(id, SEL))swizzle("NSMutableURLRequest", #name, (IMP)our_##name); \
	if (original_##name != NULL) {                                                     \
		say("[NSMutableURLRequest " #name "] replaced (sign-in identity alignment)"); \
	}
	HAKIOS_INSTALL_ADDER(ak_addAnisetteHeaders)
	HAKIOS_INSTALL_ADDER(ak_addAttestationDataHeaders)
	HAKIOS_INSTALL_ADDER(ak_addClientInfoHeader)
	HAKIOS_INSTALL_ADDER(ak_addDeviceUDIDHeader)
	HAKIOS_INSTALL_ADDER(ak_addProvisioningUDIDHeader)
	HAKIOS_INSTALL_ADDER(ak_addDeviceSerialNumberHeader)
	HAKIOS_INSTALL_ADDER(ak_addLocalUserUUIDHashHeader)
#undef HAKIOS_INSTALL_ADDER
}
