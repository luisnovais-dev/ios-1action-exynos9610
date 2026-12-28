/*
 * The CPU clocks of the Motorola One Action (troika, Exynos 9610: cpucl0 four A53, cpucl1 four A73), and a meter of
 * what the cores really do. The boot loader leaves the A53s at 1053 MHz and the A73s at 1456 MHz and nothing changes
 * them. docs/troika/CPU.md says how to run it.
 *
 * troika_cpu=1  meter only, nothing written: every troika_cpu_ms (5000) one line with each core's clock as measured on
 *               it (a chain of additions, one a cycle on both cores), the share of the time it was not idle, the two
 *               PLLs and the hottest sensor.
 * troika_cpu=2  also raises the two clusters once, to troika_cpu_big= (1768; or 1898) and troika_cpu_lit= (1456; or
 *               1326) MHz. Needs troika_pm_write=1 (the supply goes up first, through the gate of hakios.troika_pm.c).
 *               At troika_cpu_temp= degrees (75) both go back to what the boot loader left, and up again 8 degrees
 *               under it, not sooner than 10 s later. No temperature read: the boot clocks.
 *
 * How a rate is set (the APM's DVFS plugin, without Linux's set-up, answers a SET and changes nothing): as cpu9610= does
 * on the Galaxy A50 (hakios.exynos_acpm.c, the same SoC and PMIC). The buck first (the fvmap's voltage for the rate
 * plus 12.5 mV), then the PLL in the cluster's CMU with the cluster on the 26 MHz oscillator while it relocks. Going
 * down, the PLL first and the buck after.
 */
#include <pexpert/pexpert.h>
#include <stdarg.h>
#include <kern/clock.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <machine/machine_routines.h>
#include <IOKit/IOLib.h>
#include <sys/hakios.exynos_acpm.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
extern void delay(int usec);
extern kern_return_t kernel_thread_start(thread_continue_t continuation, void *parameter, thread_t *new_thread);
extern void *cpu_to_processor(int cpu);
extern void *thread_bind(void *processor);
#include <kern/sched_prim.h>
extern void thread_deallocate(thread_t thread);
extern bool ml_cpu_idle_time(int cpu_id, uint64_t *idle);
extern int hakios_thermal_max_mc(void);
void hakios_troika_cpu_start(void);

#define BUCK_BASE_UV    300000          /* S2MPU09: 300 mV + 6.25 mV a step (read back equal to the fvmap's) */
#define BUCK_STEP_UV    6250
#define MARGIN_UV       12500
#define MUX_SEL         (1u << 4)
#define MUX_BUSY        (1u << 7)
#define PLL_STABLE      (1u << 29)
#define PLL_ENABLE      (1u << 31)
#define PLL_PMS         ((0x3ffu << 16) | (0x3fu << 8) | 7u)
#define ACLK_DIV        0x1800
#define CORES_MOST      8
#define SPIN_LOOPS      3125u           /* x 32 additions: 100000 cycles, about 100 us at 1 GHz */

/* rates of the phone's fvmap that 26 MHz * M / 4 gives exactly */
struct rate { uint32_t mhz, m; };
static const struct rate big_rates[] = { { 1768, 272 }, { 1898, 292 } };
static const struct rate lit_rates[] = { { 1326, 204 }, { 1456, 224 } };

static struct cluster {
	const char *name;
	uint64_t cmu_pa;
	uint32_t con0_off, domain;
	uint8_t rail;
	const struct rate *rate;        /* asked; NULL: left as it is */
	vm_offset_t cmu;
	uint32_t boot_con0, boot_aclk;
	uint8_t boot_out, want_out;
} clusters[2] = {
	{ .name = "A53", .cmu_pa = 0x10900000ULL, .con0_off = 0x140, .domain = 2, .rail = 0x1D },
	{ .name = "A73", .cmu_pa = 0x10800000ULL, .con0_off = 0x120, .domain = 3, .rail = 0x1B },
};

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

static inline uint32_t
rd(vm_offset_t base, uint32_t off)
{
	return *(volatile uint32_t *)(base + off);
}

