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

@interface AMSFairPlayContext : NSObject @end
@implementation AMSFairPlayContext
- (id)fairplayContextIDWithError:(id)err { (void)err; return @"their-fp"; }
- (id)fairplayContextWithError:(id)err { (void)err; return @"their-fp"; }
@end

@interface AMSKeybag : NSObject @end
@implementation AMSKeybag
- (id)fairplayContextWithError:(id)err { (void)err; return @"their-kb"; }
@end

@interface AMSDefaults : NSObject @end
@implementation AMSDefaults
+ (long long)reversePushEnabled { return 1; }
+ (BOOL)enableRemoteSecuritySigning { return YES; }
@end

@interface AMSURLProtocolHandler : NSObject @end
@implementation AMSURLProtocolHandler
- (BOOL)_shouldEnableReversePushForTask:(id)task { (void)task; return YES; }
@end

@interface AMSURLRequestEncoder : NSObject @end
@implementation AMSURLRequestEncoder
- (BOOL)enableRemoteSecuritySigning { return YES; }
@end

@interface AppPackage : NSObject
@property (copy) NSDictionary *propertyValues;
@end
@implementation AppPackage
@end

@interface AppInstall : NSObject
@property (copy) NSDictionary *propertyValues;
@end
@implementation AppInstall
@end

static int g_app_dl_calls = 0;
static int g_app_inst_calls = 0;

@interface AppInstallDownloadTask : NSObject {
	AppPackage *_package;
	AppInstall *_install;
}
- (void)main;
@end
@implementation AppInstallDownloadTask
- (void)main { g_app_dl_calls++; }
@end

@interface AppInstallInstallTask : NSObject {
	AppPackage *_package;
	AppInstall *_install;
}
- (void)main;
@end
@implementation AppInstallInstallTask
- (void)main { g_app_inst_calls++; }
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
		id fpId = [[AMSFairPlayContext new] fairplayContextIDWithError:nil];
		id fpCtx = [[AMSFairPlayContext new] fairplayContextWithError:nil];
		id kbCtx = [[AMSKeybag new] fairplayContextWithError:nil];
		long long rpEnabled = [AMSDefaults reversePushEnabled];
		BOOL rpTask = [[AMSURLProtocolHandler new] _shouldEnableReversePushForTask:@"task"];
		BOOL remoteDefaults = [AMSDefaults enableRemoteSecuritySigning];
		BOOL remoteEncoder = [[AMSURLRequestEncoder new] enableRemoteSecuritySigning];
		const char *env = getenv("HAKIOS_STORE_IDENTITY");
		BOOL fpOk = in ? (fpId == nil && fpCtx == nil && kbCtx == nil)
		    : ([fpId isEqual:@"their-fp"] && [fpCtx isEqual:@"their-fp"] && [kbCtx isEqual:@"their-kb"]);
		BOOL pushOk = in ? (rpEnabled == 2 && rpTask == NO && remoteDefaults == NO && remoteEncoder == NO)
		    : (rpEnabled == 1 && rpTask == YES && remoteDefaults == YES && remoteEncoder == YES);
		AppPackage *pkg = [AppPackage new];
		pkg.propertyValues = @{
			@"package_url" : [NSURL URLWithString:@"https://downloaddispatch.itunes.apple.com/WebObjects/DownloadDispatch.woa/wa/ent/download?token=SECRET"],
			@"sinf" : [NSData dataWithBytes:"abc" length:3],
			@"bundle_id" : @"com.example.synthetic", @"item_id" : @1
		};
		AppInstall *ins = [AppInstall new];
		ins.propertyValues = @{ @"bundle_id" : @"com.example.synthetic", @"item_id" : @1 };
		AppInstallDownloadTask *dlTask = [AppInstallDownloadTask new];
		[dlTask setValue:pkg forKey:@"_package"];
		[dlTask setValue:ins forKey:@"_install"];
		[dlTask main];
		AppInstallInstallTask *instTask = [AppInstallInstallTask new];
		[instTask setValue:pkg forKey:@"_package"];
		[instTask setValue:ins forKey:@"_install"];
		[instTask main];
		BOOL p4Ok = (g_app_dl_calls == 1 && g_app_inst_calls == 1);
		BOOL identityOk;
		NSString *theirGuid = nil;
		if (in && env != NULL && env[0] != 0) {
			NSString *text = [NSString stringWithContentsOfFile:[NSString stringWithUTF8String:env]
			                                              encoding:NSUTF8StringEncoding error:nil];
			NSRange key = [text rangeOfString:@"\"store_guid\""];
			if (key.location != NSNotFound) {
				NSRange colon = [text rangeOfString:@":" options:0
				                             range:NSMakeRange(key.location + key.length, 16)];
				if (colon.location != NSNotFound) {
					NSUInteger qStart = colon.location + 1;
				NSUInteger qLen = qStart <= text.length ? text.length - qStart : 0;
				NSRange quote = [text rangeOfString:@"\"" options:0 range:NSMakeRange(qStart, qLen)];
				if (quote.location != NSNotFound) {
						NSUInteger eStart = quote.location + 1;
						NSUInteger eLen = eStart <= text.length ? text.length - eStart : 0;
						NSRange end = [text rangeOfString:@"\"" options:0 range:NSMakeRange(eStart, eLen)];
						if (end.location != NSNotFound)
							theirGuid = [text substringWithRange:NSMakeRange(quote.location + 1,
						                                                end.location - quote.location - 1)];
					}
				}
			}
			identityOk = theirGuid.length == 12 && [devGuid isEqual:theirGuid] && [uniqId isEqual:theirGuid] &&
			    [ssGuid isEqual:theirGuid];
		} else {
			identityOk = [devGuid isEqual:@"their-guid"] && [uniqId isEqual:@"their-unique-id"] &&
			    [ssGuid isEqual:@"their-ss-guid"];
		}
		BOOL ok = in ? [type isEqual:@"dt:1"] && [none isEqual:@"143503-2,8"] &&
		    [has isEqual:@"143441-1,29"] && [mediaNone isEqual:@"143503-2,8"] && [mediaHas isEqual:@"143441-1,29"] &&
		    [bagActive isEqual:@"143503-2,8"] && [bagFixed isEqual:@"143503-2,8"] && [cached isEqual:@"143503-2,8"] &&
		    [account isEqual:@"local"] && [accountMedia isEqual:@"local-media"] && [updated isKindOfClass:[AMSBinaryPromise class]] && identityOk && fpOk && pushOk && p4Ok
		    : [type isEqual:@"theirs"] && none == nil && [account isEqual:@"updated"] && mediaNone == nil && [updated isEqual:@"their-update"] && identityOk && fpOk && pushOk && p4Ok &&
		      bagActive == nil && [account isEqual:@"updated"];
		printf("%s: %s\n", NSProcessInfo.processInfo.processName.UTF8String, ok ? "ok" : "FAILED");
		return !ok;
	}
}
