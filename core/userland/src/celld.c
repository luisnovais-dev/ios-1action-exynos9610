// SPDX-License-Identifier: MIT-0
/*
 * celld: the troika modem's cellular data context (drivers/modem/hakios.troika_modem.c, the RAW PDP channels)
 * made a network service iOS knows, so that names resolve and iOS routes over cellular when nothing better is up.
 *
 * Adapted from the Scion project's scion-celld (MIT-0), which reads the Galaxy S9's kern.hakios.cp.info and
 * kern.hakios.cp.addr. The troika kernel publishes the same state as individual sysctls instead:
 *   kern.hakios.cellular_data     int, 1 while the data context (PDP) is up
 *   kern.hakios.cellular_ip       "a.b.c.d", the context's IPv4 address
 *   kern.hakios.cellular_gateway  "a.b.c.d", the context's gateway (empty if the modem gives none)
 *   kern.hakios.cellular_mtu      int, the context's MTU
 *   kern.hakios.cellular_dns      space-separated DNS servers (empty if none)
 *   kern.hakios.cellular_up, _registered, _bars, _dbm, _radio   the modem's state (logged only)
 * and publishes, while the context is up, into configd's dynamic store (what CommCenter does on an iPhone):
 *   State:/Network/Service/<ID>        PrimaryRank = Last  (Wi-Fi, or anything else with a default route, wins)
 *   State:/Network/Service/<ID>/IPv4   Addresses = the context's address, DestAddresses = the same (the point-to-
 *                                      point peer the modem gives), InterfaceName pdp_ip0, Router = the gateway if
 *                                      there is one, else the address itself (as on the S9: every route goes
 *                                      straight out of the interface); no SubnetMasks, as in the original (the
 *                                      interface is point to point; IPMonitor adds no subnet route without a mask)
 *   State:/Network/Service/<ID>/DNS    ServerAddresses = the context's DNS servers (only when there are any)
 * IPMonitor then makes the default route, the resolver configuration and the network state from them as for
 * any service. When the context goes away (or its address changes) the keys are removed and set again. Nothing
 * else is touched; no Apple file is changed.
 *
 * Without the modem in this boot (the driver's sysctls absent, or no troika_modem= boot argument) it exits 0 at
 * once and launchd leaves it. A line per change goes to /private/var/log/celld.log; the addresses, gateway and
 * DNS servers are never written there.
 *
 *   celld          the daemon
 *   celld -d       one look: the kernel's sysctls and configd's global IPv4 and DNS state, then exit
 *
 * Offline model (never used by the job):
 *   SCION_CELLD_FAKE=FILE   read the cellular_* values from FILE, one name=value per line, instead of the
 *                           kernel's sysctls ("cellular_data=1", "cellular_ip=10.0.0.2", ...; the names may
 *                           carry the kern.hakios. prefix, # starts a comment)
 *   SCION_CELLD_IF=NAME     the interface name published (default pdp_ip0)
 *   SCION_CELLD_DRY=1       do not talk to configd: print what would be published or removed (with -d, also
 *                           the values read), so the mapping can be run off the phone
 *   SCION_CELLD_LOG=PATH    the log file (default /private/var/log/celld.log)
 */
#include <CoreFoundation/CoreFoundation.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <time.h>
#include <unistd.h>

/* SystemConfiguration's dynamic store (public C API; declared here because the iPhoneOS SDK does not ship its header) */
typedef const struct __SCDynamicStore *SCDynamicStoreRef;
extern SCDynamicStoreRef SCDynamicStoreCreate(CFAllocatorRef, CFStringRef, void *, void *);
extern Boolean SCDynamicStoreSetMultiple(SCDynamicStoreRef, CFDictionaryRef, CFArrayRef, CFArrayRef);
extern CFPropertyListRef SCDynamicStoreCopyValue(SCDynamicStoreRef, CFStringRef);
extern int SCError(void);
extern const char *SCErrorString(int);

#define SERVICE_ID      "5C10D000-CE11-4A7A-9000-5C1000000001"
#define LOG             "/private/var/log/celld.log"
#define MAX_DNS         8

