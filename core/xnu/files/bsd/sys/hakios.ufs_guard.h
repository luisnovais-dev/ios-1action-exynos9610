/*
 * Which partitions of the phone's storage may take writes, by their GPT name (drivers/storage/hakios.ufs.c). No
 * kernel headers: tools/ufs-guard-test.c compiles this on the computer.
 *
 * A partition is written only if it is on ufs_write_allowed. ufs_never_written is checked first, so that a name
 * added to the list by mistake still cannot reach calibration, identity or boot partitions.
 */
#ifndef _HAKIOS_UFS_GUARD_H_
#define _HAKIOS_UFS_GUARD_H_

#include <stdbool.h>

/*
 * The only names that take writes, compared exactly (case and all, no slot suffix):
 *   userdata   Motorola One Action, Galaxy A50: /private/var
 *   USERDATA   Galaxy S9: /private/var
 *   darwin     POCO X5 Pro: the port's own partition
 * The system volume (system_b) and XNU (boot) are written from the computer (installer/), never by the kernel.
 */
static const char *const ufs_write_allowed[] = { "userdata", "USERDATA", "darwin" };

/* Compared without case; a slot suffix (_a, _b) does not make a name another. */
static const char *const ufs_never_written[] = {
	/* Motorola One Action: calibration, identity, the boot chain */
	"persist", "persist2", "efs", "efsbk", "modem", "bootloader", "utags", "utagsBackup", "proinfo",
	"proinfo_backup", "cid", "hw", "sp", "keystorage", "ldfw", "kpan", "carrier", "slotinfo", "logo", "oem",
	/* Samsung */
	"EFS", "SEC_EFS", "CPEFS", "BOOT", "RECOVERY", "PARAM", "UP_PARAM", "BOTA0", "BOTA1", "BOTA2", "RADIO",
	"CP_DEBUG", "PERSISTENT", "STEADY", "KEYSTORAGE", "KEYREFUGE", "DNT", "NAD_REFER", "DQMDBG", "VBMETA",
	"DTBO", "DTB", "OMR", "HIDDEN",
	/* Qualcomm */
	"modemst1", "modemst2", "fsg", "fsc", "xbl", "xbl_config", "abl", "aop", "tz", "hyp", "devcfg", "keymaster",
	"cmnlib", "cmnlib64", "qupfw", "uefisecapp", "imagefv", "shrm", "cpucp", "vendor_boot", "init_boot",
	"vbmeta_system", "frp", "devinfo", "secdata", "logdump",
};

static inline char
ufs_lower(char c)
{
	return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

/* name is ref, or ref_a, or ref_b; without case */
static inline bool
ufs_name_is(const char *name, const char *ref)
{
	for (; *ref != 0; name++, ref++) {
		if (ufs_lower(*name) != ufs_lower(*ref)) {
			return false;
		}
	}
	return name[0] == 0 || (name[0] == '_' && (name[1] == 'a' || name[1] == 'b') && name[2] == 0);
}

/* a name that must never be written, whatever else is said of it (any with "efs" in it too) */
static inline bool
ufs_name_is_protected(const char *name)
{
	for (unsigned i = 0; i < sizeof(ufs_never_written) / sizeof(ufs_never_written[0]); i++) {
		if (ufs_name_is(name, ufs_never_written[i])) {
			return true;
		}
	}
	for (const char *c = name; c[0] != 0; c++) {
		if (ufs_lower(c[0]) == 'e' && ufs_lower(c[1]) == 'f' && ufs_lower(c[2]) == 's') {
			return true;
		}
	}
	return false;
}

/* why the partition of this name may not take writes; NULL: by its name it may */
static inline const char *
ufs_name_write_refusal(const char *name)
{
	if (ufs_name_is_protected(name)) {
		return "it is one that is never written";
	}
	for (unsigned i = 0; i < sizeof(ufs_write_allowed) / sizeof(ufs_write_allowed[0]); i++) {
		const char *a = ufs_write_allowed[i], *n = name;

		for (; *a != 0 && *a == *n; a++, n++) {
		}
		if (*a == 0 && *n == 0) {
			return (const char *)0;
		}
	}
	return "it is not one of the partitions released for writing (userdata, darwin)";
}

#endif
