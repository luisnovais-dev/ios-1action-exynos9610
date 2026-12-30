// Host test of the NSURLSession completion-handler lifetime in
// core/userland/src/inject_anisette.mm (build.sh ANISETTE=1), driven by anisette-http-host-test.sh.
// This translation unit includes inject_anisette.mm directly, registers a NSURLProtocol that fails
// every request offline (no network, nothing is sent to gsa.apple.com) and calls the file's
// request_plist() on a https://gsa.apple.com/... URL. Built twice with AddressSanitizer:
//   - -fno-objc-arc (how the dylib was built before 2026-12-29): the __block NSError *transportError
//     assigned in the completion handler is a non-retained MRC pointer; once the handler's pool has
//     drained, reading it (transportError != nil / localizedDescription) is a use-after-free and
//     crashes in objc_msgSend. On the troika this killed amsaccountsd and appstored with SIGSEGV
//     right after "hakios-anisette: ... provisioning: starting" (fairplay-1/fairplay-2 logs); the
//     script expects this build to fail with a non-zero exit.
//   - -fobjc-arc (the fix): __block object variables are retained by the block; request_plist()
//     throws HttpError("offline probe") and the script expects exit 0 and that message.
#import <Foundation/Foundation.h>
#include <cstdio>
#include <cstring>

#include "inject_anisette.mm"

@interface HakiosOfflineProbe : NSURLProtocol
@end
@implementation HakiosOfflineProbe
+ (BOOL)canInitWithRequest:(NSURLRequest *)request { (void)request; return YES; }
+ (NSURLRequest *)canonicalRequestForRequest:(NSURLRequest *)request { return request; }
- (void)startLoading
{
	NSError *error = [NSError errorWithDomain:NSURLErrorDomain
	                                     code:NSURLErrorNotConnectedToInternet
	                                 userInfo:@{NSLocalizedDescriptionKey : @"offline probe"}];
	[self.client URLProtocol:self didFailWithError:error];
}
- (void)stopLoading {}
@end

int main(void)
{
	@autoreleasepool {
		[NSURLProtocol registerClass:[HakiosOfflineProbe class]];
		try {
			NSDictionary *answer = request_plist(@"https://gsa.apple.com/grandslam/GsService2/lookup", nil, @{});
			printf("unexpected answer: %s\n", answer.description.UTF8String);
			return 1;
		} catch (const std::exception &error) {
			printf("HttpError: %s\n", error.what());
			return std::strcmp(error.what(), "offline probe") == 0 ? 0 : 1;
		}
	}
}
