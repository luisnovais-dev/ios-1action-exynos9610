/*
 * libhakios.store.dylib: inside appstored, AppStore, accountsd and amsaccountsd (build.sh STORE=1, see
 * inject.c for how it gets there -- accountsd/amsaccountsd added in fairplay-105, since those two, not
 * appstored/AppStore, are the processes that actually send auth/v1/native and had never had the GUID
 * hooks below reach them; every hook here uses objc_getClass and skips safely where a class is absent),
 * answers three questions that AppleMediaServices otherwise may wait on for ever with no fairplayd here
 * (docs/troika/FAIRPLAY-SESSAO.md; the facts are from core/docs/ru/notes.md, this file is written anew):
 *
 *   -[AMSUserAgent _sharedComponentFairPlayDeviceType]   the User-Agent token "dt:1": the Mac SAP-200 mode of
 *                                                        sapd (SapPlatform::macos) and the same value iAuth's
 *                                                        hook_fp_devtype_dt1 returns; AppleAuthStore returns nil
 *                                                        instead of a bogus token so the UA stays verifiable
 *   -[ACAccount ams_storefront]                          Apple's answer, or STOREFRONT where it has none
 *   -[ACAccount ams_storefrontForMediaType:]             same, per media type
 *   -[AMSBagActiveAccountProvider bagStorefrontForAccountMediaType:]
 *   -[AMSBagFixedAccountProvider bagStorefrontForAccountMediaType:]
 *   -[AMSBagNetworkDataSource cachedStorefront]          the storefront Apple's own bag never receives
 *   -[ACAccountStore _ams_localiTunesAccountAfterUpdatingStorefront:]
 *                                                        the local account as it is, without the update
 *   -[ACAccountStore _ams_localiTunesAccountForAccountMediaType:updateStorefront:]
 *                                                        the local account, forcing updateStorefront=NO
 *   -[ACAccountStore _updateStorefrontInLocalAccount:]    the AMSBinaryPromise the wait is on, answered
 *                                                        immediately when AMSBinaryPromise is there
 *   +[AMSDevice deviceGUID] / +[AMSDevice uniqueDeviceId] / -[SSDevice uniqueDeviceIdentifier]
 *                                                        the persistent 12-hex store GUID from the
 *                                                        identity file (same value in every process)
 *   AMSFairPlayContext / AMSKeybag fairplayContext...  nil + logged, never waiting on fairplayd's XPC
 *   +[AMSDefaults reversePushEnabled]                    2 (AMSDefaultsReversePushDisabled) and
 *   -[AMSURLProtocolHandler _shouldEnableReversePushForTask:]   NO: no APSR wait on the apsd this rootfs does not
 *                                                        provision (AppleAuthStore's ~35 s timeout note)
 *   +[AMSDefaults enableRemoteSecuritySigning] / -[AMSURLRequestEncoder enableRemoteSecuritySigning]
 *                                                        NO: Store signing is local (sapd), not a remote service
 *   -[AppInstallDownloadTask main] / -[AppInstallInstallTask main]  pass-through diagnostic log of the
 *                                                        item's propertyValues keys, package_url host/path and
 *                                                        sinf shape (P4 design; changes nothing; a real call
 *                                                        needs a logged-in download)
 *
 * The extra selectors above (2026-12-29) were confirmed present in this fork's own iOS 16.5
 * (20F66) dyld shared cache strings; the facts of where AMS waits came from reading
 * tiann/iauth and melvincarroz/ios-hyper (credit in docs/troika/FAIRPLAY-APPSTORE.md; its C
 * bodies were not copied -- these hooks are written anew over the same class/selector facts).
 * `_AMSFairPlayGetDeviceType` is NOT a 16.5 selector (0 hits in the cache); the one here is.
 *
 * It touches no key, enrollment, identity or keychain item, decrypts nothing and writes no file. It says
 * on the console what it replaced, what it did not find and the first calls of each.
 *
 * NOT TRIED ON A PHONE.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>

/* The AMS User-Agent carries this verbatim (e.g. "MacAppStore/3.0 ... (dt:1)"); a made-up string here makes the
 * UA disagree with the SAP-200 session sapd builds as SapPlatform::macos and Apple's verifier answers
 * "verificationFailure" (fairplay-8/9, 401 from sf-api-token-service). iAuth's hook_fp_devtype_dt1 returns the same. */
