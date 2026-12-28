/*
 * The flashlight of the Motorola One Action (troika, Exynos 9610): the flash LED block of its Samsung S2MU106, address
 * 0x3D on i2c_1 (0x13840000). Only with boot-arg s2mu106_torch=N. docs/troika/PERIFERICOS.md
 *   1  the bus, and the block's registers read                                        (no register written)
 *   2  ... and the light on once for 2 s, at 50 mA a channel
 *   3  ... /dev/hakios-torch: a 32-bit level 0 to 1000 written (0 off), 30 s at a time at most
 * The chip is also the phone's charger: every write goes through put(), which takes the flash block's torch registers
 * alone (0x54, 0x57, 0x5C, 0x5D, 0x5E) and reads each back; one that does not read back ends all writing for the run.
 * No pin of the SoC is used (the device tree leaves FLED_EN unconnected); gpa2-1, the chip's interrupt, is not touched.
 * Android (leds-s2mu106.c of Motorola's kernel, read for facts, not copied) uses channels 1 and 2, default 50 mA.
 */
#include <kern/clock.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_time.h>
#include <mach/mach_types.h>
#include <miscfs/devfs/devfs.h>
#include <pexpert/pexpert.h>
#include <sys/conf.h>
#include <sys/hakios.input.h>
#include <sys/systm.h>
#include <sys/uio.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern kern_return_t thread_terminate(thread_t thread);
extern void delay(int usec);
extern void loader_log_line(const char *line);
void hakios_torch_init(void);
void hakios_torch_quiesce(void);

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

#define I2C_PA                  0x13840000UL    /* i2c_1 */
#define TOP_PA                  0x139B0000UL    /* gpp0: pins 2 and 3 are i2c1's, function 2 */
#define CHIP                    0x3D
#define IICCON                  0x00
#define IICSTAT                 0x04
#define IICDS                   0x0c
#define IICLC                   0x10
#define CON_ACKEN               (1u << 7)
#define CON_TXDIV_512           (1u << 6)
#define CON_IRQEN               (1u << 5)
#define CON_IRQPEND             (1u << 4)
#define STAT_MASTER_RX          (2u << 6)
#define STAT_MASTER_TX          (3u << 6)
#define STAT_START              (1u << 5)
#define STAT_TXRXEN             (1u << 4)
#define STAT_ARBITR             (1u << 3)
#define STAT_LASTBIT            (1u << 0)
#define LC_FILTER_ON            (1u << 2)
#define LC_SDA_DELAY5           (1u << 0)
#define BYTE_TIMEOUT_US         5000


/* ---- the flash block ---- */
#define FLED_STATUS1            0x14
#define FLED_CH1_CTRL1          0x54            /* [5:0] torch current, 10 mA a step from 10 mA */
#define FLED_CH2_CTRL1          0x57
#define FLED_CTRL0              0x5C            /* [5] EN_FLED_PRE */
#define FLED_CTRL1              0x5D            /* channel 1: [2:0] torch enable, 5 is on by register */
#define FLED_CTRL2              0x5E            /* channel 2 */
#define EN_PRE                  0x20
#define TORCH_EN                0x07
#define TORCH_ON                0x05
#define CODE_MAX                4               /* 50 mA a channel: Android's default, never more */
#define MAX_S                   30
#define HOT_C                   45

static vm_offset_t i2c, top;
static lck_mtx_t *bus_lock, *torch_lock;
static uint32_t scale = 3;
static struct {
	uint64_t transfers, errors;
	uint32_t last_error;
} stats;
static uint32_t lit;
static uint64_t lit_since;
static bool ready, broken;

static inline uint32_t
rd(vm_offset_t base, uint32_t off)
{
	return *(volatile uint32_t *)(base + off);
}

static inline void
wr(vm_offset_t base, uint32_t off, uint32_t v)
{
	*(volatile uint32_t *)(base + off) = v;
}

static uint32_t
bus_con(void)
{
	return CON_ACKEN | CON_TXDIV_512 | CON_IRQEN | (scale & 0xf);
}

