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
 *               troika_cpu_step=N (1 to 8) asks for the climb's step N instead: 2 is 1898/1638, 5 is 2314/1950.
 * troika_cpu=4  the governor, for use (needs troika_pm_write=1). Every 100 ms: each cluster's clock follows its busiest
 *               core (up at once, to the top when a core had no time left; down a level after half a second of less),
 *               under a ceiling that follows the hottest sensor: troika_cpu_big= and troika_cpu_lit= at most (2314 and
 *               1950), one level less every 300 ms from troika_cpu_temp= (75), at once no more than 1898/1638 from 80
 *               degrees and the boot clocks from 83, whatever troika_cpu_temp= says (a higher one must not eat the
 *               margin under the 85 degree stop), one level back each second 5 under it. No
 *               temperature: the boot clocks. tmu_poll is 100 ms by itself with this.
 * troika_thermal_curve=N (with troika_cpu=4; 0, the default, is the curve above, unchanged): the stepped
 *               curves towards the Android one of this phone (docs/troika/CPU.md): 1 lowers the ceiling from
 *               83 degrees, the safe level at 88 and the boot clocks at 93; 2 from 83, safe at 90, boot at 97;
 *               3 from 83, safe at 95, boot at 105. The hard stop stays where tmu_stop= puts it, per step.
 * troika_cpu_sleep=1 (with troika_cpu=2): while iOS has the screen off (hakios_panel_is_on()), both clusters at the
 *               fvmap's low rates (A73 728, A53 403 MHz), at the boot supply: no voltage goes under the boot's, and no
 *               PMIC write. Looked at every 100 ms. troika_cpu_big=0 troika_cpu_lit=0 keeps the awake clocks too.
 * troika_cpu=3  the climb (needs troika_pm_write=1): every core computing and checking its own arithmetic, first at the
 *               boot clocks and then one step of the ladder below every troika_cpu_step_s= (30) seconds, up to
 *               troika_cpu_big= and troika_cpu_lit= (2704 and 2054, the fvmap's top). Each step says the clocks
 *               measured, the work done against the boot clocks' and the temperature. A wrong result, a supply or a PLL
 *               that does not take, or troika_cpu_temp= degrees: back to the boot clocks, and the climb ends.
 *               troika_cpu_cores=MASK: only those kernel processors compute (0x11: cpu0, an A73, and cpu4, an A53).
 *
 * How a rate is set (the APM's DVFS plugin, without Linux's set-up, answers a SET and changes nothing): as cpu9610= does
 * on the Galaxy A50 (hakios.exynos_acpm.c, the same SoC and PMIC). The buck first (the fvmap's voltage for the rate
 * plus 12.5 mV), then the PLL in the cluster's CMU with the cluster on the 26 MHz oscillator while it relocks. Going
 * down, the PLL first and the buck after.
 */
#include <pexpert/pexpert.h>
#include <stdarg.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/OSAtomic.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <machine/machine_routines.h>
#include <IOKit/IOLib.h>
#include <sys/hakios.exynos_acpm.h>
#include <sys/hakios.input.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
extern void delay(int usec);
extern kern_return_t kernel_thread_start(thread_continue_t continuation, void *parameter, thread_t *new_thread);
extern kern_return_t kernel_thread_start_priority(thread_continue_t continuation, void *parameter, integer_t priority,
    thread_t *new_thread);
extern void *cpu_to_processor(int cpu);
extern void *thread_bind(void *processor);
#include <kern/sched_prim.h>
extern void thread_deallocate(thread_t thread);
extern kern_return_t thread_terminate(thread_t thread);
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
/* PLL_CON2 (PLL_CON0 + 8): this while the PLL locks, as the G3D's (hakios.mali.c): with the boot's it never says STABLE */
#define PLL_CON2_LOCK   0x30000003u
#define CORES_MOST      8
#define SPIN_LOOPS      3125u           /* x 32 additions: 100000 cycles, about 100 us at 1 GHz */

/*
 * The phone's fvmap rates, all of them exact from 26 MHz * M / 3 / 2^S. P is 3, as the boot loader's (so LOCKTIME holds),
 * and S keeps the PLL itself above 1950 MHz, as the boot's settings do (A53 0xa0f30311: 2106 MHz / 2): asked for less
 * (S 0 at 1456 or 1768 MHz) neither PLL locked on the phone.
 */
struct rate { uint32_t mhz; };
#define R(mhz) { mhz }
static uint32_t
pll_pms(uint32_t mhz)
{
	uint32_t s = 0;

	while ((mhz << s) < 1950) {
		s++;
	}
	return (mhz << s) * 3 / 26 << 16 | 3u << 8 | s;
}

static const struct rate big_rates[] = { R(1768), R(1898), R(2080), R(2184), R(2314), R(2496), R(2600), R(2704) };
static const struct rate lit_rates[] = { R(1326), R(1456), R(1638), R(1742), R(1846), R(1950), R(2054) };
#define BUS_MHZ_MOST    950             /* the cluster's ACLK: its divider is raised to stay at or under this */

/* the climb's steps, A73 and A53 MHz */
static const struct { uint16_t big, lit; } ladder[] = {
	{ 1768, 1456 }, { 1898, 1638 }, { 2080, 1742 }, { 2184, 1846 }, { 2314, 1950 }, { 2496, 2054 }, { 2600, 2054 },
	{ 2704, 2054 },
};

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

static bool quiet_switches;     /* the governor switches many times a second */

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
	uint32_t old = rd(c->cmu, c->con0_off), con2 = rd(c->cmu, c->con0_off + 8), v;
	bool ok = false;

	wr(c->cmu, c->con0_off + 8, PLL_CON2_LOCK);

	wr(c->cmu, c->con0_off, old & ~MUX_SEL);
	if (wait_bits(c->cmu, c->con0_off, MUX_BUSY, 0, 1000)) {
		v = rd(c->cmu, c->con0_off) & ~(PLL_ENABLE | PLL_PMS);
		wr(c->cmu, c->con0_off, v);
		v |= pms;
		wr(c->cmu, c->con0_off, v);
		wr(c->cmu, c->con0_off, v | PLL_ENABLE);
		ok = wait_bits(c->cmu, c->con0_off, PLL_STABLE, PLL_STABLE, 20000);
		if (!ok) {
			say("troika_cpu: %s: PLL_CON0 %#x not stable (LOCKTIME %u)\n", c->name, rd(c->cmu, c->con0_off),
			    rd(c->cmu, 0));
			wr(c->cmu, c->con0_off, old & ~(PLL_ENABLE | MUX_SEL));
			wr(c->cmu, c->con0_off, old & ~MUX_SEL);
			(void)wait_bits(c->cmu, c->con0_off, PLL_STABLE, PLL_STABLE, 5000);
		}
	}
	wr(c->cmu, c->con0_off, rd(c->cmu, c->con0_off) | MUX_SEL);
	(void)wait_bits(c->cmu, c->con0_off, MUX_BUSY, 0, 1000);
	wr(c->cmu, c->con0_off + 8, con2);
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
	if (!quiet_switches || e != 0 || back != out) {
		say("troika_cpu: %s: buck %#x <- %u uV (%d), reads %u uV\n", c->name, c->rail,
		    BUCK_BASE_UV + BUCK_STEP_UV * out, e, BUCK_BASE_UV + BUCK_STEP_UV * back);
	}
	return e == 0 && back == out;
}