#define DEVICE_TYPE CFSTR("dt:1")
#define STOREFRONT  CFSTR("143503-2,8")          /* Brazil: the country of the Apple ID used */
#define SAID_CALLS  3
/* The persistent synthetic identity written by store-identity.py (their choice of STATE_DIR; env
 * override exists for the host test only). Never a real device's identifier; only the 12-hex GUID
 * is read here, and it is never printed whole. */
#define IDENTITY_FILE "/private/var/hakios-store/identity.json"

static char identity_guid[13];
static int identity_loaded;

static const char *
store_guid(void)
{
	char path[256];
	const char *env = getenv("HAKIOS_STORE_IDENTITY");
	FILE *f;
	char buf[2048];
	size_t n;

	if (identity_loaded) {
		return identity_guid[0] != 0 ? identity_guid : NULL;
	}
	identity_loaded = 1;
	snprintf(path, sizeof(path), "%s", env != NULL && env[0] != 0 ? env : IDENTITY_FILE);
	f = fopen(path, "r");
	if (f == NULL) {
		return NULL;
	}
	n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = 0;
	const char *key = strstr(buf, "\"store_guid\"");
	if (key == NULL) {
		return NULL;
	}
	key = strchr(key + 12, '"');
	if (key == NULL) {
		return NULL;
	}
	key++;
	for (int i = 0; i < 12; i++) {
		if (!isxdigit((unsigned char)key[i])) {
			return NULL;
		}
		identity_guid[i] = key[i];
	}
	identity_guid[12] = 0;
	return identity_guid;
}

static int console = -1;
static const char *who = "?";

__attribute__((format(printf, 1, 2)))
static void
say(const char *format, ...)
{
	char line[1024]; /* the P4 package dump lists every key of the item */
	int n = snprintf(line, sizeof(line), "hakios-store: %s: ", who);
	va_list arguments;

	va_start(arguments, format);
	vsnprintf(line + n, sizeof(line) - (size_t)n - 1, format, arguments);
	va_end(arguments);
	n = (int)strlen(line);
	line[n++] = '\n';
	(void)write(console >= 0 ? console : 2, line, (size_t)n);
}

static id (*their_storefront)(id, SEL);
static id (*their_storefront_media)(id, SEL, id);
static id (*their_bag_storefront)(id, SEL, id);
static id (*their_bag_fixed_storefront)(id, SEL, id);
static id (*their_cached_storefront)(id, SEL);
static id (*their_local_account)(id, SEL, uintptr_t);
static id (*their_local_account_media)(id, SEL, id, uintptr_t);
static id (*their_update_storefront)(id, SEL, id);
static id (*their_device_guid)(id, SEL);
static id (*their_unique_device_id)(id, SEL);
static id (*their_unique_device_identifier)(id, SEL);

/* FairPlay XPC ports (P1): the AMS FairPlay classes block on the fairplayd.H2 service, which this
 * kernel does not run. We answer immediately with nil so AMS promise chains fail fast instead of
 * hanging. Only an object-returning method is replaced; anything else is left alone. */
static id
our_no_fairplay_context(id self, SEL cmd, id argument)
{
	static atomic_int calls;

	(void)self;
	(void)cmd;
	(void)argument;
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("FairPlay context asked: answered nil without waiting on fairplayd");
	}
	return NULL;
}

static long
our_no_fairplay_context_int(id self, SEL cmd, id argument)
{
	static atomic_int calls;

	(void)self;
	(void)cmd;
	(void)argument;
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("FairPlay context ID asked (integer): answered 0 without waiting on fairplayd");
	}
	return 0;
}

static long
our_no_fairplay_context_kb_int(id self, SEL cmd, id argument)
{
	static atomic_int calls;

	(void)self;
	(void)cmd;
	(void)argument;
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("FairPlay keybag context asked (integer): answered 0 without waiting on fairplayd");
	}
	return 0;
}

static id
our_no_fairplay_context0(id self, SEL cmd)
{
	static atomic_int calls;

	(void)self;
	(void)cmd;
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("FairPlay context asked: answered nil without waiting on fairplayd");
	}
	return NULL;
}

