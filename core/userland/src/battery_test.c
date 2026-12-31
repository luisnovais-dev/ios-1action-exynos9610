/*
 * The battery as Darwin sees it: the kernel's power source (the IOPMPowerSource that powerd reads,
 * drivers/power/hakios.battery.cpp) and what powerd has made of it (the power sources list that
 * the status bar, the lock screen and Settings get through IOPS), side by side with the kernel's
 * own numbers (kern.hakios.battery_*).
 *
 *   battery_test            once
 *   battery_test N S        N times, S seconds apart
 *   battery_test open URL   have SpringBoard open a URL, such as prefs:root=BATTERY_USAGE (Settings >
 *                           Battery): for screenshots of a page that is hard to reach by touches alone
 *                           (needs the entitlement in battery_test.entitlements, which build.sh signs in)
 *   battery_test powerlog   what Darwin's power log (aggregated, CurrentPowerlog.PLSQL) has collected: every
 *                           table with rows, how many and over what time; one row of each of the accounting
 *                           tables Settings > Battery reads (the energy per application comes from them)
 *   battery_test storage    the volumes Settings > General > iPhone Storage adds up, as statfs sees them,
 *                           and the largest applications and data containers by allocated bytes, so the
 *                           page can be checked against the disk instead of believed
 */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <glob.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <errno.h>
#include <fts.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>

/* IOKit's IOPowerSources.h and IOPSKeys.h, which the SDK leaves out */
extern CFTypeRef IOPSCopyPowerSourcesInfo(void);
extern CFArrayRef IOPSCopyPowerSourcesList(CFTypeRef blob);
extern CFDictionaryRef IOPSGetPowerSourceDescription(CFTypeRef blob, CFTypeRef ps);
extern CFStringRef IOPSGetProvidingPowerSourceType(CFTypeRef snapshot);
extern CFDictionaryRef IOPSCopyExternalPowerAdapterDetails(void);
extern double IOPSGetTimeRemainingEstimate(void);
extern int IOPSGetPercentRemaining(int *percent, bool *charging, bool *full);

/* a value in short: a number, yes or no, a string, or a dictionary of them in braces */
static void
put(char *line, size_t size, CFTypeRef value)
{
	size_t used = strlen(line);
	char text[256] = "";

	if (value == NULL) {
		snprintf(line + used, size - used, "-");
	} else if (CFGetTypeID(value) == CFBooleanGetTypeID()) {
		snprintf(line + used, size - used, "%s", CFBooleanGetValue(value) ? "yes" : "no");
	} else if (CFGetTypeID(value) == CFNumberGetTypeID()) {
		long long n = 0;

		CFNumberGetValue(value, kCFNumberLongLongType, &n);
		snprintf(line + used, size - used, "%lld", n);
	} else if (CFGetTypeID(value) == CFStringGetTypeID()) {
		CFStringGetCString(value, text, sizeof(text), kCFStringEncodingUTF8);
		snprintf(line + used, size - used, "\"%s\"", text);
	} else if (CFGetTypeID(value) == CFDictionaryGetTypeID()) {
		CFIndex count = CFDictionaryGetCount(value);
		const void **keys = calloc(count + 1, sizeof(void *)), **values = calloc(count + 1, sizeof(void *));

		CFDictionaryGetKeysAndValues(value, keys, values);
		snprintf(line + used, size - used, "{");
		for (CFIndex i = 0; i < count; i++) {
			used = strlen(line);
			text[0] = 0;
			if (CFGetTypeID(keys[i]) == CFStringGetTypeID()) {
				CFStringGetCString(keys[i], text, sizeof(text), kCFStringEncodingUTF8);
			}
			snprintf(line + used, size - used, "%s%s=", i ? ", " : "", text);
			put(line, size, values[i]);
		}
		used = strlen(line);
		snprintf(line + used, size - used, "}");
		free(keys);
		free(values);
	} else {
		snprintf(line + used, size - used, "(something else)");
	}
}

static void
show(const char *what, CFTypeRef object)
{
	static char line[16384];

	if (object == NULL) {
		printf("%s: none\n", what);
		return;
	}
	line[0] = 0;
	put(line, sizeof(line), object);
	printf("%s: %s\n", what, line);
}

static int
kernel(const char *name)
{
	int value = -1;
	size_t size = sizeof(value);

	sysctlbyname(name, &value, &size, NULL, 0);
	return value;
}