/* what the boot loader left, and the supply the asked rate needs. False: that cluster is not to be touched. */
static bool
prepare(struct cluster *c)
{
	uint32_t khz[32], uv[32], n, want = 0, top = 0;

	n = hakios_acpm_dvfs_table(c->domain, khz, uv, 32, quiet);
	for (uint32_t l = 0; l < n; l++) {
		top = uv[l] > top ? uv[l] : top;
		if (khz[l] == c->rate->mhz * 1000) {
			want = uv[l] + MARGIN_UV;
		}
	}
	/* (the gate takes nothing above the table's highest voltage: no margin on the top level) */
	want = want > top ? top : want;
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
	/* the cluster's bus divided further first (Samsung's rows halve the A73s' from 1499 MHz up); only ever slower */
	uint32_t div = (c->rate->mhz + BUS_MHZ_MOST - 1) / BUS_MHZ_MOST - 1;

	if ((c->boot_aclk & 7) < div) {
		wr(c->cmu, ACLK_DIV, (c->boot_aclk & ~7u) | div);
		(void)wait_bits(c->cmu, ACLK_DIV, 1u << 16, 0, 1000);
	}
	if (!pll_set(c, pll_pms(c->rate->mhz))) {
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

/* the climb's load: one thread a core, the same arithmetic over and over, its result compared with the first */
static volatile bool load_on;
static volatile uint32_t load_blocks[CORES_MOST], load_errors, load_alive;

static uint64_t
load_block(void)
{
	uint64_t a = 0x9E3779B97F4A7C15ULL, b = 1;
	uint32_t table[256];

	for (uint32_t i = 0; i < 256; i++) {
		table[i] = i * 2654435761u;
	}
	for (uint32_t i = 0; i < 200000; i++) {
		uint32_t k = (uint32_t)(a >> 56);

		a = a * 6364136223846793005ULL + table[k];
		b += (a ^ (b << 7)) * 0x100000001b3ULL;
		table[k] += (uint32_t)b;
	}
	return a ^ b;
}

static void
load_thread(void *arg, __unused wait_result_t wr_)
{
	int cpu = (int)(uintptr_t)arg;
	uint64_t expected;

	(void)thread_bind(cpu_to_processor(cpu));
	(void)thread_block(THREAD_CONTINUE_NULL);
	expected = load_block();                /* (at the boot clocks) */
	while (load_on) {
		if (load_block() != expected) {
			OSIncrementAtomic((volatile SInt32 *)&load_errors);
			say("troika_cpu: cpu%d: WRONG RESULT\n", cpu);
		}
		load_blocks[cpu]++;
	}
	OSDecrementAtomic((volatile SInt32 *)&load_alive);
	(void)thread_terminate(current_thread());
}

static void
load_start(void)
{
	const ml_topology_info_t *topology = ml_get_topology_info();

	load_on = true;
	for (unsigned int i = 0; i < topology->num_cpus && i < CORES_MOST; i++) {
		int cpu = (int)topology->cpus[i].cpu_id;
		uint64_t idle = 0;
		thread_t thread;

		uint32_t mask = 0xff;

		PE_parse_boot_argn("troika_cpu_cores", &mask, sizeof(mask));
		if (cpu >= CORES_MOST || !(mask & 1u << cpu) || !ml_cpu_idle_time(cpu, &idle) || idle == 0 ||
		    cpu_to_processor(cpu) == NULL) {
			continue;
		}
		OSIncrementAtomic((volatile SInt32 *)&load_alive);
		if (kernel_thread_start(load_thread, (void *)(uintptr_t)cpu, &thread) == KERN_SUCCESS) {
			thread_deallocate(thread);
		} else {
			OSDecrementAtomic((volatile SInt32 *)&load_alive);
		}
	}
}

/* a step's seconds under load. False: too hot, no temperature, or a wrong result. */
static bool
hold(uint32_t seconds, uint32_t hot_c, uint32_t *a73, uint32_t *a53, int *hottest)
{
	const ml_topology_info_t *topology = ml_get_topology_info();
	uint32_t before[CORES_MOST];

	for (unsigned int i = 0; i < CORES_MOST; i++) {
		before[i] = load_blocks[i];
	}
	*a73 = *a53 = 0;
	*hottest = 0;
	for (uint32_t t = 0; t < seconds * 5; t++) {
		int mc;

		IOSleep(200);
		mc = hakios_thermal_max_mc();
		*hottest = mc > *hottest ? mc : *hottest;
		if (mc <= 0 || mc >= (int)hot_c * 1000 || load_errors != 0) {
			return false;
		}
	}
	for (unsigned int i = 0; i < topology->num_cpus && i < CORES_MOST; i++) {
		int cpu = (int)topology->cpus[i].cpu_id;

		if (cpu < CORES_MOST) {
			*((topology->cpus[i].phys_id >> 8 & 0xff) != 0 ? a73 : a53) += load_blocks[cpu] - before[cpu];
		}
	}
	return true;
}

static void
climb(uint32_t big_most, uint32_t lit_most, uint32_t hot_c, uint32_t step_s)
{
	uint32_t a73 = 0, a53 = 0, base73 = 0, base53 = 0;
	uint64_t none[CORES_MOST] = { 0 };
	int hottest = 0;

	IOSleep(35000);                         /* (the A53s start 28 s after the kernel) */
	load_start();
	IOSleep(3000);
	if (!hold(step_s, hot_c, &base73, &base53, &hottest) || base73 == 0 || base53 == 0) {
		say("troika_cpu: climb: the boot clocks' step failed (%d C): nothing raised\n", hottest / 1000);
		load_on = false;
		return;
	}
	say("troika_cpu: climb: boot clocks: %u A73 and %u A53 blocks in %u s, %d C\n", base73, base53, step_s, hottest / 1000);
	for (unsigned int s = 0; s < sizeof(ladder) / sizeof(ladder[0]); s++) {
		uint32_t big = ladder[s].big < big_most ? ladder[s].big : big_most;
		uint32_t lit = ladder[s].lit < lit_most ? ladder[s].lit : lit_most;
		bool ok = true;

		if (s > 0 && ladder[s - 1].big >= big_most && ladder[s - 1].lit >= lit_most) {
			break;
		}
		for (unsigned int i = 0; i < 2 && ok; i++) {
			struct cluster *c = &clusters[i];
			const struct rate *table = i == 0 ? lit_rates : big_rates;
			size_t rows = i == 0 ? sizeof(lit_rates) / sizeof(lit_rates[0]) : sizeof(big_rates) / sizeof(big_rates[0]);
			const struct rate *want = NULL;
			uint32_t boot_con0 = c->boot_con0, boot_aclk = c->boot_aclk;
			uint8_t boot_out = c->boot_out;

			for (size_t r = 0; r < rows; r++) {
				want = table[r].mhz == (i == 0 ? lit : big) ? &table[r] : want;
			}
			if (want == NULL || pll_mhz(rd(c->cmu, c->con0_off)) == want->mhz) {
				continue;
			}
			/* prepare() records what it finds as the boot's: after the first step, keep the real boot values */
			c->rate = want;
			ok = prepare(c);
			if (boot_out != 0) {
				c->boot_con0 = boot_con0;
				c->boot_aclk = boot_aclk;
				c->boot_out = boot_out;
				c->want_out = c->want_out < boot_out ? boot_out : c->want_out;
			}
			if (ok) {
				say("troika_cpu: climb: %s to %u MHz\n", c->name, want->mhz);
				raise(c);
				ok = c->rate != NULL;
			}
		}
		ok = ok && hold(step_s, hot_c, &a73, &a53, &hottest);
		if (!ok) {
			say("troika_cpu: climb: STOPPED at A73 %u A53 %u MHz: %d C (limit %u), %u wrong results\n", big, lit,
			    hottest / 1000, hot_c, load_errors);
			break;
		}
		meter(0, none);
		say("troika_cpu: climb: A73 %u A53 %u MHz: PASSED %u s: A73 work %u%%, A53 work %u%% of the boot clocks', %d C\n",
		    big, lit, step_s, (uint32_t)(100ull * a73 / base73), (uint32_t)(100ull * a53 / base53), hottest / 1000);
	}
	for (unsigned int i = 0; i < 2; i++) {
		if (clusters[i].boot_out != 0) {
			lower(&clusters[i]);
		}
	}
	load_on = false;
	say("troika_cpu: climb: done, back at the boot clocks\n");
}

/* the governor's levels, MHz; level 0 is what the boot loader left (A53 1053, A73 1456) */
static const uint16_t gov_mhz[2][8] = {
	{ 1053, 1456, 1638, 1742, 1846, 1950, 2054, 0 },
	{ 1456, 1768, 1898, 2080, 2184, 2314, 2496, 2600 },
};
#define SAFE_LEVEL      2       /* 1638 and 1898: every core at once stayed under 70 C for a climb's step */

/* the supply (and bus divider) of each level, from the fvmap; false: the cluster has no levels */
static struct gov {
	uint8_t out[8];
	uint32_t top, level, quiet_for;
} govs[2];

static bool
gov_prepare(unsigned int i, uint32_t most_mhz)
{
	struct cluster *c = &clusters[i];
	uint32_t khz[32], uv[32], n, highest = 0;

	n = hakios_acpm_dvfs_table(c->domain, khz, uv, 32, quiet);
	for (uint32_t l = 0; l < n; l++) {
		highest = uv[l] > highest ? uv[l] : highest;
	}
	c->boot_con0 = rd(c->cmu, c->con0_off);
	c->boot_aclk = rd(c->cmu, ACLK_DIV);
	if (hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, c->rail, &c->boot_out) != 0 ||
	    (c->boot_con0 & (PLL_ENABLE | MUX_SEL)) != (PLL_ENABLE | MUX_SEL)) {
		return false;
	}
	govs[i].out[0] = c->boot_out;
	for (uint32_t v = 1; v < 8 && gov_mhz[i][v] != 0 && gov_mhz[i][v] <= most_mhz; v++) {
		uint32_t want = 0;

		for (uint32_t l = 0; l < n; l++) {
			want = khz[l] == gov_mhz[i][v] * 1000u ? uv[l] + MARGIN_UV : want;
		}
		if (want == 0) {
			break;
		}
		want = want > highest ? highest : want;
		want = (want - BUCK_BASE_UV + BUCK_STEP_UV - 1) / BUCK_STEP_UV;
		govs[i].out[v] = want > c->boot_out ? (uint8_t)want : c->boot_out;
		govs[i].top = v;
	}
	return govs[i].top != 0;
}

/* a cluster to a level: going up the supply and the bus first, going down the clock first. False: something failed. */
static bool
gov_set(unsigned int i, uint32_t level)
{
	struct cluster *c = &clusters[i];
	uint32_t old = govs[i].level, mhz = gov_mhz[i][level], aclk = c->boot_aclk, div;
	bool up = level > old;

	if (level == old) {
		return true;
	}
	div = level == 0 ? 0 : (mhz + BUS_MHZ_MOST - 1) / BUS_MHZ_MOST - 1;
	aclk = (c->boot_aclk & 7) < div ? (c->boot_aclk & ~7u) | div : c->boot_aclk;
	if (up) {
		if (govs[i].out[level] != govs[i].out[old]) {
			if (!rail_set(c, govs[i].out[level])) {
				return false;
			}
			delay(300);     /* the supply settles before the clock rises */
		}
		wr(c->cmu, ACLK_DIV, aclk);
		(void)wait_bits(c->cmu, ACLK_DIV, 1u << 16, 0, 1000);
	}
	if (!pll_set(c, level == 0 ? c->boot_con0 & PLL_PMS : pll_pms(mhz))) {
		return false;           /* (the supply stays high: enough for either clock) */
	}
	govs[i].level = level;
	if (!up) {
		wr(c->cmu, ACLK_DIV, aclk);
		(void)wait_bits(c->cmu, ACLK_DIV, 1u << 16, 0, 1000);
		if (govs[i].out[level] != govs[i].out[old] && !rail_set(c, govs[i].out[level])) {
			return false;
		}
	}
	return true;
}

static void
governor(uint32_t big_most, uint32_t lit_most, uint32_t hot_c, uint32_t sleep_on)
{
	const ml_topology_info_t *topology = ml_get_topology_info();
	uint64_t idle_before[CORES_MOST] = { 0 }, meter_idle[CORES_MOST] = { 0 }, last, meter_last;
	uint32_t ceiling = 7, hot_for = 0, cool_for = 0, waited = 0, switches = 0, period_ms = 5000;
	uint32_t at_level[2][8] = { { 0 } };
	uint32_t curve = 0, safe_c, boot_c;
	int hottest = 0;
	bool asleep = false;

	PE_parse_boot_argn("troika_cpu_ms", &period_ms, sizeof(period_ms));
	PE_parse_boot_argn("troika_thermal_curve", &curve, sizeof(curve));
	/* the stepped curves: where the ceiling starts down, the safe level and the boot clocks, in degrees.
	 * Curve 0 is the one in use (hot_c, and never later than 80 and 83, so a high troika_cpu_temp= keeps
	 * its margin under the 85 degree stop); 1 to 3 walk towards the Android curve of this phone, whose
	 * big cluster is controlled at 83 (docs/troika/CPU.md). Anything else is curve 0. */
	if (curve == 1) {
		hot_c = 83;
		safe_c = 88;
		boot_c = 93;
	} else if (curve == 2) {
		hot_c = 83;
		safe_c = 90;
		boot_c = 97;
	} else if (curve == 3) {
		hot_c = 83;
		safe_c = 95;
		boot_c = 105;
	} else {
		curve = 0;
		safe_c = hot_c + 5 < 80 ? hot_c + 5 : 80;
		boot_c = hot_c + 8 < 83 ? hot_c + 8 : 83;
	}
	quiet_switches = true;
	if (!gov_prepare(0, lit_most) || !gov_prepare(1, big_most)) {
		say("troika_cpu: governor: no levels: the boot clocks stay\n");
		return;
	}
	say("troika_cpu: governor: up to A53 %u and A73 %u MHz, curve %u, the ceiling down from %u C, "
	    "the safe level at %u C, the boot clocks at %u C\n", gov_mhz[0][govs[0].top],
	    gov_mhz[1][govs[1].top], curve, hot_c, safe_c, boot_c);
	last = meter_last = mach_absolute_time();
	for (;;) {
		uint64_t now, span;
		uint32_t load[2] = { 0, 0 };
		int mc;
		bool ok = true;

		IOSleep(100);
		now = mach_absolute_time();
		span = now - last;
		last = now;
		for (unsigned int i = 0; i < topology->num_cpus && i < CORES_MOST; i++) {
			int cpu = (int)topology->cpus[i].cpu_id;
			unsigned int k = (topology->cpus[i].phys_id >> 8 & 0xff) != 0;
			uint64_t idle = 0, gone;

			if (cpu >= CORES_MOST || !ml_cpu_idle_time(cpu, &idle) || idle == 0) {
				continue;
			}
			gone = idle - idle_before[cpu];
			if (idle_before[cpu] != 0 && span > gone && (uint32_t)((span - gone) * 100 / span) > load[k]) {
				load[k] = (uint32_t)((span - gone) * 100 / span);
			}
			idle_before[cpu] = idle;
		}

		/* the heat's ceiling, on the curve chosen above */
		mc = hakios_thermal_max_mc();
		hottest = mc > hottest ? mc : hottest;
		if (mc <= 0 || mc >= (int)boot_c * 1000) {
			ceiling = 0;
			cool_for = hot_for = 0;
		} else if (mc >= (int)hot_c * 1000) {
			if (mc >= (int)safe_c * 1000 && ceiling > SAFE_LEVEL) {
				ceiling = SAFE_LEVEL;
				hot_for = 0;
			} else if (++hot_for >= 3 && ceiling > 0) {
				ceiling--;
				hot_for = 0;
			}
			cool_for = 0;
		} else if (mc < ((int)hot_c - 5) * 1000) {
			if (++cool_for >= 10 && ceiling < 7) {
				ceiling++;
				cool_for = 0;
			}
			hot_for = 0;
		}

		if (sleep_on && asleep == hakios_panel_is_on()) {
			asleep = !asleep;
			for (unsigned int i = 0; i < 2 && ok; i++) {
				ok = gov_set(i, 0) && pll_set(&clusters[i],
				    asleep ? pll_pms(i == 0 ? 403 : 728) : clusters[i].boot_con0 & PLL_PMS);
			}
			say("troika_cpu: screen %s\n", asleep ? "off" : "on");
		}
		for (unsigned int i = 0; i < 2 && ok && !asleep; i++) {
			struct gov *g = &govs[i];
			uint32_t most = ceiling < g->top ? ceiling : g->top, want = 0;

			if (load[i] >= 90) {
				want = most;
			} else {
				/* the slowest level at which that core would be busy 70% at most */
				while (want < most && gov_mhz[i][want] * 70u < gov_mhz[i][g->level] * load[i]) {
					want++;
				}
			}
			if (want > g->level || g->level > most) {
				g->quiet_for = 0;
				switches++;
				ok = gov_set(i, want > most ? most : want);
			} else if (want < g->level && ++g->quiet_for >= 5) {
				g->quiet_for = 0;
				switches++;
				ok = gov_set(i, g->level - 1);
			} else if (want >= g->level) {
				g->quiet_for = 0;
			}
			at_level[i][g->level]++;
		}
		if (!ok) {
			say("troika_cpu: governor: a supply or a PLL did not take: the boot clocks, and no more\n");
			(void)gov_set(0, 0);
			(void)gov_set(1, 0);
			/* gov_set(0) alone leaves the screen-off clocks (403/728) standing: the PLLs too */
			(void)pll_set(&clusters[0], clusters[0].boot_con0 & PLL_PMS);
			(void)pll_set(&clusters[1], clusters[1].boot_con0 & PLL_PMS);
			return;
		}
		waited += 100;
		if (waited >= period_ms) {
			say("troika_cpu: gov: hottest %d C, ceiling %u, %u switches; tenths of a second at A53 "
			    "%u %u %u %u %u %u %u, A73 %u %u %u %u %u %u %u %u\n", hottest / 1000, ceiling, switches, at_level[0][0],
			    at_level[0][1], at_level[0][2], at_level[0][3], at_level[0][4], at_level[0][5], at_level[0][6],
			    at_level[1][0], at_level[1][1], at_level[1][2], at_level[1][3], at_level[1][4], at_level[1][5],
			    at_level[1][6], at_level[1][7]);
			bzero(at_level, sizeof(at_level));
			hottest = 0;
			switches = 0;
			waited = 0;
			now = mach_absolute_time();
			meter(now - meter_last, meter_idle);
			meter_last = now;
		}
	}
}

static void
cpu_thread(__unused void *arg, __unused wait_result_t wr_)
{
	uint32_t level = 0, period_ms = 5000, hot_c = 75, big = 1768, lit = 1456, waited = 0, since = 0, step_s = 30, step = 0;
	uint64_t idle_before[CORES_MOST] = { 0 }, last = 0;
	bool up = false, armed = false, asleep = false;
	uint32_t sleep_on = 0;

	PE_parse_boot_argn("troika_cpu", &level, sizeof(level));
	PE_parse_boot_argn("troika_cpu_ms", &period_ms, sizeof(period_ms));
	PE_parse_boot_argn("troika_cpu_temp", &hot_c, sizeof(hot_c));
	PE_parse_boot_argn("troika_cpu_big", &big, sizeof(big));
	PE_parse_boot_argn("troika_cpu_lit", &lit, sizeof(lit));
	PE_parse_boot_argn("troika_cpu_step_s", &step_s, sizeof(step_s));
	if (PE_parse_boot_argn("troika_cpu_step", &step, sizeof(step)) && step >= 1 &&
	    step <= sizeof(ladder) / sizeof(ladder[0])) {
		big = ladder[step - 1].big;     /* one short argument for both: the command line is short */
		lit = ladder[step - 1].lit;
	}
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
	if (level == 4) {
		uint32_t allow = 0, sleep = 0;

		if (!PE_parse_boot_argn("troika_cpu_step", &step, sizeof(step))) {
			if (!PE_parse_boot_argn("troika_cpu_big", &big, sizeof(big))) {
				/* the fvmap gives 2314 to 2704 the same voltage; above 2314 iOS's launchd died twice */
				big = 2314;
			}
			if (!PE_parse_boot_argn("troika_cpu_lit", &lit, sizeof(lit))) {
				lit = 1950;
			}
		}
		PE_parse_boot_argn("troika_cpu_sleep", &sleep, sizeof(sleep));
		PE_parse_boot_argn("troika_pm_write", &allow, sizeof(allow));
		if (allow == 1 && hakios_acpm_init(say)) {
			governor(big, lit, hot_c, sleep == 1);
		} else {
			say("troika_cpu: governor: needs troika_pm_write=1 and ACPM\n");
		}
	}
	if (level == 3) {
		uint32_t allow = 0;

		if (!PE_parse_boot_argn("troika_cpu_big", &big, sizeof(big))) {
			big = 2704;
		}
		if (!PE_parse_boot_argn("troika_cpu_lit", &lit, sizeof(lit))) {
			lit = 2054;
		}
		PE_parse_boot_argn("troika_pm_write", &allow, sizeof(allow));
		if (allow == 1 && hakios_acpm_init(say)) {
			climb(big, lit, hot_c, step_s);
		} else {
			say("troika_cpu: climb: needs troika_pm_write=1 and ACPM\n");
		}
	}
	PE_parse_boot_argn("troika_cpu_sleep", &sleep_on, sizeof(sleep_on));
	sleep_on = level == 2 && sleep_on == 1;
	if (sleep_on) {
		for (unsigned int i = 0; i < 2; i++) {
			clusters[i].boot_con0 = rd(clusters[i].cmu, clusters[i].con0_off);
		}
	}
	if (level == 2 && (big != 0 || lit != 0) && hakios_acpm_init(say)) {
		for (unsigned int i = 0; i < 2; i++) {
			const struct rate *table = i == 0 ? lit_rates : big_rates;
			uint32_t asked = i == 0 ? lit : big;

			for (size_t r = 0; r < (i == 0 ? sizeof(lit_rates) : sizeof(big_rates)) / sizeof(table[0]); r++) {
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
		IOSleep(100);
		waited += 100;
		since += 100;
		if (sleep_on && asleep == hakios_panel_is_on()) {
			asleep = !asleep;
			if (asleep) {
				if (up) {       /* by way of the boot clocks and supply */
					for (unsigned int i = 0; i < 2; i++) {
						if (clusters[i].rate != NULL) {
							lower(&clusters[i]);
						}
					}
					up = false;
				}
			}
			for (unsigned int i = 0; i < 2; i++) {
				uint32_t low = pll_pms(i == 0 ? 403 : 728);
				bool ok = pll_set(&clusters[i], asleep ? low : clusters[i].boot_con0 & PLL_PMS);

				say("troika_cpu: screen %s: %s %u MHz%s\n", asleep ? "off" : "on", clusters[i].name,
				    pll_mhz(rd(clusters[i].cmu, clusters[i].con0_off)), ok ? "" : " (the PLL did not lock)");
			}
			since = 10000;          /* awake again: up at once if it is cool */
		}
		if (armed && !asleep) {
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
	/* over the ordinary kernel threads: the governor must run while every core is busy */
	if (kernel_thread_start_priority(cpu_thread, NULL, 92, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
