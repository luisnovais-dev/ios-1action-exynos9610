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
 * troika_gov= (needs troika_pm=4 troika_pm_write=1) scales the two CPU clusters through the APM's DVFS, never above the
 * rate the boot loader left (A53 1053000 kHz, A73 1456000 kHz), so never above the voltage that goes with it:
 *   1  a probe: each cluster one level down and back, the PLL read after each request; then nothing else
 *   2  the governor: the boot rate while any core is busy, down a level at a time when all are idle, lower when hot
 *      (75 degrees: a level a second; 80: the floor at once; no temperature read: the floor). Stops on a refused request.
 *
 * troika_pm_write=1 (off by default; no code here writes by itself) lets another driver send: a buck voltage of
 * cpucl0/cpucl1/g3d inside both the device tree's regulator range and the domain's DVFS map, or a DVFS rate that is in
 * the domain's map. Everything else that would change a clock or a voltage is refused.
 *
 * Addresses are the ones in this phone's device tree (acpm_ipc, acpm, s2mpu09mfd regulators).
 */
#include <pexpert/pexpert.h>
#include <stdarg.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <sys/errno.h>
#include <sys/hakios.exynos_acpm.h>
#include "hakios.thermal_provider.h"

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
extern bool ml_cpu_idle_time(int cpu_id, uint64_t *idle);
extern kern_return_t kernel_thread_start(thread_continue_t continuation, void *parameter, thread_t *new_thread);
extern void thread_deallocate(thread_t thread);
void hakios_troika_pm_start(void);
int hakios_troika_pm_check(uint32_t channel, const uint32_t cmd[4]);
extern void hakios_acpm_troika_fvp(void);
extern int hakios_acpm_fvp_attached(void);
#define FVP_ATTACH      (1u << 25 | 2u << 26)   /* the firmware's "attach plugin 2" */

#define LEVELS_MOST     32
#define BUCK_BASE_UV    300000          /* S2MPU09 buck output: assumed 300 mV + 6.25 mV a step (the A50's); */
#define BUCK_STEP_UV    6250            /* level 2 prints it next to the DVFS map's voltages to check it */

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

/* the rate a cluster's PLL is set to, in kHz; 0: not mapped */
static uint32_t
pll_khz(unsigned cluster)
{
	static vm_offset_t cmu[2];
	uint32_t v, p;

	if (cmu[cluster] == 0) {
		cmu[cluster] = ml_io_map(cluster ? 0x10800000ULL : 0x10900000ULL, 0x1000);
		if (cmu[cluster] == 0) {
			return 0;
		}
	}
	v = *(volatile uint32_t *)(cmu[cluster] + (cluster ? 0x120 : 0x140));
	p = v >> 8 & 0x3f;
	return p ? (uint32_t)(26000ull * (v >> 16 & 0x3ff) / p) >> (v & 7) : 0;
}

#define GOV_CPUS        8
#define GOV_MS          100
#define GOV_DOWN        10              /* quiet windows before a level down */

static struct cluster {
	uint32_t index, top, floor;     /* top: the boot loader's rate, never passed */
	uint32_t khz[LEVELS_MOST];      /* the levels from top to floor, fastest first */
	uint32_t n, at;
} clusters[2] = {
	{ .index = 2, .top = 1053000, .floor = 702000 },
	{ .index = 3, .top = 1456000, .floor = 936000 },
};

static bool
gov_set(struct cluster *c, uint32_t at)
{
	int error;

	if (at == c->at) {
		return true;
	}
	error = hakios_acpm_dvfs_set(c->index, c->khz[at]);
	if (error != 0) {
		say("troika_gov: domain %u to %u kHz refused or failed (%d)\n", c->index, c->khz[at], error);
		return false;
	}
	c->at = at;
	return true;
}

/* the busiest core's share of the window it was not idle, in percent */
static unsigned
gov_load(uint64_t window)
{
	static uint64_t last[GOV_CPUS];
	unsigned most = 0;

	for (int i = 0; i < GOV_CPUS; i++) {
		uint64_t idle = 0, slept;
		unsigned load;

		if (!ml_cpu_idle_time(i, &idle) || idle == 0) {
			continue;       /* not a core of the kernel's, or never idle yet */
		}
		slept = idle - last[i];
		last[i] = idle;
		load = slept >= window ? 0 : (unsigned)(100 - slept * 100 / window);
		most = load > most ? load : most;
	}
	return most;
}