static id
our_device_guid(id self, SEL cmd)
{
	static atomic_int calls;
	const char *guid = store_guid();
	id theirs = guid == NULL && their_device_guid != NULL ? their_device_guid(self, cmd) : NULL;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("device GUID asked: %s", guid != NULL ? "answered with the persistent store GUID" : "no identity file, left to the system");
	}
	return guid != NULL ? ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), guid) : theirs;
}

static id
our_unique_device_id(id self, SEL cmd)
{
	static atomic_int calls;
	const char *guid = store_guid();
	id theirs = guid == NULL && their_unique_device_id != NULL ? their_unique_device_id(self, cmd) : NULL;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("unique device id asked: %s", guid != NULL ? "answered with the persistent store GUID" : "no identity file, left to the system");
	}
	return guid != NULL ? ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), guid) : theirs;
}

static id
our_unique_device_identifier(id self, SEL cmd)
{
	static atomic_int calls;
	const char *guid = store_guid();
	id theirs = guid == NULL && their_unique_device_identifier != NULL ? their_unique_device_identifier(self, cmd) : NULL;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("unique device identifier asked: %s", guid != NULL ? "answered with the persistent store GUID" : "no identity file, left to the system");
	}
	return guid != NULL ? ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), guid) : theirs;
}

static id
our_device_type(__unused id self, __unused SEL cmd)
{
	static atomic_int calls;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("FairPlay device type asked: answered dt:1 (Mac SAP-200 mode)");
	}
	return (id)DEVICE_TYPE;
}

static id
our_storefront(id self, SEL cmd)
{
	static atomic_int calls;
	id theirs = their_storefront(self, cmd);

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("storefront asked: %s", theirs != NULL ? "the account has one" : "none, answered with ours");
	}
	return theirs != NULL ? theirs : (id)STOREFRONT;
}

static id
our_storefront_media(id self, SEL cmd, id media_type)
{
	static atomic_int calls;
	id theirs = their_storefront_media != NULL ? their_storefront_media(self, cmd, media_type) : NULL;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("storefront for media type asked: %s", theirs != NULL ? "the account has one" : "none, answered with ours");
	}
	return theirs != NULL ? theirs : (id)STOREFRONT;
}

static id
our_bag_storefront(id self, SEL cmd, id media_type)
{
	static atomic_int calls;
	id theirs = their_bag_storefront != NULL ? their_bag_storefront(self, cmd, media_type) : NULL;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("bag storefront asked (active): %s", theirs != NULL ? "answered by Apple" : "none, answered with ours");
	}
	return theirs != NULL ? theirs : (id)STOREFRONT;
}

static id
our_bag_fixed_storefront(id self, SEL cmd, id media_type)
{
	static atomic_int calls;
	id theirs = their_bag_fixed_storefront != NULL ? their_bag_fixed_storefront(self, cmd, media_type) : NULL;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("bag storefront asked (fixed): %s", theirs != NULL ? "answered by Apple" : "none, answered with ours");
	}
	return theirs != NULL ? theirs : (id)STOREFRONT;
}

static id
our_cached_storefront(id self, SEL cmd)
{
	static atomic_int calls;
	id theirs = their_cached_storefront != NULL ? their_cached_storefront(self, cmd) : NULL;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("cached storefront asked: %s", theirs != NULL ? "answered by Apple" : "none, answered with ours");
	}
	return theirs != NULL ? theirs : (id)STOREFRONT;
}

static void
our_update_storefront_void(id self, SEL cmd, id account)
{
	static atomic_int calls;

	(void)self;
	(void)cmd;
	(void)account;
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("update storefront asked (void on 16.5): answered at once without waiting");
	}
}

static id
our_update_storefront(id self, SEL cmd, id account)
{
	static atomic_int calls;
	Class promise = objc_getClass("AMSBinaryPromise");
	id answered = NULL;

	if (promise != Nil && class_getClassMethod(promise, sel_registerName("promiseWithSuccess")) != NULL) {
		answered = ((id (*)(id, SEL))objc_msgSend)((id)promise, sel_registerName("promiseWithSuccess"));
	}
	if (answered == NULL && their_update_storefront != NULL) {
		answered = their_update_storefront(self, cmd, account);
	}
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("update storefront asked: %s", (promise != Nil && answered != NULL) ? "answered with a ready promise" : "left to the system");
	}
	return answered;
}