static int
bus_wait(void)
{
	for (uint32_t us = 0; us < BYTE_TIMEOUT_US; us++) {
		if (rd(i2c, IICCON) & CON_IRQPEND) {
			return 0;
		}
		delay(1);
	}
	return 1;
}

static void
bus_stop(uint32_t mode)
{
	wr(i2c, IICSTAT, mode | STAT_TXRXEN);
	wr(i2c, IICCON, bus_con());
	for (uint32_t us = 0; us < BYTE_TIMEOUT_US && (rd(i2c, IICSTAT) & STAT_START); us++) {
		delay(1);
	}
}

/*
 * One register read: its address written, a repeated start, `rlen` bytes read. 0 or the step that failed: 1 the bus
 * busy, 2 no ACK of the address, 3 of the register, 4 of the read address, 5 a timeout, 6 the arbitration lost.
 */
static uint32_t
bus_read(uint8_t chip, uint8_t reg, uint8_t *r, uint32_t rlen)
{
	uint32_t error = 0, con = bus_con();

	lck_mtx_lock(bus_lock);
	stats.transfers++;
	for (uint32_t us = 0; us < BYTE_TIMEOUT_US && (rd(i2c, IICSTAT) & STAT_START); us++) {
		delay(1);
	}
	if (rd(i2c, IICSTAT) & STAT_START) {
		error = 1;
		goto out;
	}
	wr(i2c, IICSTAT, STAT_MASTER_TX | STAT_TXRXEN);
	wr(i2c, IICDS, (uint32_t)chip << 1);
	delay(1);
	wr(i2c, IICCON, con);
	wr(i2c, IICSTAT, STAT_MASTER_TX | STAT_START | STAT_TXRXEN);
	if (bus_wait()) {
		error = 5;
		goto stop_tx;
	}
	if (rd(i2c, IICSTAT) & STAT_ARBITR) {
		error = 6;
		goto stop_tx;
	}
	if (rd(i2c, IICSTAT) & STAT_LASTBIT) {
		error = 2;
		goto stop_tx;
	}
	wr(i2c, IICDS, reg);
	delay(1);
	wr(i2c, IICCON, con);
	if (bus_wait()) {
		error = 5;
		goto stop_tx;
	}
	if (rd(i2c, IICSTAT) & STAT_LASTBIT) {
		error = 3;
		goto stop_tx;
	}
	wr(i2c, IICDS, (uint32_t)chip << 1 | 1);
	delay(1);
	wr(i2c, IICSTAT, STAT_MASTER_RX | STAT_START | STAT_TXRXEN);
	wr(i2c, IICCON, con);
	if (bus_wait()) {
		error = 5;
		goto stop_rx;
	}
	if (rd(i2c, IICSTAT) & STAT_LASTBIT) {
		error = 4;
		goto stop_rx;
	}
	for (uint32_t i = 0; i < rlen; i++) {
		wr(i2c, IICCON, i + 1 == rlen ? con & ~CON_ACKEN : con);
		if (bus_wait()) {
			error = 5;
			goto stop_rx;
		}
		r[i] = (uint8_t)rd(i2c, IICDS);
	}
stop_rx:
	bus_stop(STAT_MASTER_RX);
	goto out;
stop_tx:
	bus_stop(STAT_MASTER_TX);
out:
	if (error != 0) {
		stats.errors++;
		stats.last_error = error;
	}
	lck_mtx_unlock(bus_lock);
	return error;
}