static void
say(const char *fmt, ...)
{
	char line[512];
	time_t t = time(NULL);
	struct tm tm;
	struct stat st;
	va_list ap;
	FILE *f;
	const char *log = getenv("SCION_CELLD_LOG");

	gmtime_r(&t, &tm);
	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (log == NULL || log[0] == 0) {
		log = LOG;
	}
	if (stat(log, &st) == 0 && st.st_size > 256 * 1024) {
		(void)truncate(log, 0);
	}
	if ((f = fopen(log, "a")) != NULL) {
		fprintf(f, "%04d-%02d-%02dT%02d:%02d:%02dZ %s\n", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
		    tm.tm_min, tm.tm_sec, line);
		fclose(f);
	}
	fprintf(stderr, "celld: %s\n", line);
}

static const char *
fake_path(void)
{
	const char *fake = getenv("SCION_CELLD_FAKE");

	return fake != NULL && fake[0] != 0 ? fake : NULL;
}

static bool
env_on(const char *name)
{
	const char *v = getenv(name);

	return v != NULL && v[0] != 0 && strcmp(v, "0") != 0;
}

/* trim trailing whitespace (and, with both, leading spaces too) */
static void
trim(char *s, bool both)
{
	char *p = s;
	size_t n;

	if (both) {
		while (*p == ' ' || *p == '\t') {
			p++;
		}
		if (p != s) {
			memmove(s, p, strlen(p) + 1);
		}
	}
	n = strlen(s);
	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
		s[--n] = 0;
	}
}

/* SCION_CELLD_FAKE: FILE with name=value lines (names may carry the kern.hakios. prefix) */
static bool
fake_lookup(const char *name, char *out, size_t n)
{
	const char *path = fake_path();
	const char *bare = name;
	char line[512];
	FILE *f;
	bool got = false;

	out[0] = 0;
	if (path == NULL || (f = fopen(path, "r")) == NULL) {
		return false;
	}
	if (strncmp(bare, "kern.hakios.", 12) == 0) {
		bare += 12;
	}
	while (fgets(line, sizeof(line), f) != NULL) {
		char *eq, *k, *v;

		line[strcspn(line, "\r\n")] = 0;
		k = line;
		while (*k == ' ' || *k == '\t') {
			k++;
		}
		if (*k == 0 || *k == '#') {
			continue;
		}
		eq = strchr(k, '=');
		if (eq == NULL) {
			continue;
		}
		*eq = 0;
		v = eq + 1;
		trim(k, false);
		trim(v, true);
		if (strcmp(k, name) == 0 || strcmp(k, bare) == 0) {
			strlcpy(out, v, n);
			got = true;
			break;
		}
	}
	fclose(f);
	return got;
}

static bool
read_string(const char *name, char *out, size_t n)
{
	size_t len = n;

	out[0] = 0;
	if (fake_path() != NULL) {
		return fake_lookup(name, out, n);
	}
	if (sysctlbyname(name, out, &len, NULL, 0) != 0) {
		out[0] = 0;
		return false;
	}
	out[n - 1] = 0;
	trim(out, true);
	return true;
}

static int
read_int(const char *name, int def, bool *found)
{
	int v = 0;
	size_t len = sizeof(v);

	if (found != NULL) {
		*found = false;
	}
	if (fake_path() != NULL) {
		char b[64];

		if (!fake_lookup(name, b, sizeof(b))) {
			return def;
		}
		if (found != NULL) {
			*found = true;
		}
		return (int)strtol(b, NULL, 10);
	}
	if (sysctlbyname(name, &v, &len, NULL, 0) != 0) {
		return def;
	}
	if (found != NULL) {
		*found = true;
	}
	return v;
}

/* the value of NAME=... in kern.bootargs, long (-1 if absent) */
static long
bootarg_value(const char *name)
{
	char args[1024];
	char pat[64];
	size_t len = sizeof(args) - 1;
	const char *p;

	memset(args, 0, sizeof(args));
	if (sysctlbyname("kern.bootargs", args, &len, NULL, 0) != 0) {
		return -1;
	}
	args[sizeof(args) - 1] = 0;
	snprintf(pat, sizeof(pat), "%s=", name);
	for (p = args; (p = strstr(p, pat)) != NULL; p++) {
		if (p == args || p[-1] == ' ') {
			return strtol(p + strlen(pat), NULL, 10);
		}
	}
	return -1;
}

static bool
is_addr(const char *s)
{
	unsigned a, b, c, d;
	char x;

	return sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &x) == 4 && a > 0 && a < 224 && a != 127 && b < 256 && c < 256 &&
	       d < 256;
}

static const char *
iface_name(void)
{
	const char *v = getenv("SCION_CELLD_IF");

	return v != NULL && v[0] != 0 ? v : "pdp_ip0";
}

