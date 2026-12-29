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
 * troika_pm=5  the CP's look (stage 1 of docs/troika/MODEM.md): reads PMU and mailbox words only; no writes, no SMC,
 *              no AP2CP_CFG, no CP memory, no ACPM.
 * troika_pm=6  the CP's first page (stage 1b): reads the TOC magic at 0xF0000000 and the MEM table at +0x2A0;
 *              no writes, no SMC, no AP2CP_CFG.
 * troika_pm=7  the modem partition's TOC (stage 2a): after UFS is up, reads 4 KiB of modem_a/b (read only),
 *              parses the TOC and the MEM table; no writes, no CP memory, no SMC, no AP2CP_CFG.
 * troika_pm=8  what the ABL left in the CP's memory: reads one page at TOC, BOOT, MAIN, NV_NORM, NV_PROT and
 *              VSS's offsets, counts nonzero words and logs only the first words; no writes, no SMC.
 * Nothing without the boot-argument.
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

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
void hakios_troika_pm_start(void);
int hakios_troika_pm_check(uint32_t channel, const uint32_t cmd[4]);
extern void hakios_acpm_troika_fvp(void);
extern int hakios_acpm_fvp_attached(void);
extern int hakios_ufs_read_partition(const char *name, uint64_t offset, uint8_t *dst, uint64_t len, uint64_t *bytes);
extern void IOSleep(unsigned int milliseconds);
static int say(const char *format, ...) __printflike(1, 2);
#define FVP_ATTACH      (1u << 25 | 2u << 26)   /* the firmware's "attach plugin 2" */
#define CP_RD(base, off)	(*(volatile uint32_t *)((base) + (off)))

