/*
 * libhakios.store.dylib: inside appstored and AppStore (build.sh STORE=1, see inject.c for how it gets there),
 * answers three questions that AppleMediaServices otherwise may wait on for ever with no fairplayd here
 * (docs/troika/FAIRPLAY-SESSAO.md; the facts are from core/docs/ru/notes.md, this file is written anew):
 *
 *   -[AMSUserAgent _sharedComponentFairPlayDeviceType]   a marked stand-in, not a device type
 *   -[ACAccount ams_storefront]                          Apple's answer, or STOREFRONT where it has none
 *   -[ACAccountStore _ams_localiTunesAccountAfterUpdatingStorefront:]
 *                                                        the local account as it is, without the update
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

#define DEVICE_TYPE CFSTR("REDWOOD-INJECTED-NOT-A-FAIRPLAY-DEVICE")
#define STOREFRONT  CFSTR("143503-2,8")          /* Brazil: the country of the Apple ID used */
#define SAID_CALLS  3

static int console = -1;
static const char *who = "?";

__attribute__((format(printf, 1, 2)))
static void
say(const char *format, ...)
{
	char line[320];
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
static id (*their_local_account)(id, SEL, uintptr_t);

static id
our_device_type(__unused id self, __unused SEL cmd)
{
	static atomic_int calls;

	if (atomic_fetch_add(&calls, 1) < SAID_CALLS) {
		say("FairPlay device type asked: answered with the stand-in");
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
		if (type[0] != '@') {
			say("[%s %s] returns \"%s\", not an object: left alone", r->class_name, r->selector, type);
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
