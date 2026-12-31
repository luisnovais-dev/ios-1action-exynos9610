/* The gate and the probe of drivers/core/hakios.troika_pm.c, on the computer (tools/troika-pm-test.sh). */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t arg_level, arg_write, arg_snd, pmic_reads_made, maps_made, fvp_calls, attached;

#include "../drivers/core/hakios.troika_pm.c"

/* a made-up DVFS map (domain 2..4): only its ends matter to the gate */
static const uint32_t map_khz[] = { 1700000, 1000000, 300000 }, map_uv[] = { 1000000, 800000, 600000 };

bool
PE_parse_boot_argn(const char *name, void *out, int size)
{
	uint32_t v = !strcmp(name, "troika_pm") ? arg_level : !strcmp(name, "troika_pm_write") ? arg_write :
	    !strcmp(name, "troika_snd") ? arg_snd : 0;

	memcpy(out, &v, (size_t)size);
	return v != 0;
}
bool hakios_acpm_init(int (*s)(const char *, ...)) { (void)s; return true; }
uint32_t
hakios_acpm_dvfs_table(uint32_t index, uint32_t *khz, uint32_t *uv, uint32_t most, int (*s)(const char *, ...))
{
	(void)s;
	if (index < 2 || index > 4 || most < 3) {
		return 0;
	}
	memcpy(khz, map_khz, sizeof(map_khz));
	memcpy(uv, map_uv, sizeof(map_uv));
	return 3;
}
int hakios_acpm_pmic_read(uint32_t t, uint32_t r, uint8_t *v) { (void)t; (void)r; *v = 0; pmic_reads_made++; return 0; }
vm_offset_t ml_io_map(vm_offset_t pa, vm_size_t size) { (void)pa; (void)size; maps_made++; return 0; }
void loader_log_line(const char *line) { (void)line; }
void hakios_acpm_troika_fvp(void) { fvp_calls++; }
int hakios_acpm_fvp_attached(void) { return (int)attached; }

static int wrong, checked;

static void
expect(const char *what, int got, int want)
{
	checked++;
	if (got != want) {
		wrong++;
		printf("FAIL %s: %d, expected %d\n", what, got, want);
	}
}

static void
gate(const char *what, uint32_t channel, uint32_t w0, uint32_t w1, uint32_t w2, int want)
{
	uint32_t cmd[4] = { w0, w1, w2, 0 };

	expect(what, hakios_troika_pm_check(channel, cmd), want);
}

/* a PMIC write of `uv` to a register of the PMIC block (1) */
#define VOLT(uv)        (1u | (((uv) - 300000) / 6250) << 8)