static id
our_local_account_media(id self, SEL cmd, id media_type, uintptr_t update)
{
	static atomic_int calls;
	id account = NULL;

	(void)update;    /* always ask without the storefront update: that is the wait we are removing */
	if (their_local_account_media != NULL) {
		account = their_local_account_media(self, cmd, media_type, 0);
	}
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("local account for media type asked: %s", account != NULL ? "answered without updating" : "left to the system");
	}
	return account;
}

static id
our_local_account(id self, SEL cmd, uintptr_t update)
{
	static _Thread_local bool inside;
	static atomic_int calls;
	SEL plain = sel_registerName("ams_localiTunesAccount");
	id account = NULL;

	/* (should the plain getter come back here, the second time goes to Apple's method) */
	if (!inside && class_getInstanceMethod(object_getClass(self), plain) != NULL) {
		inside = true;
		account = ((id (*)(id, SEL))objc_msgSend)(self, plain);
		inside = false;
	}
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("local account asked: %s", account != NULL ? "answered without updating" : "left to the system");
	}
	return account != NULL ? account : their_local_account(self, cmd, update);
}

/* Reverse push (APSR) and remote security signing (P1, 2026-12-30). From the store tools' notes:
 * AppleAuthStore's compat says +[AMSDefaults reversePushEnabled] == 2 (AMSDefaultsReversePushDisabled)
 * makes -[AMSURLProtocolHandler shouldEnableReversePushForTask:] answer NO at once, avoiding the
 * 35 s Connection APSR timeout against an unprovisioned apsd on buyProduct; iAuth/AppleAuthStore
 * answer NO to enableRemoteSecuritySigning (the Store signing here is local, via sapd). The 16.5
 * selectors were confirmed in this fork's cache dump (ams-methods.tsv): reversePushEnabled
 * q16@0:8, _shouldEnableReversePushForTask: B24@0:8@16, enableRemoteSecuritySigning B16@0:8. */
static long
our_reverse_push_enabled(id self, SEL cmd)
{
	static atomic_int calls;

	(void)self;
	(void)cmd;
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("reverse push enabled asked: answered 2 (disabled) without waiting on apsd");
	}
	return 2;
}

static bool
our_no_reverse_push(id self, SEL cmd, id task)
{
	static atomic_int calls;

	(void)self;
	(void)cmd;
	(void)task;
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("reverse push for task asked: answered NO without waiting on apsd");
	}
	return false;
}

static bool
our_no_remote_signing(id self, SEL cmd)
{
	static atomic_int calls;

	(void)self;
	(void)cmd;
	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("remote security signing asked: answered NO (signing is local)");
	}
	return false;
}

/* P4 (2026-12-30): diagnostic pass-through hooks on the two Store install tasks of the 16.5 cache
 * (docs/troika/FAIRPLAY-APPSTORE.md, "P4 — desenho do encaixe de instalacao/decrypt para o 16.5"):
 * -[AppInstallDownloadTask main] and -[AppInstallInstallTask main] are void, no arguments (the iOS 27
 * mainWithCompletionHandler: variant does not exist here). They change nothing: they only log what the
 * item carries (propertyValues keys, package_url host+path, sinf shape, bundle id) so the decrypt step
 * (DecryptDataConsumer -> fpdec) can be wired from evidence on the first real download. Only the URL's
 * host and path are printed (no query string/token). Not exercised on a phone yet. */
static void (*their_app_dl_main)(id, SEL);
static void (*their_app_inst_main)(id, SEL);

static const char *
cstr(id object)
{
	if (object == NULL) {
		return "(nil)";
	}
	id description = ((id (*)(id, SEL))objc_msgSend)(object, sel_registerName("description"));
	if (description == NULL) {
		return "(no description)";
	}
	const char *text = ((const char *(*)(id, SEL))objc_msgSend)(description, sel_registerName("UTF8String"));
	return text != NULL ? text : "(not UTF-8)";
}

static bool
responds(id object, const char *selector)
{
	return object != NULL && class_respondsToSelector(object_getClass(object), sel_registerName(selector));
}

static id
ivar_object(id object, const char *name)
{
	Ivar ivar = object != NULL ? class_getInstanceVariable(object_getClass(object), name) : NULL;
	return ivar != NULL ? object_getIvar(object, ivar) : NULL;
}