static void
once(void)
{
	io_service_t service = IOServiceGetMatchingService(0, IOServiceMatching("IOPMPowerSource"));
	CFTypeRef blob = IOPSCopyPowerSourcesInfo();
	CFArrayRef list = blob ? IOPSCopyPowerSourcesList(blob) : NULL;
	CFDictionaryRef adapter = IOPSCopyExternalPowerAdapterDetails();
	int percent = -1;
	bool charging = false, full = false;
	int got = IOPSGetPercentRemaining(&percent, &charging, &full);

	printf("battery_test: the kernel says %d%%, %d mV, %d mA, %d C, battery %d, charger %d, charging %d, from the DSP %d\n",
	    kernel("kern.hakios.battery_soc"), kernel("kern.hakios.battery_voltage_mv"), kernel("kern.hakios.battery_current_ma"),
	    kernel("kern.hakios.battery_temperature_c"), kernel("kern.hakios.battery_present"),
	    kernel("kern.hakios.battery_charger_present"), kernel("kern.hakios.battery_charging"),
	    kernel("kern.hakios.battery_from_dsp"));
	printf("battery_test: the kernel says full %d uAh, designed %d uAh, %d cycles (0 is not known)\n",
	    kernel("kern.hakios.battery_full_uah"), kernel("kern.hakios.battery_design_uah"),
	    kernel("kern.hakios.battery_cycles"));
	if (service != 0) {
		CFMutableDictionaryRef properties = NULL;
		io_name_t name = "";

		IORegistryEntryGetName(service, name);
		if (IORegistryEntryCreateCFProperties(service, &properties, kCFAllocatorDefault, 0) == KERN_SUCCESS) {
			printf("battery_test: the power source in the kernel is %s\n", name);
			show("battery_test: its properties", properties);
			CFRelease(properties);
		}
		IOObjectRelease(service);
	} else {
		printf("battery_test: there is no IOPMPowerSource in the kernel\n");
	}
	printf("battery_test: IOPSGetPercentRemaining: %d (%#x), %d%%, charging %d, full %d; time remaining %.0f s\n", got, got,
	    percent, charging, full, IOPSGetTimeRemainingEstimate());
	if (blob != NULL) {
		show("battery_test: powered by", IOPSGetProvidingPowerSourceType(blob));
	}
	for (CFIndex i = 0; list != NULL && i < CFArrayGetCount(list); i++) {
		show("battery_test: power source", IOPSGetPowerSourceDescription(blob, CFArrayGetValueAtIndex(list, i)));
	}
	if (list == NULL || CFArrayGetCount(list) == 0) {
		printf("battery_test: powerd lists no power source\n");
	}
	show("battery_test: the power adapter", adapter);
	if (adapter != NULL) CFRelease(adapter);
	if (list != NULL) CFRelease(list);
	if (blob != NULL) CFRelease(blob);
	fflush(stdout);
}

/* SpringBoardServices' way of opening a URL, as a program with the entitlement may */
static int
open_url(const char *text)
{
	void *sbs = dlopen("/System/Library/PrivateFrameworks/SpringBoardServices.framework/SpringBoardServices", RTLD_NOW);
	int (*open)(CFURLRef, Boolean) = sbs ? (int (*)(CFURLRef, Boolean))dlsym(sbs, "SBSOpenSensitiveURLAndUnlock") : NULL;
	CFURLRef url = CFURLCreateWithBytes(NULL, (const UInt8 *)text, (CFIndex)strlen(text), kCFStringEncodingUTF8, NULL);
	int result;

	if (open == NULL || url == NULL) {
		printf("battery_test: cannot open %s: %s\n", text, open == NULL ? "no SBSOpenSensitiveURLAndUnlock" : "not a URL");
		return 1;
	}
	result = open(url, true);
	printf("battery_test: SpringBoard was asked to open %s: %s\n", text, result ? "it does" : "it REFUSES");
	CFRelease(url);
	return result ? 0 : 1;
}