int
main(void)
{
	for (arg_write = 0; arg_write <= 1; arg_write++) {
		int ok = arg_write ? 0 : EPERM;         /* allowed only with troika_pm_write=1 */

		gate("PMIC read", HAKIOS_ACPM_CH_PMIC, 0x11B, 0, 0, 0);
		gate("firmware STOP", HAKIOS_ACPM_CH_ACPM, 1u << 22, 0, 0, 0);
		gate("BUCK3 800 mV", HAKIOS_ACPM_CH_PMIC, 0x11D, VOLT(800000), 0, ok);
		gate("BUCK2 1000 mV", HAKIOS_ACPM_CH_PMIC, 0x11B, VOLT(1000000), 0, ok);
		gate("BUCK5 600 mV", HAKIOS_ACPM_CH_PMIC, 0x121, VOLT(600000), 0, ok);
		gate("DVFS set in the map", HAKIOS_ACPM_CH_DVFS, 2, 1000000, 0, ok);
		/* refused either way */
		gate("above the map", HAKIOS_ACPM_CH_PMIC, 0x11D, VOLT(1006250), 0, EPERM);
		gate("below the map", HAKIOS_ACPM_CH_PMIC, 0x11D, VOLT(593750), 0, EPERM);
		gate("another register", HAKIOS_ACPM_CH_PMIC, 0x11A, VOLT(800000), 0, EPERM);
		gate("another block", HAKIOS_ACPM_CH_PMIC, 0x01D, VOLT(800000), 0, EPERM);
		gate("update", HAKIOS_ACPM_CH_PMIC, 0x11D, 2, 0, EPERM);
		gate("DVFS set off the map", HAKIOS_ACPM_CH_DVFS, 2, 1800000, 0, EPERM);
		gate("DVFS set, another domain", HAKIOS_ACPM_CH_DVFS, 0, 1000000, 0, EPERM);
		gate("DVFS get", HAKIOS_ACPM_CH_DVFS, 2, 0, 1, EPERM);
		gate("plugin attach", HAKIOS_ACPM_CH_ACPM, 1u << 25 | 2u << 26, 0, 0, EPERM);
	}
	/* the fvp: attach only at level 4, DVFS GETs only once attached; no write gets looser for it */
	for (arg_level = 0; arg_level <= 4; arg_level++) {
		gate("attach by level", HAKIOS_ACPM_CH_ACPM, 1u << 25 | 2u << 26, 0, 0, arg_level == 4 ? 0 : EPERM);
	}
	gate("another plugin", HAKIOS_ACPM_CH_ACPM, 1u << 25 | 3u << 26, 0, 0, EPERM);
	attached = 1;
	arg_write = 0;
	gate("DVFS get, attached", HAKIOS_ACPM_CH_DVFS, 2, 0, 1, 0);
	gate("DVFS get, another domain", HAKIOS_ACPM_CH_DVFS, 9, 0, 1, EPERM);
	gate("DVFS set, attached, no write", HAKIOS_ACPM_CH_DVFS, 2, 1000000, 0, EPERM);
	gate("voltage, attached, no write", HAKIOS_ACPM_CH_PMIC, 0x11D, VOLT(800000), 0, EPERM);
	attached = 0;
	/* the audio rail LDO42 (register 0x63): updates only, only with both troika_pm_write=1 and troika_snd>=4 */
#define LDO42(value, mask) (2u | (value) << 8 | (mask) << 16)
	for (arg_snd = 0; arg_snd <= 5; arg_snd++) {
		for (arg_write = 0; arg_write <= 1; arg_write++) {
			int ok = arg_write && arg_snd >= 4 ? 0 : EPERM;

			gate("LDO42 on", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(0xc0, 0xc0), 0, ok);
			gate("LDO42 off", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(0, 0xc0), 0, ok);
			gate("LDO42 1.8 V", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(44, 0x3f), 0, ok);
			gate("LDO42 0.8 V", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(4, 0x3f), 0, ok);
			gate("LDO42 1.95 V", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(50, 0x3f), 0, ok);
			/* refused even with both arguments */
			gate("LDO42 below the range", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(3, 0x3f), 0, EPERM);
			gate("LDO42 above the range", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(51, 0x3f), 0, EPERM);
			gate("LDO42 half on", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(0x40, 0xc0), 0, EPERM);
			gate("LDO42 whole register", HAKIOS_ACPM_CH_PMIC, 0x163, LDO42(0xec, 0xff), 0, EPERM);
			gate("LDO42 plain write", HAKIOS_ACPM_CH_PMIC, 0x163, 1u | 0xecu << 8, 0, EPERM);
			gate("LDO43 on", HAKIOS_ACPM_CH_PMIC, 0x164, LDO42(0xc0, 0xc0), 0, EPERM);
		}
	}
	arg_snd = 0;
	arg_write = 0;
	/* what each level of the probe touches */
	static const uint32_t reads[] = { 0, 0, 5, 5, 5 }, maps[] = { 0, 0, 0, 2, 0 };

	for (arg_level = 0; arg_level <= 4; arg_level++) {
		pmic_reads_made = maps_made = fvp_calls = 0;
		hakios_troika_pm_start();
		expect("PMIC reads of the level", (int)pmic_reads_made, (int)reads[arg_level]);
		expect("CMUs mapped by the level", (int)maps_made, (int)maps[arg_level]);
		expect("fvp loads of the level", (int)fvp_calls, arg_level == 4);
	}
	printf("troika-pm-test: %d checked, %d wrong\n", checked, wrong);
	return wrong != 0;
}
