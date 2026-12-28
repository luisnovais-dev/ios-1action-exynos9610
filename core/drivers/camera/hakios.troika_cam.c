/*
 * The Motorola One Action's cameras (troika, Exynos 9610), stage 1: does each sensor answer. One at a time: its supplies,
 * reset and master clock on, its identity registers READ over I2C, everything off again. No frame, no ISP, nothing
 * written to a sensor. Only with boot-arg tcam=N; docs/troika/CAMERAS.md has where each fact came from.
 *
 *   tcam=1   read only: the pins of the four sensors and the clocks' registers
 *   tcam=2   also each sensor of tcam_mask (bit 0 wide 12a10, 1 front 12a10ff, 2 main 16885c; default 7) powered and
 *            asked for its identity
 * The fourth sensor (S5K5E9, depth) takes two supplies from the PMIC's LDOs and is not tried here.
 *
 * From this phone's device tree (the fimc-is sensor modules, the pinctrl groups, the hsi2c nodes) and the power order of
 * Motorola's kernel module files (GPL: read for the order and delays, not copied).
 *   I2C      HSI2C "CAMI2C" 0-3 of PERI: 0x138A0000 (wide, address 0x36), 0x138B0000 (front, 0x10), 0x138C0000
 *            (main, 0x10); pins gpc0-0/1, 2/3, 4/5, function 2
 *   MCLK     CMU_TOP's CIS_CLK0-2: mux 0x1008+4n (0: the 26 MHz oscillator), divider 0x1810+4n, gate 0x2010+4n; out on
 *            gpc2-n, function 2
 *   supplies switched by pins (high on); iovdd, gpg2-5, is shared by all
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/hakios.exynos_hsi2c.h>
#include <sys/hakios.input.h>
#include <sys/systm.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
extern kern_return_t thread_terminate(thread_t thread);

static int say(const char *format, ...) __printflike(1, 2);

static int
say(const char *format, ...)
{
	char line[300];
	va_list list;

	va_start(list, format);
	vsnprintf(line, sizeof(line), format, list);
	va_end(list);
	loader_log_line(line);
	return printf("%s", line);
}

#define TOP_PINS_PA     0x139B0000UL
#define CMGP_PINS_PA    0x11C20000UL
#define CMU_TOP_PA      0x12100000UL
#define CMU_PERI_PA     0x10030000UL

#define GPC0            0x060
#define GPC1            0x080
#define GPC2            0x0a0
#define GPG2            0x100
#define GPM24           0x300           /* of the CMGP block */

/* a pin: in the CMGP block or TOP's, its bank's offset, its number */
struct pin {
	bool cmgp;
	uint16_t bank;
	uint8_t n;
};

struct sensor {
	const char *name;
	uint8_t addr, mclk, sda_pin;    /* the CIS_CLK channel; the first of its two gpc0 pins */
	struct pin reset, avdd, dvdd;
	struct hakios_hsi2c bus;
};

#define BUS(n, gip, gpclk, q) { .name = "tcam-i2c" #n, .regs_pa = 0x138A0000 + n * 0x10000, .cmu_pa = CMU_PERI_PA,    \
	.cmu_size = 0x4000, .gates = { gip, gpclk }, .ngates = 2, .qch = q, .div = 0x1800, .mux = 0x0100,                  \
	.ipclk_mhz = 200, .bus_hz = 100000 }

static struct sensor sensors[] = {
	{ "OV12A10 (wide, rear)", 0x36, 0, 0, { false, GPC1, 0 }, { false, GPG2, 6 }, { false, GPG2, 4 },
	  BUS(0, 0x2028, 0x202c, 0x3008) },
	{ "OV12A10FF (front)", 0x10, 1, 2, { false, GPC1, 3 }, { false, GPG2, 3 }, { false, GPG2, 4 },
	  BUS(1, 0x2030, 0x2034, 0x300c) },
	{ "OV16885C (main, rear)", 0x10, 2, 4, { false, GPC1, 2 }, { true, GPM24, 0 }, { false, GPG2, 7 },
	  BUS(2, 0x2038, 0x203c, 0x3010) },
};
static const struct pin iovdd = { false, GPG2, 5 };

static vm_offset_t top, cmgp, cmutop;

static inline uint32_t
rd(vm_offset_t a)
{
	return *(volatile uint32_t *)a;
}

static inline void
wr(vm_offset_t a, uint32_t v)
{
	*(volatile uint32_t *)a = v;
}

static void
sleep_ms(uint32_t ms)
{
	delay_for_interval(ms, NSEC_PER_MSEC);
}

static void
field(vm_offset_t reg, unsigned n, uint32_t v)
{
	wr(reg, (rd(reg) & ~(0xfu << (4 * n))) | v << (4 * n));
}

static vm_offset_t
bank(struct pin p)
{
	return (p.cmgp ? cmgp : top) + p.bank;
}

