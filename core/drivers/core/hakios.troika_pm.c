/*
 * Power and clocks of the Motorola One Action (troika, Exynos 9610, PMIC S2MPU09): a probe that reads, and the gate
 * every ACPM request passes. docs/troika/ENERGIA.md says how to run it.
 *
 * troika_pm=1  passive: the APM's channel table and DVFS map (rates and voltages) read from its SRAM. Nothing is
 *              written: no doorbell, no queue drained, no interrupt cleared.
 * troika_pm=2  also PMIC register reads (ID and buck outputs) through ACPM's PMIC channel: a request is a write to the
 *              APM's queue and mailbox, no PMIC register is written.
 * troika_pm=3  also the two CPU clusters' PLL registers, read from the SoC's CMU.
 * troika_pm=4  levels 1 and 2, then Samsung's "fvp" plugin copied into the APM's SRAM and attached (hakios.exynos_acpm.c,
 *              docs/troika/FVP.md) and the three DVFS rates asked. No CMU read, no rate or voltage set.
 * Nothing without the boot-argument.
 *
 * troika_pm_write=1 (off by default; no code here writes by itself) lets another driver send: a buck voltage of
 * cpucl0/cpucl1/g3d inside both the device tree's regulator range and the domain's DVFS map, a DVFS rate that is in
 * the domain's map, or LDO42 (the audio chips' 1.8 V rail: 0x63) inside the device tree's 0.8-1.95 V range and only
 * switched on (never off). Everything else that would change a clock or a voltage is refused.
 *
 * Addresses are the ones in this phone's device tree (acpm_ipc, acpm, s2mpu09mfd regulators).
 */
#include <pexpert/pexpert.h>
#include <stdarg.h>
#include <kern/clock.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <sys/errno.h>
#include <sys/hakios.exynos_acpm.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
void hakios_troika_pm_start(void);
int hakios_troika_pm_check(uint32_t channel, const uint32_t cmd[4]);
extern void hakios_acpm_troika_fvp(void);
extern int hakios_acpm_fvp_attached(void);
#define FVP_ATTACH      (1u << 25 | 2u << 26)   /* the firmware's "attach plugin 2" */

#define LEVELS_MOST     32
#define BUCK_BASE_UV    300000          /* S2MPU09 buck output: assumed 300 mV + 6.25 mV a step (the A50's); */
#define BUCK_STEP_UV    6250            /* level 2 prints it next to the DVFS map's voltages to check it */

/* LDO42, the audio chips' rail: S2MPU09 L42CTRL, [7:6] 3 on, [5:0] 0.7 V + 25 mV a step */
#define L42CTRL         0x63
#define LDO42_ON        0xC0
#define LDO42_VSEL      0x3F
#define LDO42_MIN_VSEL  4               /* 0.8 V: the device tree's regulator-min-microvolt */
#define LDO42_MAX_VSEL  50              /* 1.95 V: its regulator-max-microvolt */

/* the DVFS domains looked at, with their buck's output register and the device tree's regulator-min/max-microvolt */
static const struct domain {
	uint32_t index;
	uint8_t out_reg;
	uint32_t min_uv, max_uv;
	const char *name;
} domains[] = {
	{ 2, 0x1D, 500000, 1300000, "cpucl0 (A53), BUCK3" },
	{ 3, 0x1B, 500000, 1300000, "cpucl1 (A73), BUCK2" },
	{ 4, 0x21, 500000, 1200000, "g3d (Mali), BUCK5" },
};
#define NDOMAINS        (sizeof(domains) / sizeof(domains[0]))

static int say(const char *format, ...) __printflike(1, 2);
static int
say(const char *format, ...)
{
	char line[400];
	va_list list;

	va_start(list, format);
	vsnprintf(line, sizeof(line), format, list);
	va_end(list);
	loader_log_line(line);
	return printf("%s", line);
}

static int quiet(const char *format, ...) __printflike(1, 2);
static int
quiet(__unused const char *format, ...)
{
	return 0;
}