static void
gov_thread(void *parameter, __unused wait_result_t result)
{
	uint32_t mode = (uint32_t)(uintptr_t)parameter, uv[LEVELS_MOST], khz[LEVELS_MOST];
	unsigned quiet_windows = 0, ticks = 0, cap = 0, changes = 0;
	uint64_t before, now;

	delay_for_interval(5, NSEC_PER_SEC);
	for (unsigned k = 0; k < 2; k++) {
		struct cluster *c = &clusters[k];
		uint32_t n = hakios_acpm_dvfs_table(c->index, khz, uv, LEVELS_MOST, quiet);

		c->n = c->at = 0;
		for (uint32_t l = 0; l < n; l++) {
			if (khz[l] <= c->top && khz[l] >= c->floor) {
				c->khz[c->n++] = khz[l];
			}
		}
		if (c->n < 2 || c->khz[0] != c->top || pll_khz(k) + 20000 < c->top || pll_khz(k) > c->top + 20000) {
			say("troika_gov: domain %u: %u levels, PLL %u kHz, not the boot rate %u kHz expected: nothing done\n",
			    c->index, c->n, pll_khz(k), c->top);
			return;
		}
	}
	if (mode == 1) {
		for (unsigned k = 0; k < 2; k++) {
			struct cluster *c = &clusters[k];

			for (unsigned step = 0; step < 2; step++) {
				uint32_t at = step == 0 ? 1 : 0;

				if (!gov_set(c, at)) {
					return;
				}
				delay_for_interval(100, NSEC_PER_MSEC);
				say("troika_gov: probe: domain %u asked %u kHz, PLL %u kHz\n", c->index, c->khz[at], pll_khz(k));
			}
		}
		say("troika_gov: probe done\n");
		return;
	}
	say("troika_gov: A53 %u-%u kHz, A73 %u-%u kHz\n", clusters[0].khz[clusters[0].n - 1], clusters[0].khz[0],
	    clusters[1].khz[clusters[1].n - 1], clusters[1].khz[0]);
	before = mach_absolute_time();
	(void)gov_load(1);
	for (;;) {
		uint64_t window;
		unsigned load, most;
		int heat;

		delay_for_interval(GOV_MS, NSEC_PER_MSEC);
		now = mach_absolute_time();
		window = now - before;
		before = now;
		load = gov_load(window);
		heat = hakios_thermal_max_mc();
		most = clusters[0].n > clusters[1].n ? clusters[0].n : clusters[1].n;
		if (heat == HAKIOS_THERMAL_NOT_READ_MC || heat >= 80000) {
			cap = most;
		} else if (++ticks % (1000 / GOV_MS) == 0) {
			if (heat >= 75000 && cap < most) {
				cap++;
			} else if (heat < 70000 && cap > 0) {
				cap--;
			}
		}
		quiet_windows = load < 30 ? quiet_windows + 1 : 0;
		for (unsigned k = 0; k < 2; k++) {
			struct cluster *c = &clusters[k];
			uint32_t at = c->at;

			if (load >= 60) {
				at = 0;
			} else if (quiet_windows >= GOV_DOWN && at + 1 < c->n) {
				at++;
			}
			at = at < cap ? cap : at;
			at = at >= c->n ? c->n - 1 : at;
			if (at != c->at) {
				if (!gov_set(c, at)) {
					return;
				}
				if (++changes <= 8) {
					say("troika_gov: domain %u asked %u kHz, PLL %u kHz (load %u%%, %d mC)\n", c->index,
					    c->khz[at], pll_khz(k), load, heat);
				}
			}
		}
		if (quiet_windows >= GOV_DOWN) {
			quiet_windows = 0;
		}
		if (ticks % (10000 / GOV_MS) == 0) {
			say("troika_gov: A53 %u kHz, A73 %u kHz, load %u%%, %d mC, cap %u, %u changes\n",
			    clusters[0].khz[clusters[0].at], clusters[1].khz[clusters[1].at], load, heat, cap, changes);
		}
	}
}

static void
gov_start(void)
{
	uint32_t mode = 0;
	thread_t thread;

	if (!PE_parse_boot_argn("troika_gov", &mode, sizeof(mode)) || mode == 0) {
		return;
	}
	if (!hakios_acpm_fvp_attached()) {
		say("troika_gov: needs troika_pm=4 with the plugin attached: nothing done\n");
		return;
	}
	if (kernel_thread_start(gov_thread, (void *)(uintptr_t)mode, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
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
		gov_start();
	}
	say("troika_pm: done\n");
}