static inline void
wr(vm_offset_t base, uint32_t off, uint32_t v)
{
	*(volatile uint32_t *)(base + off) = v;
	__builtin_arm_dsb(0xf);
}

static uint32_t
pll_mhz(uint32_t con0)
{
	uint32_t m = con0 >> 16 & 0x3ff, p = con0 >> 8 & 0x3f;

	return p != 0 ? (26 * m / p) >> (con0 & 7) : 0;
}

static bool
wait_bits(vm_offset_t base, uint32_t off, uint32_t mask, uint32_t want, uint32_t us)
{
	uint64_t interval, deadline;

	nanoseconds_to_absolutetime((uint64_t)us * NSEC_PER_USEC, &interval);
	deadline = mach_absolute_time() + interval;
	while ((rd(base, off) & mask) != want) {
		if (mach_absolute_time() >= deadline) {
			return (rd(base, off) & mask) == want;
		}
	}
	return true;
}

/* the PLL's M, P and S replaced; on any failure the old ones put back. True: the cluster runs on the new ones. */
static bool
pll_set(struct cluster *c, uint32_t pms)
{
	uint32_t old = rd(c->cmu, c->con0_off), v;
	bool ok = false;

	wr(c->cmu, c->con0_off, old & ~MUX_SEL);
	if (wait_bits(c->cmu, c->con0_off, MUX_BUSY, 0, 1000)) {
		v = rd(c->cmu, c->con0_off) & ~(PLL_ENABLE | PLL_PMS);
		wr(c->cmu, c->con0_off, v);
		v |= pms;
		wr(c->cmu, c->con0_off, v);
		wr(c->cmu, c->con0_off, v | PLL_ENABLE);
		ok = wait_bits(c->cmu, c->con0_off, PLL_STABLE, PLL_STABLE, 5000);
		if (!ok) {
			wr(c->cmu, c->con0_off, old & ~(PLL_ENABLE | MUX_SEL));
			wr(c->cmu, c->con0_off, old & ~MUX_SEL);
			(void)wait_bits(c->cmu, c->con0_off, PLL_STABLE, PLL_STABLE, 5000);
		}
	}
	wr(c->cmu, c->con0_off, rd(c->cmu, c->con0_off) | MUX_SEL);
	(void)wait_bits(c->cmu, c->con0_off, MUX_BUSY, 0, 1000);
	return ok;
}

static bool
rail_set(const struct cluster *c, uint8_t out)
{
	uint8_t back = 0;
	int e = hakios_acpm_pmic_write(HAKIOS_ACPM_PMIC_PMIC, c->rail, out);

	if (e == 0) {
		e = hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, c->rail, &back);
	}
	say("troika_cpu: %s: buck %#x <- %u uV (%d), reads %u uV\n", c->name, c->rail,
	    BUCK_BASE_UV + BUCK_STEP_UV * out, e, BUCK_BASE_UV + BUCK_STEP_UV * back);
	return e == 0 && back == out;
}

/* what the boot loader left, and the supply the asked rate needs. False: that cluster is not to be touched. */
static bool
prepare(struct cluster *c)
{
	uint32_t khz[32], uv[32], n, want = 0;

	n = hakios_acpm_dvfs_table(c->domain, khz, uv, 32, quiet);
	for (uint32_t l = 0; l < n; l++) {
		if (khz[l] == c->rate->mhz * 1000) {
			want = uv[l] + MARGIN_UV;
		}
	}
	c->boot_con0 = rd(c->cmu, c->con0_off);
	c->boot_aclk = rd(c->cmu, ACLK_DIV);
	if (want == 0 || hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, c->rail, &c->boot_out) != 0 ||
	    (c->boot_con0 & (PLL_ENABLE | MUX_SEL)) != (PLL_ENABLE | MUX_SEL) || pll_mhz(c->boot_con0) >= c->rate->mhz) {
		say("troika_cpu: %s: left alone (fvmap %u uV, PLL_CON0 %#x, %u MHz)\n", c->name, want, c->boot_con0,
		    pll_mhz(c->boot_con0));
		return false;
	}
	c->want_out = (uint8_t)((want - BUCK_BASE_UV + BUCK_STEP_UV - 1) / BUCK_STEP_UV);
	if (c->want_out < c->boot_out) {
		c->want_out = c->boot_out;
	}
	return true;
}

