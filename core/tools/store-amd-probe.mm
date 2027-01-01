// store-amd-probe.mm (fairplay-93): same online flow as store-amd-host-test.mm (bag ->
// midStartProvisioning -> ProvisioningSession(ProfileKind::store) -> amd-finish-provisioning ->
// finish), but prints the actual otp_header()/machine_id_header() strings to stdout (instead of
// just their lengths), so core/tools/gsa-srp-probe.py can use them as the real X-Apple-AMD /
// X-Apple-AMD-M headers when replaying auth/v1/native. Synthetic Mac identity, no account, no
// credential; guid is the fixed "001122334455" (same shape as identity.json's store_guid) unless
// overridden by argv[1], so the probe can keep it consistent with other headers it sends.
#import <Foundation/Foundation.h>
#include "apple_auth/core.hpp"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

static NSData *http(NSString *url, NSString *method, NSDictionary *headers, NSData *body, long *statusOut, NSString **errorOut)
{
	NSURLSessionConfiguration *cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
	cfg.connectionProxyDictionary = @{};
	cfg.timeoutIntervalForRequest = 20;
	cfg.timeoutIntervalForResource = 30;
	NSURLSession *session = [NSURLSession sessionWithConfiguration:cfg];
	NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:url]];
	request.HTTPMethod = method;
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
		*errorOut = @"timed out";
		return nil;
	}
	if (transportError != nil) {
		*errorOut = transportError.localizedDescription;
		return nil;
	}
	*statusOut = status;
	return responseBody;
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

static NSDictionary *send_plist(NSString *url, NSDictionary *body, NSDictionary *headers, long *statusOut, NSString **errorOut)
{
	NSData *encoded = [NSPropertyListSerialization dataWithPropertyList:body format:NSPropertyListXMLFormat_v1_0 options:0 error:nil];
	NSData *reply = http(url, @"POST", headers, encoded, statusOut, errorOut);
	if (reply == nil) return nil;
	return parse_plist(reply);
}