/* CON 1 (output) after DAT, so that the pin comes up at the level wanted */
static void
output(struct pin p, bool high)
{
	vm_offset_t b = bank(p);

	wr(b + 4, high ? rd(b + 4) | (1u << p.n) : rd(b + 4) & ~(1u << p.n));
	field(b, p.n, 1);
}

static void
power_off(struct sensor *s)
{
	struct pin mclk = { false, GPC2, s->mclk };

	output(mclk, false);
	output(s->reset, false);
	output(iovdd, false);
	output(s->dvdd, false);
	output(s->avdd, false);
	wr(cmutop + 0x2010 + 4 * s->mclk, (rd(cmutop + 0x2010 + 4 * s->mclk) | (1u << 20)) & ~(1u << 21));
}

static void
probe(struct sensor *s)
{
	static const uint16_t regs[] = { 0x0000, 0x0001, 0x300a, 0x300b, 0x300c };
	struct pin mclk = { false, GPC2, s->mclk };
	uint8_t id[5] = { 0 };
	uint32_t errors = 0;

	if (!hakios_hsi2c_map(&s->bus, say)) {
		return;
	}
	output(s->reset, false);
	output(s->avdd, true);
	output(s->dvdd, true);
	output(iovdd, true);
	sleep_ms(2);
	output(s->reset, true);
	sleep_ms(8);
	/* 26 MHz from the oscillator, undivided, and out on the pin */
	wr(cmutop + 0x1008 + 4 * s->mclk, 0);
	wr(cmutop + 0x1810 + 4 * s->mclk, 0);
	wr(cmutop + 0x2010 + 4 * s->mclk, rd(cmutop + 0x2010 + 4 * s->mclk) | (1u << 20) | (1u << 21));
	field(bank(mclk), mclk.n, 2);
	sleep_ms(10);

	hakios_hsi2c_power(&s->bus);
	for (int i = 0; i < 2; i++) {
		field(top + GPC0, s->sda_pin + i, 2);
		field(top + GPC0 + 8, s->sda_pin + i, 0);
	}
	hakios_hsi2c_reset(&s->bus);
	for (unsigned k = 0; k < sizeof(regs) / sizeof(regs[0]); k++) {
		uint8_t a[2] = { regs[k] >> 8, regs[k] & 0xff };
		uint32_t e = hakios_hsi2c_message(&s->bus, s->addr, false, a, 2, false);

		e = e ? e : hakios_hsi2c_message(&s->bus, s->addr, true, &id[k], 1, true);
		if (e != 0) {
			errors++;
		}
	}
	say("tcam: 2: %s at %02x: 0000=%02x%02x 300a=%02x%02x%02x, %u of 5 reads failed (last error %x)\n", s->name, s->addr,
	    id[0], id[1], id[2], id[3], id[4], errors, s->bus.last_error);
	power_off(s);
}

static void
tcam_thread(void *argument, __unused wait_result_t result)
{
	uint32_t step = (uint32_t)(uintptr_t)argument, mask = 7;
	vm_offset_t pins_top = ml_io_map(TOP_PINS_PA, 0x1000), pins_cmgp = ml_io_map(CMGP_PINS_PA, 0x1000);

	cmutop = ml_io_map(CMU_TOP_PA, 0x3000);
	top = pins_top;
	cmgp = pins_cmgp;
	if (!top || !cmgp || !cmutop) {
		say("tcam: a block could not be mapped\n");
		return;
	}
	say("tcam: 1: gpc0 CON %08x, gpc1 CON %08x DAT %x, gpc2 CON %08x DAT %x, gpg2 CON %08x DAT %x, gpm24 CON %08x DAT %x\n",
	    rd(top + GPC0), rd(top + GPC1), rd(top + GPC1 + 4), rd(top + GPC2), rd(top + GPC2 + 4), rd(top + GPG2),
	    rd(top + GPG2 + 4), rd(cmgp + GPM24), rd(cmgp + GPM24 + 4));
	for (int i = 0; i < 3; i++) {
		say("tcam: 1: CIS_CLK%d: mux %x, divider %x, gate %x\n", i, rd(cmutop + 0x1008 + 4 * i),
		    rd(cmutop + 0x1810 + 4 * i), rd(cmutop + 0x2010 + 4 * i));
	}
	if (step < 2) {
		return;
	}
	PE_parse_boot_argn("tcam_mask", &mask, sizeof(mask));
	for (unsigned i = 0; i < sizeof(sensors) / sizeof(sensors[0]); i++) {
		if (mask & (1u << i)) {
			probe(&sensors[i]);
			sleep_ms(50);
		}
	}
}

void
hakios_troika_cam_init(void)
{
	uint32_t step = 0;
	thread_t thread;

	if (!PE_parse_boot_argn("tcam", &step, sizeof(step)) || step == 0) {
		return;
	}
	if (kernel_thread_start(tcam_thread, (void *)(uintptr_t)step, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
