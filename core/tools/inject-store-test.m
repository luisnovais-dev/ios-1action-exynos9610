// What core/userland/src/inject_store.c does to classes of the same names, on a Mac: inject-store-test.sh.
#import <Foundation/Foundation.h>

@interface AMSUserAgent : NSObject @end
@implementation AMSUserAgent
- (id)_sharedComponentFairPlayDeviceType { return @"theirs"; }
@end

@interface ACAccount : NSObject @property (copy) NSString *front; @end
@implementation ACAccount
- (id)ams_storefront { return self.front; }
@end

@interface ACAccountStore : NSObject @end
@implementation ACAccountStore
- (id)ams_localiTunesAccount { return @"local"; }
- (id)_ams_localiTunesAccountAfterUpdatingStorefront:(BOOL)update { return @"updated"; }
@end

int main(void) {
	@autoreleasepool {
		BOOL in = [@[@"appstored", @"AppStore"] containsObject:NSProcessInfo.processInfo.processName];
		ACAccount *a = [ACAccount new];
		id type = [[AMSUserAgent new] _sharedComponentFairPlayDeviceType];
		id none = [a ams_storefront];
		a.front = @"143441-1,29";
		id has = [a ams_storefront];
		id account = [[ACAccountStore new] _ams_localiTunesAccountAfterUpdatingStorefront:YES];
		BOOL ok = in ? [type isEqual:@"REDWOOD-INJECTED-NOT-A-FAIRPLAY-DEVICE"] && [none isEqual:@"143503-2,8"] &&
		    [has isEqual:@"143441-1,29"] && [account isEqual:@"local"]
		    : [type isEqual:@"theirs"] && none == nil && [account isEqual:@"updated"];
		printf("%s: %s\n", NSProcessInfo.processInfo.processName.UTF8String, ok ? "ok" : "FAILED");
		return !ok;
	}
}