/* 0: the request may be sent; else EPERM. Called by hakios_acpm_request() for every request. */
int
hakios_troika_pm_check(uint32_t channel, const uint32_t cmd[4])
{
	uint32_t allow = 0, khz[LEVELS_MOST], uv[LEVELS_MOST], n;

	if (channel == HAKIOS_ACPM_CH_PMIC && (cmd[1] & 0xff) == 0) {
		return 0;                       /* a register read */
	}
	if (channel == HAKIOS_ACPM_CH_ACPM && cmd[0] == (1u << 22)) {
		return 0;                       /* the firmware's STOP before power-off: no clock, no voltage */
	}
	if (channel == HAKIOS_ACPM_CH_ACPM && cmd[0] == FVP_ATTACH) {
		uint32_t level = 0;

		if (PE_parse_boot_argn("troika_pm", &level, sizeof(level)) && level == 4) {
			return 0;
		}
		goto refused;
	}
	/* a DVFS GET, only with the plugin attached: before that it leaves the APM dead */
	if (channel == HAKIOS_ACPM_CH_DVFS && cmd[2] == 1 && cmd[1] == 0 && cmd[0] >= 2 && cmd[0] <= 4 &&
	    hakios_acpm_fvp_attached()) {
		return 0;
	}
	if (!PE_parse_boot_argn("troika_pm_write", &allow, sizeof(allow)) || allow != 1) {
		goto refused;
	}
	for (uint32_t d = 0; d < NDOMAINS; d++) {
		const struct domain *dom = &domains[d];

		if (channel == HAKIOS_ACPM_CH_PMIC) {
			uint32_t type = cmd[0] >> 8 & 0xf, reg = cmd[0] & 0xff;
			uint32_t want = BUCK_BASE_UV + BUCK_STEP_UV * (cmd[1] >> 8 & 0xff), low = ~0u, high = 0;

			if (type != HAKIOS_ACPM_PMIC_PMIC || reg != dom->out_reg || (cmd[1] & 0xff) != 1) {
				continue;
			}
			n = hakios_acpm_dvfs_table(dom->index, khz, uv, LEVELS_MOST, quiet);
			for (uint32_t l = 0; l < n; l++) {
				low = uv[l] < low ? uv[l] : low;
				high = uv[l] > high ? uv[l] : high;
			}
			if (n != 0 && want >= low && want <= high && want >= dom->min_uv && want <= dom->max_uv) {
				return 0;
			}
		} else if (channel == HAKIOS_ACPM_CH_DVFS && cmd[0] == dom->index && cmd[2] == 0) {
			n = hakios_acpm_dvfs_table(dom->index, khz, uv, LEVELS_MOST, quiet);
			for (uint32_t l = 0; l < n; l++) {
				if (khz[l] == cmd[1]) {
					return 0;
				}
			}
		}
	}
	if (channel == HAKIOS_ACPM_CH_PMIC) {
		uint32_t type = cmd[0] >> 8 & 0xf, reg = cmd[0] & 0xff, fn = cmd[1] & 0xff;
		uint32_t val = cmd[1] >> 8 & 0xff, mask = cmd[1] >> 16 & 0xff;

		if (type == HAKIOS_ACPM_PMIC_PMIC && reg == L42CTRL && fn == 2) {
			if (mask == LDO42_VSEL && val >= LDO42_MIN_VSEL && val <= LDO42_MAX_VSEL) {
				return 0;
			}
			if (mask == LDO42_ON && val == LDO42_ON) {
				return 0;
			}
		}
	}
refused:
	say("troika_pm: refused: ACPM channel %u, words %#x %#x %#x\n", channel, cmd[0], cmd[1], cmd[2]);
	return EPERM;
}

static void
pmic_reads(void)
{
	/* register 0 of the top and PMIC blocks: an ID in Samsung's PMICs; the values are only printed */
	for (uint32_t type = HAKIOS_ACPM_PMIC_TOP; type <= HAKIOS_ACPM_PMIC_PMIC; type++) {
		uint8_t v = 0;
		int e = hakios_acpm_pmic_read(type, 0x00, &v);

		say("troika_pm: PMIC block %u register 0x00 = %#x (%d)\n", type, v, e);
	}
	for (uint32_t d = 0; d < NDOMAINS; d++) {
		uint8_t out = 0;
		int e = hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, domains[d].out_reg, &out);

		say("troika_pm: %s: OUT register %#x = %#x (%d), %u uV if 300 mV + 6.25 mV a step\n", domains[d].name,
		    domains[d].out_reg, out, e, BUCK_BASE_UV + BUCK_STEP_UV * (uint32_t)out);
	}
}

/* PLL_CON0 of a cluster's CMU (the Exynos 9610's: M [25:16], P [13:8], S [2:0], mux bit 4; a 26 MHz reference) */
static void
pll_read(const char *name, uint64_t cmu_pa, uint32_t offset)
{
	vm_offset_t cmu;
	uint32_t v, m, p, s;

	say("troika_pm: %s: reading CMU %#llx + %#x\n", name, cmu_pa, offset);
	cmu = ml_io_map(cmu_pa, 0x1000);
	if (cmu == 0) {
		say("troika_pm: %s: CMU not mapped\n", name);
		return;
	}
	v = *(volatile uint32_t *)(cmu + offset);
	m = v >> 16 & 0x3ff;
	p = v >> 8 & 0x3f;
	s = v & 7;
	say("troika_pm: %s: PLL_CON0 %#x (M %u P %u S %u: %u MHz; %s, the cluster on the %s)\n", name, v, m, p, s,
	    p ? (26 * m / p) >> s : 0, (v & (1u << 31)) ? "enabled" : "off", (v & (1u << 4)) ? "PLL" : "oscillator");
}

void
hakios_troika_pm_start(void)
{
	uint32_t level = 0, khz[LEVELS_MOST], uv[LEVELS_MOST];

	if (!PE_parse_boot_argn("troika_pm", &level, sizeof(level)) || level == 0) {
		return;
	}
	say("troika_pm: level %u (%s)\n", level, level == 4 ? "fvp attach; no rate or voltage set" : "reads only");
	if (!hakios_acpm_init(say)) {
		say("troika_pm: no ACPM\n");
		return;
	}
	for (uint32_t d = 0; d < NDOMAINS; d++) {
		uint32_t n = hakios_acpm_dvfs_table(domains[d].index, khz, uv, LEVELS_MOST, say);

		for (uint32_t l = 0; l < n; l++) {
			say("troika_pm: %s: level %u: %u kHz, %u uV\n", domains[d].name, l, khz[l], uv[l]);
		}
	}
	if (level >= 2) {
		pmic_reads();
	}
	if (level == 3) {
		pll_read("cpucl0 (A53)", 0x10900000ULL, 0x140);
		pll_read("cpucl1 (A73)", 0x10800000ULL, 0x120);
	}
	if (level == 4) {
		hakios_acpm_troika_fvp();
	}
	say("troika_pm: done\n");
}