static void
raise(struct cluster *c)
{
	if (!rail_set(c, c->want_out)) {
		(void)rail_set(c, c->boot_out);
		say("troika_cpu: %s: the buck did not take it: the rate left alone\n", c->name);
		c->rate = NULL;
		return;
	}
	delay(300);
	/* the A73s' bus at half their clock from 1499 MHz up (Samsung's vdd_cpucl1 rows), before the clock rises */
	if (c->domain == 3 && (c->boot_aclk & 7) < 1) {
		wr(c->cmu, ACLK_DIV, (c->boot_aclk & ~7u) | 1);
		(void)wait_bits(c->cmu, ACLK_DIV, 1u << 16, 0, 1000);
	}
	if (!pll_set(c, c->rate->m << 16 | 4u << 8)) {
		say("troika_cpu: %s: the PLL did not lock at %u MHz: back to the boot clock\n", c->name, c->rate->mhz);
		wr(c->cmu, ACLK_DIV, c->boot_aclk);
		(void)rail_set(c, c->boot_out);
		c->rate = NULL;
		return;
	}
	say("troika_cpu: %s: %u MHz\n", c->name, pll_mhz(rd(c->cmu, c->con0_off)));
}

static void
lower(struct cluster *c)
{
	if (!pll_set(c, c->boot_con0 & PLL_PMS)) {
		say("troika_cpu: %s: the PLL did not lock at the boot clock: supply left up\n", c->name);
		return;
	}
	wr(c->cmu, ACLK_DIV, c->boot_aclk);
	(void)rail_set(c, c->boot_out);
}

/* the clock of the core this thread is on: 32 dependent additions, one a cycle, SPIN_LOOPS times */
static uint32_t
spin_mhz(void)
{
	uint64_t loops = SPIN_LOOPS, x = 0, began, ns;
	boolean_t enabled = ml_set_interrupts_enabled(FALSE);

	__builtin_arm_isb(0xf);
	began = mach_absolute_time();
	__asm__ volatile (
		"1:\n"
		".rept 32\n"
		"add %0, %0, #1\n"
		".endr\n"
		"subs %1, %1, #1\n"
		"b.ne 1b\n"
		: "+r" (x), "+r" (loops) : : "cc");
	__builtin_arm_isb(0xf);
	absolutetime_to_nanoseconds(mach_absolute_time() - began, &ns);
	(void)ml_set_interrupts_enabled(enabled);
	return ns != 0 ? (uint32_t)(32ull * SPIN_LOOPS * 1000 / ns) : 0;
}

static void
meter(uint64_t span, uint64_t idle_before[CORES_MOST])
{
	const ml_topology_info_t *topology = ml_get_topology_info();
	char line[400];
	size_t at = 0;
	int mc = hakios_thermal_max_mc();

	at += (size_t)snprintf(line + at, sizeof(line) - at, "troika_cpu: %d C, PLL A53 %u A73 %u MHz;", mc / 1000,
	    pll_mhz(rd(clusters[0].cmu, clusters[0].con0_off)), pll_mhz(rd(clusters[1].cmu, clusters[1].con0_off)));
	for (unsigned int i = 0; i < topology->num_cpus && i < CORES_MOST && at < sizeof(line); i++) {
		int cpu = (int)topology->cpus[i].cpu_id;
		uint64_t idle = 0, was;
		uint32_t mhz, busy;

		/* (a core that has never been idle has not started: binding to it would wait for ever) */
		if (cpu >= CORES_MOST || !ml_cpu_idle_time(cpu, &idle) || idle == 0 || cpu_to_processor(cpu) == NULL) {
			continue;
		}
		was = idle_before[cpu];
		idle_before[cpu] = idle;
		busy = was != 0 && span > idle - was ? (uint32_t)((span - (idle - was)) * 100 / span) : 0;
		(void)thread_bind(cpu_to_processor(cpu));
		(void)thread_block(THREAD_CONTINUE_NULL);
		mhz = spin_mhz();
		(void)thread_bind(NULL);
		at += (size_t)snprintf(line + at, sizeof(line) - at, " cpu%d(%s) %u MHz %u%%", cpu,
		    (topology->cpus[i].phys_id >> 8 & 0xff) != 0 ? "A73" : "A53", mhz, busy);
	}
	say("%s\n", line);
}