/* the power log's database, read only (aggregated keeps writing it) */
static int
powerlog(void)
{
	glob_t found;
	sqlite3 *db;
	sqlite3_stmt *tables;

	if (glob("/private/var/containers/Shared/SystemGroup/*/Library/BatteryLife/CurrentPowerlog.PLSQL", 0, NULL, &found) != 0 ||
	    found.gl_pathc == 0) {
		printf("battery_test: no power log database (is aggregated running?)\n");
		return 1;
	}
	printf("battery_test: the power log: %s\n", found.gl_pathv[0]);
	if (sqlite3_open_v2(found.gl_pathv[0], &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
		printf("battery_test: cannot open it: %s\n", sqlite3_errmsg(db));
		return 1;
	}
	sqlite3_busy_timeout(db, 2000);
	if (sqlite3_prepare_v2(db, "SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY name", -1, &tables, NULL) != SQLITE_OK) {
		printf("battery_test: cannot list its tables: %s\n", sqlite3_errmsg(db));
		return 1;
	}
	while (sqlite3_step(tables) == SQLITE_ROW) {
		const char *name = (const char *)sqlite3_column_text(tables, 0);
		char query[512];
		sqlite3_stmt *count;
		long rows = 0;
		double first = 0, last = 0;

		snprintf(query, sizeof(query), "SELECT COUNT(*), MIN(timestamp), MAX(timestamp) FROM \"%s\"", name);
		if (sqlite3_prepare_v2(db, query, -1, &count, NULL) != SQLITE_OK) {
			snprintf(query, sizeof(query), "SELECT COUNT(*), 0, 0 FROM \"%s\"", name);
			if (sqlite3_prepare_v2(db, query, -1, &count, NULL) != SQLITE_OK) {
				continue;
			}
		}
		if (sqlite3_step(count) == SQLITE_ROW) {
			rows = sqlite3_column_int64(count, 0);
			first = sqlite3_column_double(count, 1);
			last = sqlite3_column_double(count, 2);
		}
		sqlite3_finalize(count);
		if (rows == 0) {
			continue;
		}
		printf("battery_test: powerlog %-70s %6ld rows, %.0f s from the first to the last\n", name, rows, last - first);
		if (strncmp(name, "PLAccountingOperator", 20) == 0 || strncmp(name, "PLBatteryAgent_EventBackward_Battery", 36) == 0) {
			sqlite3_stmt *row;

			snprintf(query, sizeof(query), "SELECT * FROM \"%s\" ORDER BY ID DESC LIMIT 1", name);
			if (sqlite3_prepare_v2(db, query, -1, &row, NULL) == SQLITE_OK) {
				if (sqlite3_step(row) == SQLITE_ROW) {
					char line[1024] = "";

					for (int c = 0; c < sqlite3_column_count(row) && strlen(line) < sizeof(line) - 80; c++) {
						const unsigned char *v = sqlite3_column_text(row, c);

						snprintf(line + strlen(line), sizeof(line) - strlen(line), " %s=%.40s", sqlite3_column_name(row, c),
						    v ? (const char *)v : "-");
					}
					printf("battery_test: powerlog   the last row:%s\n", line);
				}
				sqlite3_finalize(row);
			}
		}
	}
	sqlite3_finalize(tables);
	sqlite3_close(db);
	globfree(&found);
	return 0;
}

/* ---- storage: the volumes and the largest applications, read only ---- */

struct sized {
	char name[256];
	unsigned long long bytes;       /* allocated, st_blocks * 512 */
	unsigned long long files;
};

static int
by_size(const void *a, const void *b)
{
	unsigned long long x = ((const struct sized *)a)->bytes, y = ((const struct sized *)b)->bytes;

	return x < y ? 1 : x > y ? -1 : 0;
}

/* allocated bytes under a directory, without following links out of it */
static void
tree_size(const char *path, unsigned long long *bytes, unsigned long long *files)
{
	char *paths[] = { (char *)path, NULL };
	FTS *fts = fts_open(paths, FTS_PHYSICAL | FTS_NOCHDIR, NULL);
	FTSENT *entry;

	*bytes = 0;
	*files = 0;
	if (fts == NULL) {
		return;
	}
	while ((entry = fts_read(fts)) != NULL) {
		if (entry->fts_info == FTS_F || entry->fts_info == FTS_SL) {
			*bytes += (unsigned long long)entry->fts_statp->st_blocks * 512;
			(*files)++;
		}
	}
	fts_close(fts);
}

/* the bundle id a data container belongs to, from its metadata; the directory name when unreadable */
static void
container_name(const char *dir, char *name, size_t size)
{
	char path[1024];
	FILE *file;
	long length;
	void *data;
	CFDataRef blob;
	CFPropertyListRef plist;

	snprintf(name, size, "%s", strrchr(dir, '/') ? strrchr(dir, '/') + 1 : dir);
	snprintf(path, sizeof(path), "%s/.com.apple.mobile_container_manager.metadata.plist", dir);
	if ((file = fopen(path, "rb")) == NULL) {
		return;
	}
	fseek(file, 0, SEEK_END);
	length = ftell(file);
	fseek(file, 0, SEEK_SET);
	if (length <= 0 || length > 1048576 || (data = malloc((size_t)length)) == NULL) {
		fclose(file);
		return;
	}
	if (fread(data, 1, (size_t)length, file) != (size_t)length) {
		free(data);
		fclose(file);
		return;
	}
	fclose(file);
	blob = CFDataCreate(NULL, data, length);
	free(data);
	plist = blob ? CFPropertyListCreateWithData(NULL, blob, kCFPropertyListImmutable, NULL, NULL) : NULL;
	if (blob != NULL) {
		CFRelease(blob);
	}
	if (plist != NULL && CFGetTypeID(plist) == CFDictionaryGetTypeID()) {
		CFTypeRef identifier = CFDictionaryGetValue(plist, CFSTR("MCMMetadataIdentifier"));

		if (identifier != NULL && CFGetTypeID(identifier) == CFStringGetTypeID()) {
			CFStringGetCString(identifier, name, (CFIndex)size, kCFStringEncodingUTF8);
		}
	}
	if (plist != NULL) {
		CFRelease(plist);
	}
}

/* every child of a directory, sized, the largest first; suffix keeps only names ending in it */
static void
largest(const char *what, const char *dir, const char *suffix, int containers)
{
	DIR *opened = opendir(dir);
	struct dirent *entry;
	struct sized *list = NULL;
	size_t count = 0, room = 0;

	if (opened == NULL) {
		printf("battery_test: storage: %s: %s cannot be read (%s)\n", what, dir, strerror(errno));
		return;
	}
	while ((entry = readdir(opened)) != NULL) {
		char path[1024];
		struct stat st;
		size_t length = strlen(entry->d_name), suffix_length = suffix ? strlen(suffix) : 0;

		if (entry->d_name[0] == '.' ||
		    (suffix && (length < suffix_length || strcmp(entry->d_name + length - suffix_length, suffix) != 0))) {
			continue;
		}
		snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);
		if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
			continue;
		}
		if (count == room) {
			room = room ? room * 2 : 64;
			list = realloc(list, room * sizeof(*list));
			if (list == NULL) {
				closedir(opened);
				return;
			}
		}
		if (containers) {
			container_name(path, list[count].name, sizeof(list[count].name));
		} else {
			snprintf(list[count].name, sizeof(list[count].name), "%s", entry->d_name);
		}
		tree_size(path, &list[count].bytes, &list[count].files);
		count++;
	}
	closedir(opened);
	qsort(list, count, sizeof(*list), by_size);
	printf("battery_test: storage: %s: %zu under %s, allocated bytes, largest first\n", what, count, dir);
	for (size_t i = 0; i < count && i < 20; i++) {
		printf("battery_test: storage:   %12llu  %6llu files  %s\n", list[i].bytes, list[i].files, list[i].name);
	}
	free(list);
}