static uint32_t
cp_rd32le(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* docs/troika/MODEM.md, stage 2a: read the modem partition's TOC, after UFS init; no writes. */
static void
cp_ufs_thread(__unused void *arg, __unused wait_result_t wr)
{
	static uint8_t head[0x1000];
	uint64_t part = 0, boot = 0;
	int e;

	IOSleep(2500);
	e = hakios_ufs_read_partition("modem", 0, head, sizeof(head), &part);
	if (e != 0) {
		say("cp: stage 2a: modem partition not read (%d); needs ufs_native=4 ufs_native_soc=exynos9610 "
		    "and the device's ref_fnv\n", e);
		return;
	}
	say("cp: stage 2a (TOC of modem_a/b, read only): partition %llu bytes, first 4 KiB read\n", part);
	if (head[0] != 'T' || head[1] != 'O' || head[2] != 'C' || head[3] != 0) {
		say("cp: stage 2a: no TOC magic at 0 (bytes %02x %02x %02x %02x)\n", head[0], head[1], head[2], head[3]);
		return;
	}
	for (uint32_t i = 0; i < 6; i++) {
		const uint8_t *en = head + 0x20 + 32 * i;
		char name[13];
		uint32_t off, addr, size, crc, num;

		if (en[0] == 0)
			break;
		for (uint32_t j = 0; j < 12; j++)
			name[j] = en[j] >= 0x20 && en[j] < 0x7f ? en[j] : '.';
		name[12] = 0;
		off = cp_rd32le(en + 0x0c);
		addr = cp_rd32le(en + 0x10);
		size = cp_rd32le(en + 0x14);
		crc = cp_rd32le(en + 0x18);
		num = cp_rd32le(en + 0x1c);
		say("cp: TOC[%u] %-12s off %#x addr %#x size %#x crc %#x number %u\n", i, name, off, addr, size, crc, num);
		if (name[0] == 'B' && name[1] == 'O' && name[2] == 'O' && name[3] == 'T')
			boot = off;
	}
	if (boot != 0 && boot + 0xa0 + 16 + 12 * 5 <= sizeof(head)) {
		uint32_t tag = cp_rd32le(head + boot + 0xa0);
		uint32_t dram = cp_rd32le(head + boot + 0xa4);
		uint32_t ext = cp_rd32le(head + boot + 0xa8);
		uint32_t count = cp_rd32le(head + boot + 0xac);
		say("cp: MEM at %#llx: tag %#x (MEM is 0x4d454d00), dram %#x, ext %#x, count %u\n",
		    boot + 0xa0, tag, dram, ext, count);
		for (uint32_t i = 0; i < count && i < 5; i++) {
			uint32_t t = cp_rd32le(head + boot + 0xb0 + 12 * i);
			uint32_t a = cp_rd32le(head + boot + 0xb4 + 12 * i);
			uint32_t s = cp_rd32le(head + boot + 0xb8 + 12 * i);

			say("cp: MEM[%u] tag %#x addr %#x size %#x\n", i, t, a, s);
		}
	}
	say("cp: stage 2a done: read only; no writes, no CP memory, no SMC, no AP2CP_CFG\n");
}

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

void
hakios_troika_pm_start(void)
{
	uint32_t level = 0, khz[LEVELS_MOST], uv[LEVELS_MOST];

	if (!PE_parse_boot_argn("troika_pm", &level, sizeof(level)) || level == 0) {
		return;
	}
	if (level == 5) {
		/* docs/troika/MODEM.md, Teste 1: the CP as the bootloader left it, read only. */
		vm_offset_t pmu, mbox;
		uint32_t v, msg, state, ap;

		say("cp: stage 1 (look, read only): PMU 0x11860000, mailbox 0x11920000; nothing written\n");
		pmu = ml_io_map(0x11860000ULL, 0x10000);
		mbox = ml_io_map(0x11920000ULL, 0x1000);
		if (pmu == 0 || mbox == 0) {
			say("cp: a mapping failed (PMU %d, mailbox %d): nothing read\n", pmu != 0, mbox != 0);
			return;
		}
		v = CP_RD(pmu, 0x504);
		say("cp: PMU CP_STAT %#x; RESET_SEQUENCER_STATUS %#x (seq %u; 0 never powered, 5 powered)\n",
		    CP_RD(pmu, 0x38), v, v & 7);
		say("cp: PMU CENTRAL_SEQ_CP cfg %#x status %#x; SHARED_PWR_REQ_CP_STATUS %#x\n",
		    CP_RD(pmu, 0x280), CP_RD(pmu, 0x284), CP_RD(pmu, 0x8004));
		say("cp: PMU power-down 0x1320..0x1338: %#x %#x %#x %#x %#x %#x %#x\n",
		    CP_RD(pmu, 0x1320), CP_RD(pmu, 0x1324), CP_RD(pmu, 0x1328), CP_RD(pmu, 0x132c),
		    CP_RD(pmu, 0x1330), CP_RD(pmu, 0x1334), CP_RD(pmu, 0x1338));
		say("cp: PMU CLEANY_BUS_CP cfg %#x status %#x\n", CP_RD(pmu, 0x3920), CP_RD(pmu, 0x3924));
		v = CP_RD(pmu, 0x600);
		say("cp: PMU wakeup_stat 0x600 %#x (CP_RESET_REQ %u, INT_MBOX_CP2AP %u, CP_ACTIVE %u, "
		    "INT_MBOX_CP2AP_S %u); 0x60c %#x\n", v, v >> 20 & 1, v >> 24 & 1, v >> 25 & 1, v >> 29 & 1,
		    CP_RD(pmu, 0x60c));
		say("cp: mailbox MCUCTLR %#x INTMR0 %#x INTSR0 %#x INTMR1 %#x INTSR1 %#x\n",
		    CP_RD(mbox, 0x0), CP_RD(mbox, 0x10), CP_RD(mbox, 0x14), CP_RD(mbox, 0x24), CP_RD(mbox, 0x28));
		for (uint32_t i = 0; i < 10; i++) {
			say("cp: mailbox ISSR[%u] %#x\n", i, CP_RD(mbox, 0x80 + 4 * i));
		}
		msg = CP_RD(mbox, 0x84);
		ap = CP_RD(mbox, 0x88);
		state = CP_RD(mbox, 0x8c);
		say("cp: AP state word %#x; CP message word %#x; CP state word %#x (status %u, LTE active %u, "
		    "wake lock %u)\n", ap, msg, state, state >> 1 & 0xf, state >> 5 & 1, state >> 6 & 1);
		if ((msg & 0xc0) == 0xc0)
			say("cp: CP message is a command (%#x)\n", msg & 0x3f);
		if ((v >> 25 & 1) || (state >> 1 & 0xf))
			say("cp: ATTENTION: CP_ACTIVE or CP state is set: the CP may be running; do not load or write\n");
		else
			say("cp: stage 1 done: read only; no SMC, no AP2CP_CFG, no CP memory read\n");
		return;
	}
	if (level == 6) {
		/* docs/troika/MODEM.md, Teste 1b: did the ABL leave the image's TOC and MEM table at 0xF0000000? */
		vm_offset_t mem;
		uint32_t magic, tag, dram, ext, count;

		say("cp: stage 1b (look at 0xF0000000, read only): first page\n");
		mem = ml_io_map(0xF0000000ULL, 0x1000);
		if (mem == 0) {
			say("cp: 0xF0000000 not mapped\n");
			return;
		}
		magic = CP_RD(mem, 0x0);
		tag = CP_RD(mem, 0x2a0);
		dram = CP_RD(mem, 0x2a4);
		ext = CP_RD(mem, 0x2a8);
		count = CP_RD(mem, 0x2ac);
		say("cp: 0xF0000000 +0: %#x %#x %#x %#x (TOC magic is 0x00434f54)\n",
		    magic, CP_RD(mem, 0x4), CP_RD(mem, 0x8), CP_RD(mem, 0xc));
		say("cp: 0xF00002A0: tag %#x (MEM is 0x4d454d00), dram %#x, ext %#x, count %#x\n",
		    tag, dram, ext, count);
		if (magic == 0x00434f54 || tag == 0x4d454d00)
			say("cp: the ABL left TOC/MEM at 0xF0000000 (preload present)\n");
		else if ((magic | tag) == 0)
			say("cp: the CP's first page is zero: no TOC/MEM preloaded (or unreadable as zero)\n");
		else
			say("cp: the CP's first page is neither TOC/MEM nor zero\n");
		say("cp: stage 1b done: read only; no SMC, no AP2CP_CFG\n");
		return;
	}
	if (level == 7) {
		thread_t thread;

		say("cp: stage 2a (TOC read via UFS) starts after UFS init; no writes\n");
		if (kernel_thread_start(cp_ufs_thread, NULL, &thread) == KERN_SUCCESS)
			thread_deallocate(thread);
		else
			say("cp: stage 2a: could not start the UFS probe thread\n");
		return;
	}
	if (level == 8) {
		static const struct { uint32_t off; const char *name; } areas[] = {
			{ 0x0, "TOC" }, { 0x200, "BOOT" }, { 0x10000, "MAIN" },
			{ 0x7300000, "NV_NORM" }, { 0x7380000, "NV_PROT" }, { 0x7900000, "VSS" },
		};

		say("cp: stage 1c (CP memory pages, read only): 0xF0000000 + offsets\n");
		for (uint32_t i = 0; i < sizeof(areas) / sizeof(areas[0]); i++) {
			vm_offset_t p = ml_io_map(0xF0000000ULL + areas[i].off, 0x1000);
			uint32_t nz = 0;

			if (p == 0) {
				say("cp: %s at %#llx: not mapped\n", areas[i].name, 0xF0000000ULL + areas[i].off);
				continue;
			}
			for (uint32_t w = 0; w < 1024; w++)
				nz += CP_RD(p, 4 * w) != 0;
			say("cp: %-8s at %#llx: first %#x %#x %#x %#x, nonzero words %u/1024\n", areas[i].name,
			    0xF0000000ULL + areas[i].off, CP_RD(p, 0), CP_RD(p, 4), CP_RD(p, 8), CP_RD(p, 12), nz);
		}
		say("cp: stage 1c done: read only; no writes, no SMC, no AP2CP_CFG\n");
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