static CFStringRef
str(const char *s)
{
	return CFStringCreateWithCString(NULL, s, kCFStringEncodingUTF8);
}

static CFStringRef
key(const char *entity)
{
	return entity == NULL ? str("State:/Network/Service/" SERVICE_ID) :
	       CFStringCreateWithFormat(NULL, NULL, CFSTR("State:/Network/Service/" SERVICE_ID "/%s"), entity);
}

static bool
publish(SCDynamicStoreRef store, const char *ip, const char *gateway, const char *dns, int mtu, bool dry, int *nservers)
{
	CFMutableDictionaryRef all = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
	    &kCFTypeDictionaryValueCallBacks);
	CFMutableDictionaryRef svc = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
	    &kCFTypeDictionaryValueCallBacks);
	CFMutableDictionaryRef v4 = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
	    &kCFTypeDictionaryValueCallBacks);
	CFMutableDictionaryRef dn = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
	    &kCFTypeDictionaryValueCallBacks);
	CFMutableArrayRef servers = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
	CFStringRef a = str(ip), router = is_addr(gateway) && strcmp(gateway, ip) != 0 ? str(gateway) : (CFStringRef)CFRetain(a);
	CFStringRef iface = str(iface_name());
	CFStringRef k1 = key(NULL), k2 = key("IPv4"), k3 = key("DNS");
	CFArrayRef addrs = CFArrayCreate(NULL, (const void **)&a, 1, &kCFTypeArrayCallBacks);
	char list[160] = "", seen[MAX_DNS][40];
	int nseen = 0;
	bool ok;

	/*
	 * cellular_dns is space-separated: keep every valid server, once, in order. As on the S9's
	 * scion-celld: Addresses and DestAddresses are the context's own address (its point-to-point
	 * peer); Router is the modem's gateway when there is one, else the address itself, and
	 * SubnetMasks is deliberately absent (IPMonitor's IPv4RouteListCreateWithDictionary gives the
	 * point-to-point default route without a subnet; adding 255.255.255.255 changes how it reads
	 * a router equal to the address).
	 */
	if (dns != NULL) {
		strlcpy(list, dns, sizeof(list));
		for (char *save = NULL, *tok = strtok_r(list, " \t\r\n", &save); tok != NULL && nseen < MAX_DNS;
		    tok = strtok_r(NULL, " \t\r\n", &save)) {
			bool dup = false;
			CFStringRef t;

			if (!is_addr(tok)) {
				continue;
			}
			for (int i = 0; i < nseen; i++) {
				if (strcmp(seen[i], tok) == 0) {
					dup = true;
					break;
				}
			}
			if (dup) {
				continue;
			}
			strlcpy(seen[nseen], tok, sizeof(seen[nseen]));
			t = str(seen[nseen]);
			CFArrayAppendValue(servers, t);
			CFRelease(t);
			nseen++;
		}
	}
	if (nservers != NULL) {
		*nservers = nseen;
	}
	CFDictionarySetValue(svc, CFSTR("PrimaryRank"), CFSTR("Last"));
	CFDictionarySetValue(svc, CFSTR("UserDefinedName"), CFSTR("Cellular (celld)"));
	CFDictionarySetValue(v4, CFSTR("Addresses"), addrs);
	CFDictionarySetValue(v4, CFSTR("DestAddresses"), addrs);
	CFDictionarySetValue(v4, CFSTR("InterfaceName"), iface);
	CFDictionarySetValue(v4, CFSTR("Router"), router);
	CFDictionarySetValue(dn, CFSTR("ServerAddresses"), servers);
	CFDictionarySetValue(all, k1, svc);
	CFDictionarySetValue(all, k2, v4);
	if (nseen != 0) {
		CFDictionarySetValue(all, k3, dn);
	}
	if (dry) {
		CFStringRef d = CFCopyDescription(all);
		char buf[4096] = "";

		if (d != NULL) {
			CFStringGetCString(d, buf, sizeof(buf), kCFStringEncodingUTF8);
			CFRelease(d);
		}
		printf("celld: would publish (MTU %d):\n%s\n", mtu, buf);
		fflush(stdout);
		ok = true;
	} else {
		CFMutableArrayRef gone = NULL;

		if (nseen == 0) {
			/* a previous publish may have left a DNS key behind: remove it in the same call */
			gone = CFArrayCreateMutable(NULL, 1, &kCFTypeArrayCallBacks);
			CFArrayAppendValue(gone, k3);
		}
		ok = SCDynamicStoreSetMultiple(store, all, gone, NULL) != 0;
		if (gone != NULL) {
			CFRelease(gone);
		}
		if (!ok) {
			say("configd refused the service: %s", SCErrorString(SCError()));
		}
	}
	CFRelease(all); CFRelease(svc); CFRelease(v4); CFRelease(dn); CFRelease(servers); CFRelease(a); CFRelease(router);
	CFRelease(iface); CFRelease(addrs);
	CFRelease(k1); CFRelease(k2); CFRelease(k3);
	return ok;
}