static void
log_appinstall_task(const char *task, id self)
{
	id package = ivar_object(self, "_package");
	id install = ivar_object(self, "_install");
	id props = responds(package, "propertyValues")
	               ? ((id (*)(id, SEL))objc_msgSend)(package, sel_registerName("propertyValues"))
	               : NULL;
	id iprops = responds(install, "propertyValues")
	                ? ((id (*)(id, SEL))objc_msgSend)(install, sel_registerName("propertyValues"))
	                : NULL;
	id sinf = NULL, url = NULL, bundle = NULL;
	const char *host = "(none)", *path = "(none)";
	char sinf_buffer[64];
	const char *sinf_shape = "(none)";

	if (props != NULL && responds(props, "objectForKey:")) {
		sinf = ((id (*)(id, SEL, id))objc_msgSend)(props, sel_registerName("objectForKey:"), (id)CFSTR("sinf"));
		url = ((id (*)(id, SEL, id))objc_msgSend)(props, sel_registerName("objectForKey:"), (id)CFSTR("package_url"));
		bundle = ((id (*)(id, SEL, id))objc_msgSend)(props, sel_registerName("objectForKey:"), (id)CFSTR("bundle_id"));
	}
	Class nsurl = objc_getClass("NSURL");
	id nsurl_object = NULL;
	if (url != NULL && nsurl != Nil) {
		if (responds(url, "host")) {
			nsurl_object = url;
		} else if (responds(url, "length")) {
			nsurl_object = ((id (*)(id, SEL, id))objc_msgSend)((id)nsurl, sel_registerName("URLWithString:"), url);
		}
	}
	if (nsurl_object != NULL) {
		host = cstr(((id (*)(id, SEL))objc_msgSend)(nsurl_object, sel_registerName("host")));
		path = cstr(((id (*)(id, SEL))objc_msgSend)(nsurl_object, sel_registerName("path")));
	}
	if (sinf != NULL) {
		if (responds(sinf, "length")) {
			snprintf(sinf_buffer, sizeof(sinf_buffer), "data(%lu bytes)",
			         (unsigned long)((unsigned long (*)(id, SEL))objc_msgSend)(sinf, sel_registerName("length")));
			sinf_shape = sinf_buffer;
		} else if (responds(sinf, "count")) {
			snprintf(sinf_buffer, sizeof(sinf_buffer), "array(%lu items)",
			         (unsigned long)((unsigned long (*)(id, SEL))objc_msgSend)(sinf, sel_registerName("count")));
			sinf_shape = sinf_buffer;
		} else {
			sinf_shape = cstr(sinf);
		}
	}
	say("%s: package keys=[%s] install keys=[%s] bundle=[%s] url=[%s%s] sinf=%s (unchanged; P4 diagnostic)",
	    task,
	    (props != NULL && responds(props, "allKeys"))
	        ? cstr(((id (*)(id, SEL))objc_msgSend)(props, sel_registerName("allKeys")))
	        : "(none)",
	    (iprops != NULL && responds(iprops, "allKeys"))
	        ? cstr(((id (*)(id, SEL))objc_msgSend)(iprops, sel_registerName("allKeys")))
	        : "(none)",
	    cstr(bundle), host, path, sinf_shape);
}

static void
our_app_dl_main(id self, SEL cmd)
{
	static atomic_int calls;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		log_appinstall_task("P4 AppInstallDownloadTask", self);
	}
	if (their_app_dl_main != NULL) {
		their_app_dl_main(self, cmd);
	}
}

static void
our_app_inst_main(id self, SEL cmd)
{
	static atomic_int calls;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		log_appinstall_task("P4 AppInstallInstallTask", self);
	}
	if (their_app_inst_main != NULL) {
		their_app_inst_main(self, cmd);
	}
}