int main(int argc, char **argv)
{
	@autoreleasepool {
		NSString *storeAgent = @"MacAppStore/3.0 TestFlight/4.4.0 (Macintosh; OS X 13.1; 22C65) AppleWebKit/8614.3.7.1.5 AMS/1 (dt:1)";
		NSString *guid = (argc > 1 && strlen(argv[1]) == 12) ? @(argv[1]) : @"001122334455";
		NSString *deviceId = [[NSUUID UUID] UUIDString];
		NSString *localUser = [[deviceId dataUsingEncoding:NSUTF8StringEncoding] base64EncodedStringWithOptions:0];
		NSDateFormatter *formatter = [NSDateFormatter new];
		formatter.dateFormat = @"yyyy-MM-dd'T'HH:mm:ss'Z'";
		formatter.timeZone = [NSTimeZone timeZoneWithAbbreviation:@"UTC"];
		NSDictionary *control = @{
			@"User-Agent" : @"akd/1.0",
			@"Content-Type" : @"application/x-www-form-urlencoded",
			@"X-Mme-Device-Id" : deviceId,
			@"X-Apple-I-MD-LU" : localUser,
			@"X-Apple-Client-App-Name" : @"akd",
			@"X-Apple-I-Client-Time" : [formatter stringFromDate:[NSDate date]],
			@"X-Apple-I-TimeZone" : @"UTC",
			@"X-Apple-Locale" : @"en_US",
			@"X-MMe-Client-Info" : @"<Mac14,2> <macOS;14.6;23G80> <com.apple.AuthKit/1 (com.apple.akd/1.0)>",
			@"X-Apple-I-SRL-NO" : @"REDWOOD-SYNTHETIC-0001",
		};
		long status = 0;
		NSString *error = nil;
		NSData *bagData = http(@"https://init.itunes.apple.com/bag.xml?ix=6", @"GET",
		                       @{@"User-Agent" : storeAgent, @"Accept-Language" : @"en-US"}, nil, &status, &error);
		if (bagData == nil || status != 200) {
			fprintf(stderr, "store-amd-probe: bag HTTP %ld %s\n", status, error ? error.UTF8String : "");
			return 1;
		}
		NSDictionary *bag = parse_plist(bagData);
		if ([bag[@"urlBag"] isKindOfClass:[NSDictionary class]]) bag = bag[@"urlBag"];
		NSString *amdFinish = bag[@"amd-finish-provisioning"];
		if (![amdFinish isKindOfClass:[NSString class]]) {
			fprintf(stderr, "store-amd-probe: bag has no amd-finish-provisioning\n");
			return 1;
		}
		NSDictionary *lookup = nil;
		{
			NSData *data = http(@"https://gsa.apple.com/grandslam/GsService2/lookup", @"GET", control, nil, &status, &error);
			if (data == nil || status != 200) {
				fprintf(stderr, "store-amd-probe: lookup HTTP %ld %s\n", status, error ? error.UTF8String : "");
				return 1;
			}
			lookup = parse_plist(data);
		}
		NSString *start = lookup[@"urls"][@"midStartProvisioning"];
		NSDictionary *startReply = send_plist(start, @{@"Header" : @{}, @"Request" : @{}}, control, &status, &error);
		NSDictionary *started = startReply[@"Response"];
		NSData *spim = [started isKindOfClass:[NSDictionary class]] ? binary_field(started, @"spim") : nil;
		if (spim == nil) {
			fprintf(stderr, "store-amd-probe: midStartProvisioning had no spim (HTTP %ld %s)\n", status,
			        error ? error.UTF8String : "");
			return 1;
		}
		apple_auth::HardwareId hardware{};
		hardware.fill(0x52);
		try {
			apple_auth::ProvisioningSession session(
			    apple_auth::ByteView(static_cast<const std::uint8_t *>(spim.bytes), spim.length), hardware,
			    static_cast<std::uint32_t>(std::time(nullptr)), apple_auth::ProfileKind::store);
			const auto request = session.request();
			const std::string request64 = apple_auth::base64(apple_auth::ByteView(request));
			NSString *clientData = [[NSString alloc] initWithBytes:request64.data() length:request64.size() encoding:NSUTF8StringEncoding];
			NSDictionary *finishReply = send_plist(
			    amdFinish, @{@"clientData" : clientData, @"guid" : guid},
			    @{@"User-Agent" : storeAgent, @"Content-Type" : @"application/x-apple-plist", @"Accept-Language" : @"en-US"},
			    &status, &error);
			if (finishReply == nil) {
				fprintf(stderr, "store-amd-probe: amd-finish HTTP %ld %s\n", status, error ? error.UTF8String : "");
				return 1;
			}
			NSDictionary *finished = [finishReply[@"Response"] isKindOfClass:[NSDictionary class]] ? finishReply[@"Response"] : finishReply;
			NSData *trust = binary_field(finished, @"transportKey");
			NSData *ptm = binary_field(finished, @"settingInfo");
			if (trust.length != 16 || ptm == nil) {
				fprintf(stderr, "store-amd-probe: amd-finish-provisioning answered without transportKey/settingInfo "
				        "(keys=%s)\n", [[[finished allKeys] description] UTF8String]);
				return 1;
			}
			apple_auth::Block trustKey{};
			[trust getBytes:trustKey.data() length:16];
			const auto profile = session.finish(
			    apple_auth::ByteView(static_cast<const std::uint8_t *>(ptm.bytes), ptm.length), trustKey);
			const auto seconds = static_cast<std::int64_t>(std::time(nullptr));
			const auto counter = apple_auth::time_counter(seconds);
			const std::string otp = profile.otp_header(counter);
			const std::string machine = profile.machine_id_header();
			printf("AMD=%s\nAMD_M=%s\nGUID=%s\n", otp.c_str(), machine.c_str(), guid.UTF8String);
			return 0;
		} catch (const std::exception &exception) {
			fprintf(stderr, "store-amd-probe: engine error: %s\n", exception.what());
			return 1;
		}
	}
}