static int
storage(void)
{
	static const char *volumes[] = { "/", "/private/var", "/Applications", "/private/var/mobile", NULL };

	for (int i = 0; volumes[i] != NULL; i++) {
		struct statfs fs;

		if (statfs(volumes[i], &fs) != 0) {
			printf("battery_test: storage: %s: statfs failed (%s)\n", volumes[i], strerror(errno));
			continue;
		}
		printf("battery_test: storage: %s on %s (%s): %llu total, %llu free, %llu available to unprivileged, "
		    "%llu files, %llu free files, block %u\n", volumes[i], fs.f_mntonname, fs.f_fstypename,
		    (unsigned long long)fs.f_blocks * fs.f_bsize,
		    (unsigned long long)fs.f_bfree * fs.f_bsize,
		    (unsigned long long)fs.f_bavail * fs.f_bsize,
		    (unsigned long long)fs.f_files, (unsigned long long)fs.f_ffree, fs.f_bsize);
	}
	largest("applications", "/Applications", ".app", 0);
	largest("data containers", "/private/var/mobile/Containers/Data/Application", NULL, 1);
	largest("shared containers", "/private/var/containers/Shared/SystemGroup", NULL, 1);
	fflush(stdout);
	return 0;
}

int
main(int argc, char **argv)
{
	if (argc > 2 && strcmp(argv[1], "open") == 0) {
		return open_url(argv[2]);
	}
	if (argc > 1 && strcmp(argv[1], "powerlog") == 0) {
		return powerlog();
	}
	if (argc > 1 && strcmp(argv[1], "storage") == 0) {
		return storage();
	}
	int times = argc > 1 ? atoi(argv[1]) : 1;
	int seconds = argc > 2 ? atoi(argv[2]) : 10;

	for (int i = 0; i < times; i++) {
		if (i > 0) sleep(seconds);
		once();
	}
	return 0;
}