static void
withdraw(SCDynamicStoreRef store, bool dry)
{
	CFStringRef keys[3] = { key(NULL), key("IPv4"), key("DNS") };
	CFArrayRef gone = CFArrayCreate(NULL, (const void **)keys, 3, &kCFTypeArrayCallBacks);

	if (dry) {
		CFStringRef d = CFCopyDescription(gone);
		char buf[1024] = "";

		if (d != NULL) {
			CFStringGetCString(d, buf, sizeof(buf), kCFStringEncodingUTF8);
			CFRelease(d);
		}
		printf("celld: would remove:\n%s\n", buf);
		fflush(stdout);
	} else if (!SCDynamicStoreSetMultiple(store, NULL, gone, NULL)) {
		say("configd refused the removal: %s", SCErrorString(SCError()));
	}
	CFRelease(gone);
	for (int i = 0; i < 3; i++) {
		CFRelease(keys[i]);
	}
}

static void
show(SCDynamicStoreRef store, const char *k)
{
	CFStringRef s = str(k);
	CFPropertyListRef v = SCDynamicStoreCopyValue(store, s);
	char buf[2048] = "(none)";

	if (v != NULL) {
		CFStringRef d = CFCopyDescription(v);

		CFStringGetCString(d, buf, sizeof(buf), kCFStringEncodingUTF8);
		CFRelease(d);
		CFRelease(v);
	}
	printf("%s = %s\n", k, buf);
	CFRelease(s);
}

struct cell_state {
	bool has_up, has_data, has_ip, has_gateway, has_dns, has_mtu;
	int up, registered, bars, dbm, radio, data, mtu;
	char ip[64], gateway[64], dns[160];
};

static void
read_state(struct cell_state *c)
{
	memset(c, 0, sizeof(*c));
	c->up = read_int("kern.hakios.cellular_up", 0, &c->has_up);
	c->registered = read_int("kern.hakios.cellular_registered", 0, NULL);
	c->bars = read_int("kern.hakios.cellular_bars", 0, NULL);
	c->dbm = read_int("kern.hakios.cellular_dbm", 0, NULL);
	c->radio = read_int("kern.hakios.cellular_radio", 0, NULL);
	c->data = read_int("kern.hakios.cellular_data", 0, &c->has_data);
	c->mtu = read_int("kern.hakios.cellular_mtu", 0, &c->has_mtu);
	c->has_ip = read_string("kern.hakios.cellular_ip", c->ip, sizeof(c->ip));
	c->has_gateway = read_string("kern.hakios.cellular_gateway", c->gateway, sizeof(c->gateway));
	c->has_dns = read_string("kern.hakios.cellular_dns", c->dns, sizeof(c->dns));
}