/* One register written: the chip's address, the register, the value. 0 or the step that failed (as bus_read). */
static uint32_t
bus_write(uint8_t chip, uint8_t reg, uint8_t value)
{
	uint32_t error = 0, con = bus_con();
	const uint8_t bytes[2] = { reg, value };

	lck_mtx_lock(bus_lock);
	stats.transfers++;
	for (uint32_t us = 0; us < BYTE_TIMEOUT_US && (rd(i2c, IICSTAT) & STAT_START); us++) {
		delay(1);
	}
	if (rd(i2c, IICSTAT) & STAT_START) {
		error = 1;
		goto out;
	}
	wr(i2c, IICSTAT, STAT_MASTER_TX | STAT_TXRXEN);
	wr(i2c, IICDS, (uint32_t)chip << 1);
	delay(1);
	wr(i2c, IICCON, con);
	wr(i2c, IICSTAT, STAT_MASTER_TX | STAT_START | STAT_TXRXEN);
	if (bus_wait()) {
		error = 5;
		goto stop;
	}
	if (rd(i2c, IICSTAT) & (STAT_ARBITR | STAT_LASTBIT)) {
		error = (rd(i2c, IICSTAT) & STAT_ARBITR) ? 6 : 2;
		goto stop;
	}
	for (unsigned i = 0; i < 2; i++) {
		wr(i2c, IICDS, bytes[i]);
		delay(1);
		wr(i2c, IICCON, con);
		if (bus_wait()) {
			error = 5;
			goto stop;
		}
		if (rd(i2c, IICSTAT) & STAT_LASTBIT) {
			error = 3;
			goto stop;
		}
	}
stop:
	bus_stop(STAT_MASTER_TX);
out:
	if (error != 0) {
		stats.errors++;
		stats.last_error = error;
	}
	lck_mtx_unlock(bus_lock);
	return error;
}

static bool
get(uint8_t reg, uint8_t *v)
{
	return bus_read(CHIP, reg, v, 1) == 0 || bus_read(CHIP, reg, v, 1) == 0;
}

static bool
put(uint8_t reg, uint8_t mask, uint8_t bits)
{
	uint8_t old = 0, back = 0;

	if (broken || (reg != FLED_CH1_CTRL1 && reg != FLED_CH2_CTRL1 && reg != FLED_CTRL0 && reg != FLED_CTRL1 &&
	    reg != FLED_CTRL2) || !get(reg, &old)) {
		return false;
	}
	uint8_t want = (uint8_t)((old & ~mask) | (bits & mask));
	if (bus_write(CHIP, reg, want) != 0 || !get(reg, &back) || (back & mask) != (want & mask)) {
		say("s2mu106 torch: register %#x did not take %#x (reads %#x): no more writes\n", reg, want, back);
		broken = true;
		return false;
	}
	return true;
}

static void
dark(void)
{
	/* off is tried even after a write failed */
	bool was = broken;

	broken = false;
	(void)put(FLED_CTRL1, TORCH_EN, 0);
	(void)put(FLED_CTRL2, TORCH_EN, 0);
	(void)put(FLED_CTRL0, EN_PRE, 0);
	broken = broken || was;
	lit = 0;
}

/* level 1 to 1000 to the current codes 0 to CODE_MAX (10 to 50 mA a channel) */
static bool
light(uint32_t level)
{
	if (level == 0) {
		dark();
		return true;
	}
	uint8_t code = (uint8_t)(level > 1000 ? CODE_MAX : level * CODE_MAX / 1000);

	if (!put(FLED_CH1_CTRL1, 0x3f, code) || !put(FLED_CH2_CTRL1, 0x3f, code) || !put(FLED_CTRL0, EN_PRE, EN_PRE) ||
	    !put(FLED_CTRL1, TORCH_EN, TORCH_ON) || !put(FLED_CTRL2, TORCH_EN, TORCH_ON)) {
		dark();
		return false;
	}
	lit = level;
	lit_since = mach_absolute_time();
	return true;
}

static bool
too_hot(void)
{
	int c = hakios_battery_temperature();

	return c != -273 && c > HOT_C;
}

static int
torch_write(__unused dev_t dev, struct uio *uio, __unused int ioflag)
{
	uint32_t level;
	int error = uiomove((caddr_t)&level, sizeof(level), uio);

	if (error != 0) {
		return error;
	}
	lck_mtx_lock(torch_lock);
	if (level != 0 && too_hot()) {
		dark();
		error = EBUSY;
	} else if (!light(level > 1000 ? 1000 : level)) {
		error = EIO;
	}
	lck_mtx_unlock(torch_lock);
	return error;
}

static int
torch_read(__unused dev_t dev, struct uio *uio, __unused int ioflag)
{
	uint32_t level = lit;

	return uiomove((caddr_t)&level, sizeof(level), uio);
}

static int
torch_open(__unused dev_t dev, __unused int flags, __unused int type, __unused struct proc *p)
{
	return 0;
}

