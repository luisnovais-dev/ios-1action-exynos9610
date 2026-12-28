/* The write guard of drivers/storage/hakios.ufs.c (bsd/sys/hakios.ufs_guard.h), on the computer. */
#include <stddef.h>
#include <stdio.h>
#include "sys/hakios.ufs_guard.h"

static int wrong, checked;

static void
check(const char *name, bool may)
{
	bool got = ufs_name_write_refusal(name) == NULL;

	checked++;
	if (got != may) {
		wrong++;
		printf("FAIL %s: %s, expected %s\n", name, got ? "writable" : "refused", may ? "writable" : "refused");
	}
}

int
main(void)
{
	/* the troika's partitions (docs/troika/) but the ones released: none may be written */
	static const char *const never[] = {
		"persist", "persist2", "efs", "efsbk", "modem_a", "modem_b", "bootloader_a", "bootloader_b", "utags",
		"utagsBackup", "proinfo", "proinfo_backup", "cid", "hw", "sp", "boot_a", "boot_b", "system_a",
		"system_b", "vendor_a", "vbmeta_a", "vbmeta_b", "dtbo_a", "dtbo_b", "keystorage_a", "keystorage_b",
		"ldfw_a", "ldfw_b", "logo_a", "logo_b", "oem_a", "oem_b", "carrier", "slotinfo", "kpan", "frp", "misc",
		"metadata", "logs", "fat", "pit", "fwbl1",
		/* other spellings, the Samsung names */
		"PERSIST", "Utags", "EFS", "SEC_EFS", "my_efs", "BOOT", "RECOVERY", "PARAM", "RADIO",
		/* near the released names, but not them */
		"", "userdata_a", "userdata_b", "userdata2", "userdat", "Userdata", "darwin2", "unit0", "unit1", "CACHE",
	};

	for (unsigned i = 0; i < sizeof(never) / sizeof(never[0]); i++) {
		check(never[i], false);
	}
	check("userdata", true);
	check("USERDATA", true);
	check("darwin", true);
	/* a protected name on the released list by mistake is still refused: none is there now */
	for (unsigned i = 0; i < sizeof(ufs_write_allowed) / sizeof(ufs_write_allowed[0]); i++) {
		checked++;
		if (ufs_name_is_protected(ufs_write_allowed[i])) {
			wrong++;
			printf("FAIL %s is both released and protected\n", ufs_write_allowed[i]);
		}
	}
	printf("ufs-guard-test: %d checked, %d wrong\n", checked, wrong);
	return wrong != 0;
}