static void
cpu_thread(__unused void *arg, __unused wait_result_t wr_)
{
	uint32_t level = 0, period_ms = 5000, hot_c = 75, big = 1768, lit = 1456, waited = 0, since = 0;
	uint64_t idle_before[CORES_MOST] = { 0 }, last = 0;
	bool up = false, armed = false;

	PE_parse_boot_argn("troika_cpu", &level, sizeof(level));
	PE_parse_boot_argn("troika_cpu_ms", &period_ms, sizeof(period_ms));
	PE_parse_boot_argn("troika_cpu_temp", &hot_c, sizeof(hot_c));
	PE_parse_boot_argn("troika_cpu_big", &big, sizeof(big));
	PE_parse_boot_argn("troika_cpu_lit", &lit, sizeof(lit));
	period_ms = period_ms < 1000 ? 1000 : period_ms;
	hot_c = hot_c > 80 ? 80 : hot_c;        /* (tmu_stop= ends the run at 85) */
	for (unsigned int i = 0; i < 2; i++) {
		clusters[i].cmu = ml_io_map(clusters[i].cmu_pa, 0x2000);
		if (clusters[i].cmu == 0) {
			say("troika_cpu: %s: CMU not mapped: nothing done\n", clusters[i].name);
			return;
		}
	}
	delay(1000);
	say("troika_cpu: level %u; boot PLL A53 %u MHz, A73 %u MHz\n", level,
	    pll_mhz(rd(clusters[0].cmu, clusters[0].con0_off)), pll_mhz(rd(clusters[1].cmu, clusters[1].con0_off)));
	if (level >= 2 && hakios_acpm_init(say)) {
		for (unsigned int i = 0; i < 2; i++) {
			const struct rate *table = i == 0 ? lit_rates : big_rates;
			uint32_t asked = i == 0 ? lit : big;

			for (unsigned int r = 0; r < 2; r++) {
				clusters[i].rate = table[r].mhz == asked ? &table[r] : clusters[i].rate;
			}
			if (clusters[i].rate == NULL || !prepare(&clusters[i])) {
				clusters[i].rate = NULL;
			} else {
				armed = true;
			}
		}
	}
	for (;;) {
		IOSleep(500);
		waited += 500;
		since += 500;
		if (armed) {
			int mc = hakios_thermal_max_mc();

			if (up && (mc <= 0 || mc >= (int)hot_c * 1000)) {
				say("troika_cpu: %d C: back to the boot clocks\n", mc / 1000);
				for (unsigned int i = 0; i < 2; i++) {
					if (clusters[i].rate != NULL) {
						lower(&clusters[i]);
					}
				}
				up = false;
				since = 0;
			} else if (!up && mc > 0 && mc < ((int)hot_c - 8) * 1000 && since >= 10000) {
				for (unsigned int i = 0; i < 2; i++) {
					if (clusters[i].rate != NULL) {
						raise(&clusters[i]);
					}
				}
				up = true;
				since = 0;
			}
		}
		if (waited >= period_ms) {
			uint64_t now = mach_absolute_time();

			meter(last != 0 ? now - last : now, idle_before);
			last = now;
			waited = 0;
		}
	}
}

void
hakios_troika_cpu_start(void)
{
	uint32_t level = 0;
	thread_t thread;

	if (!PE_parse_boot_argn("troika_cpu", &level, sizeof(level)) || level == 0) {
		return;
	}
	if (kernel_thread_start(cpu_thread, NULL, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
