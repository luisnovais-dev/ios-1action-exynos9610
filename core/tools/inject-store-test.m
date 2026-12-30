// What core/userland/src/inject_store.c does to classes of the same names, on a Mac: inject-store-test.sh.
#import <Foundation/Foundation.h>

@interface AMSUserAgent : NSObject @end
@implementation AMSUserAgent
- (id)_sharedComponentFairPlayDeviceType { return @"theirs"; }
@end

@interface ACAccount : NSObject @property (copy) NSString *front; @end
@implementation ACAccount
- (id)ams_storefront { return self.front; }
- (id)ams_storefrontForMediaType:(id)type { return self.front; }
@end

@interface ACAccountStore : NSObject @end
@implementation ACAccountStore
- (id)_updateStorefrontInLocalAccount:(id)account { (void)account; return @"their-update"; }
- (id)ams_localiTunesAccount { return @"local"; }
- (id)_ams_localiTunesAccountAfterUpdatingStorefront:(BOOL)update { return @"updated"; }
- (id)_ams_localiTunesAccountForAccountMediaType:(id)mediaType updateStorefront:(BOOL)update {
	(void)update;
	return @"local-media";
}
@end

@interface AMSBinaryPromise : NSObject @end
@implementation AMSBinaryPromise
+ (instancetype)promiseWithSuccess { return [self new]; }
@end

@interface AMSBagActiveAccountProvider : NSObject @end
@implementation AMSBagActiveAccountProvider
- (id)bagStorefrontForAccountMediaType:(id)type { (void)type; return nil; }
@end

@interface AMSBagFixedAccountProvider : NSObject @end
@implementation AMSBagFixedAccountProvider
- (id)bagStorefrontForAccountMediaType:(id)type { (void)type; return nil; }
@end

@interface AMSBagNetworkDataSource : NSObject @end
@implementation AMSBagNetworkDataSource
- (id)cachedStorefront { return nil; }
@end

@interface AMSDevice : NSObject @end
@implementation AMSDevice
+ (id)deviceGUID { return @"their-guid"; }
+ (id)uniqueDeviceId { return @"their-unique-id"; }
@end

@interface SSDevice : NSObject @end
@implementation SSDevice
- (id)uniqueDeviceIdentifier { return @"their-ss-guid"; }
@end

int main(void) {
	@autoreleasepool {
		BOOL in = [@[@"appstored", @"AppStore"] containsObject:NSProcessInfo.processInfo.processName];
		ACAccount *a = [ACAccount new];
		id type = [[AMSUserAgent new] _sharedComponentFairPlayDeviceType];
		id none = [a ams_storefront];
		a.front = @"143441-1,29";
		id has = [a ams_storefront];
		id mediaNone = [ACAccount new] == nil ? nil : [[ACAccount new] ams_storefrontForMediaType:@"apps3"];
		id mediaHas = [a ams_storefrontForMediaType:@"apps3"];
		id bagActive = [[AMSBagActiveAccountProvider new] bagStorefrontForAccountMediaType:@"apps3"];
		id bagFixed = [[AMSBagFixedAccountProvider new] bagStorefrontForAccountMediaType:@"apps3"];
		id cached = [[AMSBagNetworkDataSource new] cachedStorefront];
		id account = [[ACAccountStore new] _ams_localiTunesAccountAfterUpdatingStorefront:YES];
		id accountMedia = [[ACAccountStore new] _ams_localiTunesAccountForAccountMediaType:@"apps3"
		                                                            updateStorefront:YES];
		id updated = [[ACAccountStore new] _updateStorefrontInLocalAccount:a];
		id devGuid = [AMSDevice deviceGUID];
		id uniqId = [AMSDevice uniqueDeviceId];
		id ssGuid = [[SSDevice new] uniqueDeviceIdentifier];
		const char *env = getenv("HAKIOS_STORE_IDENTITY");
		BOOL identityOk;
		if (in && env != NULL && env[0] != 0) {
			identityOk = [devGuid isEqual:@"1435032a8b1c"] && [uniqId isEqual:@"1435032a8b1c"] &&
			    [ssGuid isEqual:@"1435032a8b1c"];
		} else {
			identityOk = [devGuid isEqual:@"their-guid"] && [uniqId isEqual:@"their-unique-id"] &&
			    [ssGuid isEqual:@"their-ss-guid"];
		}
		BOOL ok = in ? [type isEqual:@"REDWOOD-INJECTED-NOT-A-FAIRPLAY-DEVICE"] && [none isEqual:@"143503-2,8"] &&
		    [has isEqual:@"143441-1,29"] && [mediaNone isEqual:@"143503-2,8"] && [mediaHas isEqual:@"143441-1,29"] &&
		    [bagActive isEqual:@"143503-2,8"] && [bagFixed isEqual:@"143503-2,8"] && [cached isEqual:@"143503-2,8"] &&
		    [account isEqual:@"local"] && [accountMedia isEqual:@"local-media"] && [updated isKindOfClass:[AMSBinaryPromise class]] && identityOk
		    : [type isEqual:@"theirs"] && none == nil && [account isEqual:@"updated"] && mediaNone == nil && [updated isEqual:@"their-update"] && identityOk &&
		      bagActive == nil && [account isEqual:@"updated"];
		printf("%s: %s\n", NSProcessInfo.processInfo.processName.UTF8String, ok ? "ok" : "FAILED");
		return !ok;
	}
}