int
main(int argc, char **argv)
{
	SCDynamicStoreRef store = NULL;
	bool diag = argc > 1 && strcmp(argv[1], "-d") == 0;
	bool fake = fake_path() != NULL;
	bool dry = env_on("SCION_CELLD_DRY");
	bool up = false;
	char last_ip[64] = "", last_gateway[64] = "", last_dns[160] = "";
	int last_mtu = -1;
	struct cell_state c;

	if (fake) {
		FILE *f = fopen(fake_path(), "r");

		if (f == NULL) {
			if (diag) {
				printf("celld: the fake state file cannot be read\n");
			} else {
				say("the fake state file cannot be read: nothing to do");
			}
			return 0;
		}
		fclose(f);
	} else if (!diag) {
		bool published = false;

		(void)read_int("kern.hakios.cellular_data", 0, &published);
		if (!published) {
			say("no modem in this boot (kern.hakios.cellular_* absent): nothing to do");
			return 0;
		}
		if (bootarg_value("troika_modem") <= 0) {
			say("no modem in this boot (troika_modem= absent): nothing to do");
			return 0;
		}
	}
	if (diag) {
		read_state(&c);
		if (c.has_up) {
			printf("kern.hakios.cellular_up = %d\n", c.up);
		} else {
			printf("kern.hakios.cellular_up = (none)\n");
		}
		printf("kern.hakios.cellular_registered = %d\n", c.registered);
		printf("kern.hakios.cellular_bars = %d\n", c.bars);
		printf("kern.hakios.cellular_dbm = %d\n", c.dbm);
		printf("kern.hakios.cellular_radio = %d\n", c.radio);
		if (c.has_data) {
			printf("kern.hakios.cellular_data = %d\n", c.data);
		} else {
			printf("kern.hakios.cellular_data = (none)\n");
		}
		if (c.has_mtu) {
			printf("kern.hakios.cellular_mtu = %d\n", c.mtu);
		} else {
			printf("kern.hakios.cellular_mtu = (none)\n");
		}
		if (c.has_ip && c.ip[0] != 0) {
			printf("kern.hakios.cellular_ip = %s\n", dry ? c.ip : (is_addr(c.ip) ? "(set; not shown)" : "(invalid)"));
		} else {
			printf("kern.hakios.cellular_ip = (empty)\n");
		}
		if (c.has_gateway && c.gateway[0] != 0) {
			printf("kern.hakios.cellular_gateway = %s\n",
			    dry ? c.gateway : (is_addr(c.gateway) ? "(set; not shown)" : "(invalid)"));
		} else {
			printf("kern.hakios.cellular_gateway = (empty)\n");
		}
		if (c.has_dns && c.dns[0] != 0) {
			printf("kern.hakios.cellular_dns = %s\n", dry ? c.dns : "(set; not shown)");
		} else {
			printf("kern.hakios.cellular_dns = (empty)\n");
		}
		if (!dry) {
			store = SCDynamicStoreCreate(NULL, CFSTR("celld"), NULL, NULL);
			if (store == NULL) {
				printf("configd: no session: %s\n", SCErrorString(SCError()));
				return 1;
			}
			show(store, "State:/Network/Global/IPv4");
			show(store, "State:/Network/Global/DNS");
			show(store, "State:/Network/Service/" SERVICE_ID "/IPv4");
			show(store, "State:/Network/Service/" SERVICE_ID "/DNS");
		} else {
			printf("celld: dry run, configd is not asked\n");
			if (c.data == 1 && is_addr(c.ip)) {
				int nservers = 0;

				(void)publish(NULL, c.ip, c.gateway, c.dns, c.mtu, true, &nservers);
			} else {
				printf("celld: would withdraw State:/Network/Service/" SERVICE_ID " and its IPv4 and DNS\n");
			}
		}
		return 0;
	}
	if (!dry) {
		store = SCDynamicStoreCreate(NULL, CFSTR("celld"), NULL, NULL);
		if (store == NULL) {
			say("no configd session: %s", SCErrorString(SCError()));
			return 1;
		}
	}
	read_state(&c);
	say("started: cellular_up=%d registered=%d bars=%d dbm=%d radio=%d cellular_data=%d mtu=%d", c.up, c.registered,
	    c.bars, c.dbm, c.radio, c.data, c.mtu);
	withdraw(store, dry);
	for (;;) {
		read_state(&c);
		if (c.data == 1 && is_addr(c.ip)) {
			bool changed = !up || strcmp(c.ip, last_ip) != 0 || strcmp(c.gateway, last_gateway) != 0 ||
			    strcmp(c.dns, last_dns) != 0 || c.mtu != last_mtu;

			if (changed) {
				int nservers = 0;

				if (publish(store, c.ip, c.gateway, c.dns, c.mtu, dry, &nservers)) {
					up = true;
					strlcpy(last_ip, c.ip, sizeof(last_ip));
					strlcpy(last_gateway, c.gateway, sizeof(last_gateway));
					strlcpy(last_dns, c.dns, sizeof(last_dns));
					last_mtu = c.mtu;
					say("pdp_ip0 published to configd as service " SERVICE_ID " (rank Last, %d DNS, MTU %d)",
					    nservers, c.mtu);
				}
			}
		} else if (up) {
			withdraw(store, dry);
			up = false;
			last_ip[0] = last_gateway[0] = last_dns[0] = 0;
			last_mtu = -1;
			say("the data context is gone: service withdrawn");
		}
		sleep(up ? 5 : 2);
	}
}