static struct replacement {
	const char *class_name, *selector;
	IMP ours;
	void *theirs;                    /* where Apple's implementation is kept, if ours calls it */
	bool done;
} replacements[] = {
	{ "AMSUserAgent", "_sharedComponentFairPlayDeviceType", (IMP)our_device_type, NULL, false },
	{ "ACAccount", "ams_storefront", (IMP)our_storefront, &their_storefront, false },
	{ "ACAccountStore", "_ams_localiTunesAccountAfterUpdatingStorefront:", (IMP)our_local_account,
	    &their_local_account, false },
	{ "ACAccount", "ams_storefrontForMediaType:", (IMP)our_storefront_media, &their_storefront_media, false },
	{ "AMSBagActiveAccountProvider", "bagStorefrontForAccountMediaType:", (IMP)our_bag_storefront,
	    &their_bag_storefront, false },
	{ "AMSBagFixedAccountProvider", "bagStorefrontForAccountMediaType:", (IMP)our_bag_fixed_storefront,
	    &their_bag_fixed_storefront, false },
	{ "AMSBagNetworkDataSource", "cachedStorefront", (IMP)our_cached_storefront, &their_cached_storefront, false },
	{ "ACAccountStore", "_ams_localiTunesAccountForAccountMediaType:updateStorefront:", (IMP)our_local_account_media,
	    &their_local_account_media, false },
	{ "ACAccountStore", "_updateStorefrontInLocalAccount:", (IMP)our_update_storefront, &their_update_storefront, false },
	{ "AMSDevice", "deviceGUID", (IMP)our_device_guid, &their_device_guid, false },
	{ "AMSDevice", "uniqueDeviceId", (IMP)our_unique_device_id, &their_unique_device_id, false },
	{ "SSDevice", "uniqueDeviceIdentifier", (IMP)our_unique_device_identifier, &their_unique_device_identifier, false },
	{ "AMSFairPlayContext", "fairplayContextIDWithError:", (IMP)our_no_fairplay_context, NULL, false },
	{ "AMSFairPlayContext", "fairplayContextWithError:", (IMP)our_no_fairplay_context, NULL, false },
	{ "AMSKeybag", "fairplayContextWithError:", (IMP)our_no_fairplay_context, NULL, false },
	{ "AMSKeybag", "fairplayContextWithError", (IMP)our_no_fairplay_context0, NULL, false },
	{ "AMSKeybag", "fairplayContextIDWithError:", (IMP)our_no_fairplay_context, NULL, false },
	{ "AMSDefaults", "reversePushEnabled", (IMP)our_reverse_push_enabled, NULL, false },
	{ "AMSURLProtocolHandler", "_shouldEnableReversePushForTask:", (IMP)our_no_reverse_push, NULL, false },
	{ "AMSDefaults", "enableRemoteSecuritySigning", (IMP)our_no_remote_signing, NULL, false },
	{ "AMSURLRequestEncoder", "enableRemoteSecuritySigning", (IMP)our_no_remote_signing, NULL, false },
	{ "AppInstallDownloadTask", "main", (IMP)our_app_dl_main, &their_app_dl_main, false },
	{ "AppInstallInstallTask", "main", (IMP)our_app_inst_main, &their_app_inst_main, false },
};

