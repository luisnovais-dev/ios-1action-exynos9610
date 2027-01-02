// native-provision-probe.mm (fairplay-111): completes the Store provisioning action
// (SM/SP) returned by POST auth.itunes.apple.com/auth/v1/native, exactly as
// ipatool's ProvisionStoreAnisette does but with this fork's apple-auth ADI.
//
//   challenge (x-apple-amd-data, base64) + guid (12 hex) from argv
//     mode split (fairplay-130): 'begin' builds the session, persists it (0600) and prints
//     CLIENTDATA=/KBSYNC= without any network; 'finish' loads it, posts via the CALLER's
//     session only if invoked that way by the probe -- the helper itself still only does
//     crypto: begin/finish are split so the probe can run the finish POST on ITS continuous
//     opener (same jar/session as the native attempts) instead of a fresh ephemeral session.
//     -> ProvisioningSession(challenge, HardwareId(guid), now, ProfileKind::store)
//     -> request() = CPIM (base64) -> {clientData, kbsync} -> POST otp/1.5/finish
//     -> settingInfo/transportKey -> finish() -> Profile
//     -> prints AMD=<otp_header> / AMD_M=<machine_id_header> to stdout.
//
// fairplay-113: GSA_PROBE_NATIVE_STATE_DIR, when set, persists the provisioned
// profile as <dir>/<guid>/adi.pb (plus hw.bin). SP is a 347-byte SPIM and starts a
// new provisioning; a later SM (32 bytes, not a SPIM) reuses the persisted profile
// and simply emits fresh headers from it, instead of crashing in begin().
//
// Run by core/tools/gsa-srp-probe.py (GSA_PROBE_NATIVE_PROVISION_HELPER) after a
// signed native attempt returns x-apple-amd-action SM|SP; the probe then retries
// the native POST with the fresh X-Apple-AMD/-AMD-M pair. No account, no credential
// is handled here -- the challenge is a public provisioning nonce for the guid.
// Credit: flow follows majd/ipatool internal/storeauth (MIT); ADI math is the
// vendored apple-auth (MIT). No Apple asset is embedded or committed.
#import <Foundation/Foundation.h>
#include "apple_auth/core.hpp"
#include "apple_auth/store_core.hpp"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <optional>
#include <sstream>
#include <iostream>
#include <vector>
#include <exception>

static NSData *post_plist_data(NSString *url, NSData *body, NSDictionary *headers, long *statusOut)
{
	NSURLSessionConfiguration *cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
	cfg.connectionProxyDictionary = @{};
	cfg.timeoutIntervalForRequest = 20;
	cfg.timeoutIntervalForResource = 30;
	NSURLSession *session = [NSURLSession sessionWithConfiguration:cfg];
	NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:url]];
	request.HTTPMethod = @"POST";
	for (NSString *name in headers) [request setValue:headers[name] forHTTPHeaderField:name];
	request.HTTPBody = body;
	__block NSData *responseBody = nil;
	__block long status = 0;
	__block NSError *transportError = nil;
	dispatch_semaphore_t done = dispatch_semaphore_create(0);
	[[session dataTaskWithRequest:request completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
		responseBody = data;
		transportError = error;
		if ([response isKindOfClass:[NSHTTPURLResponse class]]) status = ((NSHTTPURLResponse *)response).statusCode;
		dispatch_semaphore_signal(done);
	}] resume];
	if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 35 * NSEC_PER_SEC)) != 0) {
		*statusOut = -1;
		return nil;
	}
	if (transportError != nil) {
		fprintf(stderr, "native-provision-probe: transport: %s\n", transportError.localizedDescription.UTF8String);
		*statusOut = -1;
		return nil;
	}
	*statusOut = status;
	return responseBody;
}

static bool write_all(NSString *path, const void *data, size_t size)
{
	return [[NSFileManager defaultManager] createFileAtPath:path contents:[NSData dataWithBytes:data length:size] attributes:nil];
}

static bool read_all(NSString *path, std::vector<std::uint8_t> *out)
{
	NSData *data = [NSData dataWithContentsOfFile:path];
	if (data == nil) return false;
	out->assign((const std::uint8_t *)data.bytes, (const std::uint8_t *)data.bytes + data.length);
	return true;
}