static const struct cdevsw torch_cdevsw = {
	.d_open = torch_open, .d_close = torch_open, .d_read = torch_read, .d_write = torch_write,
	.d_ioctl = eno_ioctl, .d_stop = eno_stop, .d_reset = eno_reset, .d_select = eno_select,
	.d_mmap = eno_mmap, .d_strategy = eno_strat, .d_type = 0
};

static void
torch_thread(void *arg, __unused wait_result_t result)
{
	uint32_t steps = (uint32_t)(uintptr_t)arg;
	static const uint8_t regs[] = { FLED_STATUS1, FLED_CH1_CTRL1, FLED_CH2_CTRL1, FLED_CTRL0, FLED_CTRL1, FLED_CTRL2 };

	i2c = ml_io_map(I2C_PA, 0x1000);
	top = ml_io_map(TOP_PA, 0x1000);
	if (!i2c || !top) {
		goto out;
	}
	say("s2mu106 torch: 1: i2c1 IICCON %x IICSTAT %x; gpp0 CON %x\n", rd(i2c, IICCON), rd(i2c, IICSTAT), rd(top, 0));
	/* gpp0-2 and gpp0-3 to I2C, no pull */
	wr(top, 0, (rd(top, 0) & ~0xff00u) | 0x2200u);
	wr(top, 8, rd(top, 8) & ~0xff00u);
	wr(i2c, IICSTAT, 0);
	wr(i2c, IICLC, LC_FILTER_ON | LC_SDA_DELAY5);
	wr(i2c, IICCON, bus_con());
	wr(i2c, IICSTAT, STAT_TXRXEN);
	for (unsigned i = 0; i < sizeof(regs); i++) {
		uint8_t v = 0;

		if (!get(regs[i], &v)) {
			say("s2mu106 torch: 1: no answer at 0x%x (step %u)\n", CHIP, stats.last_error);
			goto out;
		}
		say("s2mu106 torch: 1: register %#x = %#x\n", regs[i], v);
	}
	if (steps < 2) {
		goto out;
	}
	ready = true;
	lck_mtx_lock(torch_lock);
	say("s2mu106 torch: 2: on for 2 s: %s\n", light(1000) ? "written" : "failed");
	lck_mtx_unlock(torch_lock);
	delay_for_interval(2000, NSEC_PER_MSEC);
	lck_mtx_lock(torch_lock);
	dark();
	lck_mtx_unlock(torch_lock);
	say("s2mu106 torch: 2: off\n");
	if (steps < 3) {
		goto out;
	}
	int major = cdevsw_add(-1, &torch_cdevsw);
	if (major < 0 || devfs_make_node(makedev(major, 0), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, "hakios-torch") == NULL) {
		say("s2mu106 torch: 3: no /dev/hakios-torch\n");
		goto out;
	}
	say("s2mu106 torch: 3: /dev/hakios-torch\n");
	for (;;) {
		delay_for_interval(100, NSEC_PER_MSEC);
		lck_mtx_lock(torch_lock);
		if (lit != 0) {
			uint64_t on_ns;

			absolutetime_to_nanoseconds(mach_absolute_time() - lit_since, &on_ns);
			if (on_ns / NSEC_PER_SEC >= MAX_S || too_hot()) {
				dark();
			}
		}
		lck_mtx_unlock(torch_lock);
	}
out:
	thread_terminate(current_thread());
}

void
hakios_torch_init(void)
{
	uint32_t steps = 0;
	thread_t thread;

	if (!PE_parse_boot_argn("s2mu106_torch", &steps, sizeof(steps)) || steps == 0) {
		return;
	}
	bus_lock = lck_mtx_alloc_init(lck_grp_alloc_init("hakios.torch_i2c", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	torch_lock = lck_mtx_alloc_init(lck_grp_alloc_init("hakios.torch", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	if (kernel_thread_start(torch_thread, (void *)(uintptr_t)steps, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}

void
hakios_torch_quiesce(void)
{
	/* (may run from an IPI with interrupts off: no lock) */
	if (ready) {
		ready = false;
		dark();
	}
}