/* Called again for every image: the classes and their categories arrive with their frameworks. */
static void
install(__unused const struct mach_header *header, __unused intptr_t slide)
{
	static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

	pthread_mutex_lock(&lock);
	for (size_t i = 0; i < sizeof(replacements) / sizeof(replacements[0]); i++) {
		struct replacement *r = &replacements[i];
		Class cls;
		SEL selector;
		Method method;
		char type[8] = "";

		if (r->done || (cls = objc_getClass(r->class_name)) == NULL) {
			continue;
		}
		selector = sel_registerName(r->selector);
		method = class_getInstanceMethod(cls, selector);
		if (method == NULL) {
			method = class_getClassMethod(cls, selector);
		}
		if (method == NULL) {
			continue;                /* (a category may still come) */
		}
		r->done = true;
		method_getReturnType(method, type, sizeof(type));
		if (strcmp(r->selector, "main") == 0 && type[0] == 'v' &&
		    (strcmp(r->class_name, "AppInstallDownloadTask") == 0 ||
		     strcmp(r->class_name, "AppInstallInstallTask") == 0)) {
			*(IMP *)r->theirs = method_getImplementation(method);
			method_setImplementation(method, r->ours);
			say("[%s %s] returns \"%s\": replaced with a diagnostic pass-through (P4)", r->class_name,
			    r->selector, type);
			continue;
		}
		if (strcmp(r->class_name, "AMSDefaults") == 0 && strcmp(r->selector, "reversePushEnabled") == 0 &&
		    type[0] == 'q') {
			method_setImplementation(method, r->ours);
			say("[%s %s] returns \"%s\": replaced with 2 (reverse push disabled)", r->class_name, r->selector, type);
			continue;
		}
		if (strcmp(r->class_name, "AMSURLProtocolHandler") == 0 &&
		    strcmp(r->selector, "_shouldEnableReversePushForTask:") == 0 && type[0] == 'B') {
			method_setImplementation(method, r->ours);
			say("[%s %s] returns \"%s\": replaced with NO (no APSR wait)", r->class_name, r->selector, type);
			continue;
		}
		if (strcmp(r->selector, "enableRemoteSecuritySigning") == 0 && type[0] == 'B') {
			method_setImplementation(method, r->ours);
			say("[%s %s] returns \"%s\": replaced with NO (local signing only)", r->class_name, r->selector, type);
			continue;
		}
		if (strcmp(r->selector, "reversePushEnabled") == 0 || strcmp(r->selector, "enableRemoteSecuritySigning") == 0 ||
		    strcmp(r->selector, "_shouldEnableReversePushForTask:") == 0) {
			say("[%s %s] returns \"%s\", unexpected: left alone", r->class_name, r->selector, type);
			continue;
		}
		if (type[0] != '@') {
			/* iOS 16.5: the FairPlay context selectors return an integer context id, not an object.
			 * Answer 0 immediately instead of waiting on fairplayd.H2's XPC (same fail-fast intent). */
			if (strcmp(r->class_name, "AMSFairPlayContext") == 0 && strcmp(r->selector, "fairplayContextIDWithError:") == 0) {
				method_setImplementation(method, (IMP)our_no_fairplay_context_int);
				say("[%s %s] returns \"%s\": replaced with integer fail-fast (0)", r->class_name, r->selector, type);
			} else if (strcmp(r->class_name, "ACAccountStore") == 0 && strcmp(r->selector, "_updateStorefrontInLocalAccount:") == 0) {
				method_setImplementation(method, (IMP)our_update_storefront_void);
				say("[%s %s] returns \"%s\": replaced with void fail-fast", r->class_name, r->selector, type);
			} else if (strcmp(r->class_name, "AMSKeybag") == 0 && strcmp(r->selector, "fairplayContextWithError:") == 0) {
				method_setImplementation(method, (IMP)our_no_fairplay_context_kb_int);
				say("[%s %s] returns \"%s\": replaced with integer fail-fast (0)", r->class_name, r->selector, type);
			} else {
				say("[%s %s] returns \"%s\", not an object: left alone", r->class_name, r->selector, type);
			}
			continue;
		}
		if (r->theirs != NULL) {
			*(IMP *)r->theirs = method_getImplementation(method);
		}
		method_setImplementation(method, r->ours);
		say("[%s %s] replaced", r->class_name, r->selector);
	}
	pthread_mutex_unlock(&lock);
}

/* What was never found, said once the program has had time to load what it loads. */
static void *
report(__unused void *argument)
{
	sleep(30);
	install(NULL, 0);
	for (size_t i = 0; i < sizeof(replacements) / sizeof(replacements[0]); i++) {
		if (!replacements[i].done) {
			say("[%s %s] not found after 30 s", replacements[i].class_name, replacements[i].selector);
		}
	}
	return NULL;
}

__attribute__((constructor))
static void
hakios_store_init(void)
{
	const char *name = getprogname();
	pthread_t thread;

	if (name == NULL || (strcmp(name, "appstored") != 0 && strcmp(name, "AppStore") != 0)) {
		return;
	}
	who = name;
	/* an application's standard error goes nowhere here */
	console = open("/dev/console", O_WRONLY | O_NOCTTY);
	/* the application's os_log and standard error too: without them nothing says where the store stops.
	 * (Whether libtrace still reads the variable this late is not known.) */
	setenv("OS_ACTIVITY_DT_MODE", "YES", 1);
	if (console >= 0) {
		(void)dup2(console, 2);
	}
	say("in");
	_dyld_register_func_for_add_image(install);     /* also called for every image already there */
	if (pthread_create(&thread, NULL, report, NULL) == 0) {
		pthread_detach(thread);
	}
}