static NSDictionary *parse_plist(NSData *data)
{
	if (data == nil || data.length == 0) return nil;
	id parsed = [NSPropertyListSerialization propertyListWithData:data options:NSPropertyListImmutable format:nil error:nil];
	return [parsed isKindOfClass:[NSDictionary class]] ? parsed : nil;
}

static NSData *binary_field(NSDictionary *dict, NSString *key)
{
	id value = dict[key];
	if ([value isKindOfClass:[NSData class]]) return value;
	if ([value isKindOfClass:[NSString class]])
		return [[NSData alloc] initWithBase64EncodedString:value options:NSDataBase64DecodingIgnoreUnknownCharacters];
	return nil;
}

static int run(int argc, char **argv)
{
	@autoreleasepool {
		if (argc < 3) {
			fprintf(stderr, "usage: native-provision-probe <guid12hex> <challenge-b64> [finishURL]\n");
			return 2;
		}
		/* fairplay-130: split modes. argv[1] may be 'begin'/'finish' as a MODE PREFIX only when
		 * argv[2] is the guid -- detected by argv[1] equality, so the legacy form (guid first)
		 * is untouched. begin: build session, persist it, print CLIENTDATA=/KBSYNC=. finish:
		 * load session, take settingInfo/transportKey from stdin key=value lines, close+print. */
		NSString *modePrefix = nil;
		int argBase = 0;
		if (argc > 3 && ([@(argv[1]) isEqualToString:@"begin"] || [@(argv[1]) isEqualToString:@"finish"] || [@(argv[1]) isEqualToString:@"finish-external"])) {
			modePrefix = @(argv[1]);
			argBase = 1;
		}
		NSString *guid = @(argv[1 + argBase]);
		NSString *challenge = @(argv[2 + argBase]);
		NSString *finishURL = (argc > 3 + argBase) ? @(argv[3 + argBase]) : @"https://auth.itunes.apple.com/auth/v1/otp/1.5/finish";
		/* fairplay-133 fix: split --finish never uses argv's challenge (it reloads the
		 * persisted session below); gsa-srp-probe.py passes a non-base64 placeholder ("x")
		 * there on purpose. Decoding/validating it unconditionally made every single-session
		 * finish call fail at argument parsing, before ever reaching the finish logic. */
		const bool isFinishMode = modePrefix != nil && ([modePrefix isEqualToString:@"finish"] || [modePrefix isEqualToString:@"finish-external"]);
		NSData *spim = (isFinishMode || [challenge isEqualToString:@"headers-only"]) ? nil
		                 : [[NSData alloc] initWithBase64EncodedString:challenge options:NSDataBase64DecodingIgnoreUnknownCharacters];
		if (!isFinishMode && ![challenge isEqualToString:@"headers-only"] && (spim == nil || spim.length == 0)) {
			fprintf(stderr, "native-provision-probe: bad challenge base64\n");
			return 2;
		}
		if ([guid length] != 12) {
			fprintf(stderr, "native-provision-probe: guid must be 12 hex characters\n");
			return 2;
		}
		/* fairplay-134 cell B: finish-external <guid> <spim-b64-file> <body160-b64-file>
		 * Reads SETTINGINFO=/TRANSPORTKEY= (b64) from stdin, builds Profile via
		 * Profile::from_external_start, persists adi.pb under the state dir if set,
		 * prints AMD=/AMD_M=. No network. The body file is the decrypted start body. */
		if (modePrefix != nil && [modePrefix isEqualToString:@"finish-external"]) {
			if (argc < 4 + argBase) { fprintf(stderr, "native-provision-probe: finish-external needs <guid> <spim-file> <body-file>\n"); return 2; }
			NSString *spimFile = @(argv[2 + argBase]);
			NSString *bodyFile = @(argv[3 + argBase]);
			NSString *spimTxt = [NSString stringWithContentsOfFile:spimFile encoding:NSUTF8StringEncoding error:nil];
			NSString *bodyTxt = [NSString stringWithContentsOfFile:bodyFile encoding:NSUTF8StringEncoding error:nil];
			if (spimTxt == nil || bodyTxt == nil) { fprintf(stderr, "native-provision-probe: finish-external cannot read spim/body files\n"); return 2; }
			NSData *spimD = [[NSData alloc] initWithBase64EncodedString:[spimTxt stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]] options:NSDataBase64DecodingIgnoreUnknownCharacters];
			NSData *bodyD = [[NSData alloc] initWithBase64EncodedString:[bodyTxt stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]] options:NSDataBase64DecodingIgnoreUnknownCharacters];
			if (spimD.length != 347 || bodyD.length != 160) { fprintf(stderr, "native-provision-probe: finish-external needs SPIM 347B and body 160B (got %lu/%lu)\n", (unsigned long)spimD.length, (unsigned long)bodyD.length); return 2; }
			std::string settingB64, transportB64;
			{ std::string ln; while (std::getline(std::cin, ln)) { if (ln.rfind("SETTINGINFO=",0)==0) settingB64=ln.substr(12); if (ln.rfind("TRANSPORTKEY=",0)==0) transportB64=ln.substr(13); } }
			if (settingB64.empty() || transportB64.empty()) { fprintf(stderr, "native-provision-probe: finish-external stdin missing SETTINGINFO/TRANSPORTKEY\n"); return 5; }
			NSData *settingD = [[NSData alloc] initWithBase64EncodedString:@(settingB64.c_str()) options:NSDataBase64DecodingIgnoreUnknownCharacters];
			NSData *trustD = [[NSData alloc] initWithBase64EncodedString:@(transportB64.c_str()) options:NSDataBase64DecodingIgnoreUnknownCharacters];
			if (settingD == nil || trustD.length != 16) { fprintf(stderr, "native-provision-probe: finish-external bad setting/trust sizes\n"); return 5; }
			apple_auth::HardwareId hwX{};
			for (size_t i = 0; i < 6; ++i) { unsigned int byte = 0; if (sscanf(argv[1 + argBase] + i * 2, "%2x", &byte) != 1) return 2; hwX[i] = (std::uint8_t)byte; }
			std::vector<std::uint8_t> spB((const std::uint8_t *)spimD.bytes, (const std::uint8_t *)spimD.bytes + spimD.length);
			std::vector<std::uint8_t> bdB((const std::uint8_t *)bodyD.bytes, (const std::uint8_t *)bodyD.bytes + bodyD.length);
			std::vector<std::uint8_t> stB((const std::uint8_t *)settingD.bytes, (const std::uint8_t *)settingD.bytes + settingD.length);
			std::vector<std::uint8_t> tkB((const std::uint8_t *)trustD.bytes, (const std::uint8_t *)trustD.bytes + trustD.length);
			apple_auth::Profile prof = apple_auth::Profile::from_external_start(apple_auth::ByteView(spB), apple_auth::ByteView(bdB), apple_auth::ByteView(stB), apple_auth::ByteView(tkB));
			NSString *rootX = @((getenv("GSA_PROBE_NATIVE_STATE_DIR") ?: ""));
			if (rootX.length) {
				NSString *dirX = [rootX stringByAppendingPathComponent:[guid uppercaseString]];
				NSError *de = nil;
				if (![[NSFileManager defaultManager] createDirectoryAtPath:dirX withIntermediateDirectories:YES attributes:nil error:&de]) return 7;
				if (!write_all([dirX stringByAppendingPathComponent:@"hw.bin"], hwX.data(), hwX.size())) return 7;
				const auto encX = prof.export_file(hwX, "adi.pb");
				if (!write_all([dirX stringByAppendingPathComponent:@"adi.pb"], encX.data(), encX.size())) return 7;
				[[NSFileManager defaultManager] setAttributes:@{NSFilePosixPermissions : @0600} ofItemAtPath:[dirX stringByAppendingPathComponent:@"hw.bin"] error:nil];
				[[NSFileManager defaultManager] setAttributes:@{NSFilePosixPermissions : @0600} ofItemAtPath:[dirX stringByAppendingPathComponent:@"adi.pb"] error:nil];
			}
			std::uint32_t counterX = apple_auth::time_counter((std::int64_t)time(nullptr));
			printf("AMD=%s\nAMD_M=%s\n", prof.otp_header(counterX).c_str(), prof.machine_id_header().c_str());
			fprintf(stderr, "native-provision-probe: finish-external ok (setting %lu bytes)\n", (unsigned long)settingD.length);
			return 0;
		}
		apple_auth::HardwareId hw{};
		for (size_t i = 0; i < 6; ++i) {
			unsigned int byte = 0;
			if (sscanf(argv[1 + argBase] + i * 2, "%2x", &byte) != 1) {
				fprintf(stderr, "native-provision-probe: guid is not hex\n");
				return 2;
			}
			hw[i] = (std::uint8_t)byte;
		}
		/* fairplay-131 test: GSA_PROBE_HW20=1 derives the session hardware from a PERSISTED
		 * random 20-byte HardwareId (the iauth shape: hw_ random once, saved as hardware_hex)
		 * instead of GUID6+zeros. kbsync stays bound to the 6-byte GUID (validated): keep an
		 * explicit guidHw copy BEFORE overwriting hw with the 20-byte value, and generate the
		 * kbsync from guidHw only (re-review MÉDIA). State dir is REQUIRED in this mode so the
		 * identity can never degrade to ephemeral-per-invocation. Never logged. Default off. */
		const apple_auth::HardwareId guidHw = hw;
		const bool hw20_mode = getenv("GSA_PROBE_HW20") != NULL && std::string(getenv("GSA_PROBE_HW20")) == "1";
		if (hw20_mode) {
			NSString *root20 = @((getenv("GSA_PROBE_NATIVE_STATE_DIR") ?: ""));
			if (!root20.length) {
				fprintf(stderr, "native-provision-probe: HW20 needs GSA_PROBE_NATIVE_STATE_DIR\n");
				return 6;
			}
			NSString *dir20 = [root20 stringByAppendingPathComponent:[guid uppercaseString]];
			NSString *hwPath = [dir20 stringByAppendingPathComponent:@"hw20.bin"];
			std::vector<std::uint8_t> hw20;
			bool loaded20 = read_all(hwPath, &hw20) && hw20.size() == 20;
			if (!loaded20) {
				hw20.assign(20, 0);
				arc4random_buf(hw20.data(), hw20.size());
			}
			for (size_t i = 0; i < hw.size() && i < hw20.size(); ++i) hw[i] = hw20[i];
			if (!loaded20) {
				NSError *de20 = nil;
				if (![[NSFileManager defaultManager] createDirectoryAtPath:dir20 withIntermediateDirectories:YES attributes:nil error:&de20] ||
				    !write_all(hwPath, hw20.data(), hw20.size())) {
					fprintf(stderr, "native-provision-probe: HW20 cannot persist hw20.bin\n");
					return 7;
				}
				[[NSFileManager defaultManager] setAttributes:@{NSFilePosixPermissions : @0600} ofItemAtPath:hwPath error:nil];
			}
			fprintf(stderr, "native-provision-probe: HW20 mode (%s)\n", loaded20 ? "loaded" : "generated");
		}
		NSString *stateRoot = @((getenv("GSA_PROBE_NATIVE_STATE_DIR") ?: ""));
		NSString *stateDir = stateRoot.length ? [stateRoot stringByAppendingPathComponent:[guid uppercaseString]] : nil;
		NSString *profilePath = stateDir ? [stateDir stringByAppendingPathComponent:@"adi.pb"] : nil;
		std::optional<apple_auth::Profile> persisted;
		if (profilePath != nil) {
			std::vector<std::uint8_t> encoded;
			if (read_all(profilePath, &encoded)) {
				try {
					persisted = apple_auth::Profile::import_file(encoded, hw, "adi.pb");
				} catch (const std::exception &ex) {
					fprintf(stderr, "native-provision-probe: persisted profile ignored: %s\n", ex.what());
				}
			}
		}
		/* fairplay-127: headers-only mode (challenge arg "headers-only"): emit a FRESH AMD pair from
		 * the persisted profile at this instant, no network -- the vphone/live-from-phone pattern:
		 * the pair must be minted at send time, not reused from provision time. */
		if ([challenge isEqualToString:@"headers-only"]) {
			if (!persisted.has_value()) {
				fprintf(stderr, "native-provision-probe: headers-only but no persisted profile\n");
				return 6;
			}
			std::uint32_t counter = apple_auth::time_counter((std::int64_t)time(nullptr));
			printf("AMD=%s\nAMD_M=%s\n", persisted->otp_header(counter).c_str(), persisted->machine_id_header().c_str());
			fprintf(stderr, "native-provision-probe: headers-only fresh pair\n");
			return 0;
		}
		/* fairplay-133 fix (continued): this whole block assumes argv's challenge is meaningful
		 * (either a real SPIM or "headers-only"); split --finish has neither, so it must skip
		 * straight to the finish-specific block below, which never looks at `spim`. */
		if (!isFinishMode) {
			const bool is_spim = spim.length == 347;
			if (!is_spim && persisted.has_value()) {
				std::uint32_t counter = apple_auth::time_counter((std::int64_t)time(nullptr));
				printf("AMD=%s\nAMD_M=%s\n", persisted->otp_header(counter).c_str(), persisted->machine_id_header().c_str());
				fprintf(stderr, "native-provision-probe: reused persisted profile for %lu-byte challenge\n", (unsigned long)spim.length);
				return 0;
			}
			if (!is_spim) {
				fprintf(stderr, "native-provision-probe: %lu-byte challenge is not a 347-byte SPIM and no persisted profile exists; provision SP first\n", (unsigned long)spim.length);
				return 6;
			}
		}
		/* fairplay-130 split --finish: never build a fresh session here; the persisted session
		 * (challenge+entropy+seconds) is reloaded below and closed with stdin settingInfo/transportKey. */
		if (modePrefix != nil && [modePrefix isEqualToString:@"finish"]) {
			NSString *sessPath = stateDir != nil ? [stateDir stringByAppendingPathComponent:@"adi-session.bin"] : nil;
			std::vector<std::uint8_t> sess;
			/* fairplay-133 fix: the layout below reads fixed offsets up to
			 * 347+32+84+16+4 = 483 bytes (begin() writes ProvisioningEntropy::random(),
			 * whose selector is exactly 32 bytes -- core.cpp:359 -- not 48; an earlier
			 * version of this fix and the offsets below both wrongly assumed 48, which
			 * misaligned body/nonce/seconds and made every single-session finish fail
			 * with rc=6). A guard of only ">= 347" let a truncated/corrupt file read past
			 * the vector's end (undefined behavior); require the exact size instead. */
			if (sessPath == nil || !read_all(sessPath, &sess) || sess.size() != 483) {
				fprintf(stderr, "native-provision-probe: finish without persisted session\n");
				return 6;
			}
			std::string inAll((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
			std::string settingB64, transportB64;
			{
				std::istringstream iss(inAll); std::string ln;
				while (std::getline(iss, ln)) {
					if (ln.rfind("SETTINGINFO=", 0) == 0) settingB64 = ln.substr(12);
					if (ln.rfind("TRANSPORTKEY=", 0) == 0) transportB64 = ln.substr(13);
				}
			}
			if (settingB64.empty() || transportB64.empty()) { fprintf(stderr, "native-provision-probe: finish stdin missing SETTINGINFO/TRANSPORTKEY\n"); return 5; }
			/* rebuild the identical session from persisted bytes: layout = spim(347) || entropy.selector(32) || entropy.body(84) || entropy.nonce(16) || seconds(4BE) */
			std::vector<std::uint8_t> sp2(sess.begin(), sess.begin() + 347);
			apple_auth::ProvisioningEntropy ent2;
			ent2.selector.assign(sess.begin() + 347, sess.begin() + 347 + 32);
			std::copy_n(sess.begin() + 347 + 32, 84, ent2.body.begin());
			std::copy_n(sess.begin() + 347 + 32 + 84, 16, ent2.nonce.begin());
			uint32_t secs2 = ((uint32_t)sess[sess.size()-4] << 24) | ((uint32_t)sess[sess.size()-3] << 16) | ((uint32_t)sess[sess.size()-2] << 8) | (uint32_t)sess[sess.size()-1];
			apple_auth::ProvisioningSession session2(sp2, hw, secs2, apple_auth::ProfileKind::store, ent2);
			NSData *ptm2 = [[NSData alloc] initWithBase64EncodedString:@(settingB64.c_str()) options:NSDataBase64DecodingIgnoreUnknownCharacters];
			NSData *trust2 = [[NSData alloc] initWithBase64EncodedString:@(transportB64.c_str()) options:NSDataBase64DecodingIgnoreUnknownCharacters];
			if (ptm2 == nil || trust2.length != 16) { fprintf(stderr, "native-provision-probe: finish bad ptm/trust sizes\n"); return 5; }
			apple_auth::Block tk2{}; [trust2 getBytes:tk2.data() length:16];
			std::vector<std::uint8_t> ptmB((const std::uint8_t *)ptm2.bytes, (const std::uint8_t *)ptm2.bytes + ptm2.length);
			apple_auth::Profile profile2 = session2.finish(ptmB, tk2);
			if (stateDir != nil) {
				NSError *de = nil;
				if (![[NSFileManager defaultManager] createDirectoryAtPath:stateDir withIntermediateDirectories:YES attributes:nil error:&de]) return 7;
				if (!write_all([stateDir stringByAppendingPathComponent:@"hw.bin"], hw.data(), hw.size())) return 7;
				const auto enc2 = profile2.export_file(hw, "adi.pb");
				if (!write_all(profilePath, enc2.data(), enc2.size())) return 7;
			}
			std::uint32_t counter2 = apple_auth::time_counter((std::int64_t)time(nullptr));
			printf("AMD=%s\nAMD_M=%s\n", profile2.otp_header(counter2).c_str(), profile2.machine_id_header().c_str());
			fprintf(stderr, "native-provision-probe: split finish ok (ptm %lu bytes)\n", (unsigned long)ptm2.length);
			return 0;
		}
		std::vector<std::uint8_t> spimBytes((const std::uint8_t *)spim.bytes, (const std::uint8_t *)spim.bytes + spim.length);
		/* fairplay-130: build with explicit entropy so 'begin' can persist/reload the identical
		 * session; legacy mode passes ProvisioningEntropy::random() exactly as before. */
		const uint32_t sessSeconds = static_cast<uint32_t>(time(nullptr));
		apple_auth::ProvisioningEntropy sessEntropy = apple_auth::ProvisioningEntropy::random();
		apple_auth::ProvisioningSession session(spimBytes, hw, sessSeconds,
		                                        apple_auth::ProfileKind::store, sessEntropy);
		/* fairplay-130 begin: persist session bytes (spim||selector||body||nonce||secondsBE, 0600
		 * via write_all+chmod by createFile defaults umask) and emit only CLIENTDATA=/KBSYNC= below.
		 * No network happens in begin mode. */
		const bool split_begin = modePrefix != nil && [modePrefix isEqualToString:@"begin"];
		if (split_begin) {
			if (stateDir == nil) { fprintf(stderr, "native-provision-probe: begin needs GSA_PROBE_NATIVE_STATE_DIR\n"); return 6; }
			NSError *de = nil;
			if (![[NSFileManager defaultManager] createDirectoryAtPath:stateDir withIntermediateDirectories:YES attributes:nil error:&de]) return 7;
			std::vector<std::uint8_t> sess = spimBytes;
			sess.insert(sess.end(), sessEntropy.selector.begin(), sessEntropy.selector.end());
			sess.insert(sess.end(), sessEntropy.body.begin(), sessEntropy.body.end());
			sess.insert(sess.end(), sessEntropy.nonce.begin(), sessEntropy.nonce.end());
			for (int shift = 24; shift >= 0; shift -= 8) sess.push_back((uint8_t)(sessSeconds >> shift));
			NSString *sessPathBeg = [stateDir stringByAppendingPathComponent:@"adi-session.bin"];
			if (!write_all(sessPathBeg, sess.data(), sess.size())) return 7;
			[[NSFileManager defaultManager] setAttributes:@{NSFilePosixPermissions : @0600} ofItemAtPath:sessPathBeg error:nil];
		}
		NSString *clientData = @(apple_auth::base64(session.request()).c_str());
		// fairplay-116 (host): the validated ipatool chain (fairplay-115) sends
		// {clientData, kbsync} to otp/1.5/finish, with kbsync generated for dsid ^0
		// (storeAnisetteDSID) over the same 6-byte hardware id. Our finish omitted it.
		const auto kbsync = apple_auth::generate_kbsync(~(std::uint64_t)0, apple_auth::ByteView(guidHw.data(), 6));
		NSString *kbsync64 = @(apple_auth::base64(kbsync).c_str());
		NSDictionary *payload = @{@"clientData" : clientData, @"kbsync" : kbsync64};
		if (split_begin) {
			printf("CLIENTDATA=%s\nKBSYNC=%s\n", clientData.UTF8String, kbsync64.UTF8String);
			fprintf(stderr, "native-provision-probe: begin ok (session persisted, no network)\n");
			return 0;
		}
		NSError *serError = nil;
		NSData *body = [NSPropertyListSerialization dataWithPropertyList:payload format:NSPropertyListXMLFormat_v1_0 options:0 error:&serError];
		if (body == nil) {
			fprintf(stderr, "native-provision-probe: serialize: %s\n", serError.localizedDescription.UTF8String);
			return 3;
		}
		/* fairplay-127c (host): carry the caller's identity headers on the finish, exactly as
		 * ipatool's finishStoreProvisioning does (identity minus I-MD/I-MD-M/I-MD-RINFO) plus
		 * Accept star-slash-star and Connection close. Values arrive via GSA_PROBE_NATIVE_FINISH_* env
		 * (set by the probe from its own header set); none are logged here. */
		NSMutableDictionary *finishHeaders = [@{@"User-Agent" : @"Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6",
		                                        @"Content-Type" : @"application/x-apple-plist",
		                                        @"Accept" : @"*/*", @"Connection" : @"close"} mutableCopy];
		for (NSString *name in @[@"X-Apple-I-MD-LU", @"X-Mme-Device-Id", @"X-MMe-Client-Info", @"X-Apple-I-Client-Time", @"X-Apple-I-Srl-No", @"X-Apple-Locale", @"X-Apple-I-TimeZone"]) {
			NSString *envName = [NSString stringWithFormat:@"GSA_PROBE_NATIVE_FINISH_%@", [name uppercaseString]];
			const char *val = getenv(envName.UTF8String);
			if (val != NULL && val[0] != '\0') finishHeaders[name] = @(val);
		}
		long status = 0;
		NSData *replyData = post_plist_data(finishURL, body, finishHeaders, &status);
		NSDictionary *reply = parse_plist(replyData);
		NSDictionary *finish = [reply[@"Response"] isKindOfClass:[NSDictionary class]] ? reply[@"Response"] : reply;
		if (replyData == nil || status != 200 || ![finish isKindOfClass:[NSDictionary class]]) {
			fprintf(stderr, "native-provision-probe: finish HTTP %ld, %lu bytes\n", status, (unsigned long)replyData.length);
			return 4;
		}
		NSData *trust = binary_field(finish, @"transportKey");
		NSData *ptm = binary_field(finish, @"settingInfo");
		if (trust.length != 16 || ptm == nil) {
			fprintf(stderr, "native-provision-probe: finish without transportKey/settingInfo (keys: %s)\n",
			        [[finish allKeys] componentsJoinedByString:@","].UTF8String);
			return 5;
		}
		apple_auth::Block trustKey{};
		[trust getBytes:trustKey.data() length:16];
		std::vector<std::uint8_t> ptmBytes((const std::uint8_t *)ptm.bytes, (const std::uint8_t *)ptm.bytes + ptm.length);
		apple_auth::Profile profile = session.finish(ptmBytes, trustKey);
		if (stateDir != nil) {
			NSError *dirError = nil;
			if (![[NSFileManager defaultManager] createDirectoryAtPath:stateDir withIntermediateDirectories:YES attributes:nil error:&dirError]) {
				fprintf(stderr, "native-provision-probe: cannot create state dir: %s\n", dirError.localizedDescription.UTF8String);
				return 7;
			}
			if (!write_all([stateDir stringByAppendingPathComponent:@"hw.bin"], hw.data(), hw.size())) {
				fprintf(stderr, "native-provision-probe: cannot persist hw.bin\n");
				return 7;
			}
			const auto encoded = profile.export_file(hw, "adi.pb");
			if (!write_all(profilePath, encoded.data(), encoded.size())) {
				fprintf(stderr, "native-provision-probe: cannot persist adi.pb\n");
				return 7;
			}
		}
		std::uint32_t counter = apple_auth::time_counter((std::int64_t)time(nullptr));
		printf("AMD=%s\nAMD_M=%s\n", profile.otp_header(counter).c_str(), profile.machine_id_header().c_str());
		fprintf(stderr, "native-provision-probe: provisioned ok (ptm %lu bytes)\n", (unsigned long)ptm.length);
		return 0;
	}
}

int main(int argc, char **argv)
{
	try {
		return run(argc, argv);
	} catch (const std::exception &ex) {
		fprintf(stderr, "native-provision-probe: ADI rejected the challenge/session: %s\n", ex.what());
		return 8;
	}
}
