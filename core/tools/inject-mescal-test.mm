// Host test for core/userland/src/inject_mescal.mm: fake AppleMediaServices/StoreServices classes
// with the iOS 16.5 (20F66) selectors and encodings, a loopback fake sapd (the shell script's
// Python server answering SIG:<body>), then every hooked method must return that signature and,
// with the fake sapd gone, fail closed (nil + NSError). The binary is named appstored so the hook's
// getprogname() gate passes. Not a phone test: see docs/troika/FAIRPLAY-APPSTORE.md for the device run.
#import <Foundation/Foundation.h>
#include <cstdio>
#include <cstring>

extern void hakios_mescal_install(void);

@interface AMSMescal : NSObject
@end
@implementation AMSMescal
+ (id)signatureFromData:(id)d type:(long)t bag:(id)b error:(id *)e { (void)d; (void)t; (void)b; (void)e; return @"original"; }
+ (id)signatureFromData:(id)d type:(long)t bagContract:(id)b error:(id *)e { (void)d; (void)t; (void)b; (void)e; return @"original"; }
+ (id)signatureFromData:(id)d type:(long)t bagContract:(id)b logKey:(id)l error:(id *)e { (void)d; (void)t; (void)b; (void)l; (void)e; return @"original"; }
/* bag: the original fails, so the hook must fall back to the request body. */
+ (id)signatureUsingRequest:(id)r type:(long)t bag:(id)b error:(id *)e { (void)r; (void)t; (void)b; (void)e; return nil; }
/* contract: the original computes data itself and calls signatureFromData: (hooked -> fake sapd). */
+ (id)signatureUsingRequest:(id)r type:(long)t bagContract:(id)b error:(id *)e {
	NSURLRequest *req = r;
	return [AMSMescal signatureFromData:req.HTTPBody type:t bag:b error:e];
}
+ (id)signatureUsingRequest:(id)r type:(long)t bagContract:(id)b logKey:(id)l error:(id *)e { (void)r; (void)t; (void)b; (void)l; (void)e; return nil; }
@end
@interface AMSMescalSession : NSObject
@end
@implementation AMSMescalSession
- (id)signData:(id)d bag:(id)b error:(id *)e { (void)d; (void)b; (void)e; return @"original"; }
@end
@interface AMSMescalFairPlay : NSObject
@end
@implementation AMSMescalFairPlay
- (id)signData:(id)d error:(id *)e { (void)d; (void)e; return @"original"; }
@end
@interface SSVFairPlaySAPSession : NSObject
@end
@implementation SSVFairPlaySAPSession
- (id)signatureWithData:(id)d error:(id *)e { (void)d; (void)e; return @"original"; }
@end
@interface SSVFairPlaySAPContext : NSObject
@end
@implementation SSVFairPlaySAPContext
- (id)signData:(id)d error:(id *)e { (void)d; (void)e; return @"original"; }
@end

static NSData *server_answer(const char *payload)
{
	const char *prefix = "SIG:";
	NSMutableData *out = [NSMutableData dataWithBytes:prefix length:strlen(prefix)];
	[out appendBytes:payload length:strlen(payload)];
	return out;
}

static int failures = 0;
static void check(const char *name, id got, NSData *expected)
{
	if ([got isKindOfClass:[NSData class]] && [got isEqualToData:expected]) {
		std::printf("ok   %s\n", name);
	} else {
		std::printf("FAIL %s: got %s\n", name, [[got description] UTF8String]);
		failures++;
	}
}

int main(int argc, char **argv)
{
	@autoreleasepool {
		if (argc > 1 && std::strcmp(argv[1], "--expect-fail") == 0) {
			NSError *error = nil;
			id got = [AMSMescal signatureFromData:server_answer("hello") type:0 bag:nil error:&error];
			if (got == nil && error != nil) {
				std::printf("ok   fail-closed: nil + NSError (%s)\n", error.localizedDescription.UTF8String);
				return 0;
			}
			std::printf("FAIL fail-closed: got %s error %s\n", [[got description] UTF8String],
			            error ? error.localizedDescription.UTF8String : "(nil)");
			return 1;
		}
		hakios_mescal_install();
		NSData *hello = [@"hello" dataUsingEncoding:NSUTF8StringEncoding];
		NSError *error = nil;
		check("AMSMescal signatureFromData:type:bag:error:", [AMSMescal signatureFromData:hello type:0 bag:nil error:&error], server_answer("hello"));
		check("AMSMescal signatureFromData:type:bagContract:error:", [AMSMescal signatureFromData:hello type:0 bagContract:nil error:&error], server_answer("hello"));
		check("AMSMescal signatureFromData:type:bagContract:logKey:error:", [AMSMescal signatureFromData:hello type:2 bagContract:nil logKey:nil error:&error], server_answer("hello"));
		NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:@"https://example.invalid/buy"]];
		request.HTTPBody = [@"reqbody" dataUsingEncoding:NSUTF8StringEncoding];
		check("AMSMescal signatureUsingRequest:type:bag:error:", [AMSMescal signatureUsingRequest:request type:0 bag:nil error:&error], server_answer("reqbody"));
		check("AMSMescal signatureUsingRequest:type:bagContract:error:", [AMSMescal signatureUsingRequest:request type:0 bagContract:nil error:&error], server_answer("reqbody"));
		check("AMSMescal signatureUsingRequest:type:bagContract:logKey:error:", [AMSMescal signatureUsingRequest:request type:0 bagContract:nil logKey:nil error:&error], server_answer("reqbody"));
		NSMutableURLRequest *empty = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:@"https://example.invalid/get"]];
		check("signatureUsingRequest: without body signs empty data", [AMSMescal signatureUsingRequest:empty type:0 bag:nil error:&error], server_answer(""));
		AMSMescalSession *session = [[AMSMescalSession alloc] init];
		check("AMSMescalSession signData:bag:error:", [session signData:hello bag:nil error:&error], server_answer("hello"));
		AMSMescalFairPlay *fairplay = [[AMSMescalFairPlay alloc] init];
		check("AMSMescalFairPlay signData:error:", [fairplay signData:hello error:&error], server_answer("hello"));
		SSVFairPlaySAPSession *ssv = [[SSVFairPlaySAPSession alloc] init];
		check("SSVFairPlaySAPSession signatureWithData:error:", [ssv signatureWithData:hello error:&error], server_answer("hello"));
		SSVFairPlaySAPContext *ctx = [[SSVFairPlaySAPContext alloc] init];
		check("SSVFairPlaySAPContext signData:error:", [ctx signData:hello error:&error], server_answer("hello"));
		if (failures != 0) {
			std::printf("FAILED: %d\n", failures);
			return 1;
		}
		std::printf("inject-mescal-test: ok (11 hooked methods answered from the fake sapd)\n");
	}
	return 0;
}
