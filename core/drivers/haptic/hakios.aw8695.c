/*
 * The vibration motor of the Motorola One Action (troika, Exynos 9610): an Awinic AW8695 driving an LRA, address 0x5A on
 * hsi2c_6 (0x11D40000, CMGP's USI02; SCL gpm8-0, SDA gpm9-0), its reset on gpa2-5 (active low). From Motorola's device
 * tree and drivers/misc/aw8695_haptic of its kernel (GPL-2.0-or-later, read for facts, not copied). Only with
 * boot-arg aw8695=N
 * (not "vib=", which drives the A50's pin: here that is another chip's interrupt):
 *   1  the reset released, the chip's ID read (0x95)
 *   2  ... and one 200 ms buzz, closed loop, boost bypassed, at Android's drive level (112)
 *   3  ... /dev/hakios-haptic: the motor runs while iOS's Actuator plays, 2 s at a time at most
 * gpa2-7 (its interrupt) is not touched. Compiled only: nothing here has run on the phone. docs/troika/PERIFERICOS.md
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_time.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <miscfs/devfs/devfs.h>
#include <sys/systm.h>
#include <sys/conf.h>
#include <sys/hakios.exynos_hsi2c.h>
#include <sys/uio.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern kern_return_t thread_terminate(thread_t thread);
extern void delay(int usec);
extern void loader_log_line(const char *line);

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

void hakios_haptic_init(void);
void hakios_haptic_quiesce(void);
void hakios_haptic_pretend(uint32_t peak);

#define CHIP            0x5A
#define CHIP_ID         0x95
#define REG_ID          0x00
#define REG_SYSCTRL     0x04            /* [3:2] play mode (2 continuous), [1] boost, [0] standby */
#define REG_GO          0x05
#define REG_DATCTRL     0x2B
#define REG_CONT_CTRL   0x48
#define REG_F_PRE_H     0x49
#define REG_TD_H        0x4B
#define REG_TSET        0x4D
#define REG_ZC_THRSH_H  0x72
#define REG_BEMF_VTHH_H 0x74
#define REG_BEMF_NUM    0x78
#define REG_TIME_NZC    0x7A
#define REG_DRV_LVL     0x7B
#define REG_DRV_LVL_OV  0x7C
#define DRV_LVL         112             /* the device tree's cont_drv_lvl (and _ov): never more */
#define F0_PRE          2350            /* 235.0 Hz, the vendor driver's compiled-in motor (LRA_0832); the loop follows it */
#define ALIVE_PA        0x11850000UL
#define GPA2            0x060
#define RESET_PIN       5
#define CMGP_GPIO_PA    0x11C20000UL
#define GPM8            0x100
#define GPM9            0x120
#define ACTIVE_US       30000
#define SILENT_BELOW    256
#define VIB_MAX_MS      2000

static struct hakios_hsi2c bus = {
	.name = "aw8695",
	.regs_pa = 0x11D40000,
	.usi_mode_pa = 0x11C12020,              /* SYSREG_CMGP: usi_2_cmgp */
	.cmu_pa = 0x11C00000, .cmu_size = 0x4000,
	.gates = { 0x2088, 0x208c, 0x2050 }, .ngates = 3,   /* USI_CMGP02 IPCLK, PCLK, its reset synchronizer */
	.qch = 0x304c, .div = 0x1810, .mux = 0x1010,
	.ipclk_mhz = 200, .bus_hz = 400000,
};

static vm_offset_t alive, cmgp;
static uint64_t heard_us;               /* written by a write/pretend, read by the thread: release/acquire */
static bool leaving, ready;             /* ready: set by the thread, read at the run's end: release/acquire */
static bool broken;

static uint64_t
now_us(void)
{
	uint64_t ns;

	absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
	return ns / NSEC_PER_USEC;
}

static void
reset_pin(bool released)
{
	volatile uint32_t *con = (volatile uint32_t *)(alive + GPA2);

	con[1] = released ? (con[1] | (1u << RESET_PIN)) : (con[1] & ~(1u << RESET_PIN));
	con[0] = (con[0] & ~(0xfu << (4 * RESET_PIN))) | (1u << (4 * RESET_PIN));
}

static void
put(uint8_t reg, uint8_t v)
{
	uint8_t m[2] = { reg, v };

	if (!broken && hakios_hsi2c_message(&bus, CHIP, false, m, 2, true) != 0) {
		say("aw8695: register %#x not written: no more writes\n", reg);
		broken = true;
	}
}

static uint8_t
get(uint8_t reg)
{
	uint8_t v = 0;

	if (!broken && hakios_hsi2c_read_reg(&bus, CHIP, reg, &v, 1) != 0) {
		broken = true;
	}
	return v;
}

static void
bits(uint8_t reg, uint8_t mask, uint8_t v)
{
	put(reg, (uint8_t)((get(reg) & ~mask) | (v & mask)));
}

/* Android's continuous mode (aw8695_haptic_cont), ending in GO */
static void
motor_on(void)
{
	uint32_t f0 = 1000000000u / (F0_PRE * 260u);

	bits(REG_SYSCTRL, 0x0f, 0x08);          /* continuous, boost bypassed, active */
	put(REG_F_PRE_H, (uint8_t)(f0 >> 8));
	put(REG_F_PRE_H + 1, (uint8_t)f0);
	bits(REG_DATCTRL, 0xe0, 0xe0);          /* the low-pass filter on, at 1000 Hz, as Android sets it */
	bits(REG_CONT_CTRL, 0xff, 0x89);        /* zero-cross detect, by GO, closed loop, auto brake; the rest as Android */
	put(REG_TD_H, 0x00);
	put(REG_TD_H + 1, 0x73);                /* the LRA_0832 drive time, with F0_PRE above */
	put(REG_TSET, 0x12);
	put(REG_ZC_THRSH_H, 0x0f);
	put(REG_ZC_THRSH_H + 1, 0xf1);
	put(REG_BEMF_VTHH_H, 0x10);
	put(REG_BEMF_VTHH_H + 1, 0x08);
	put(REG_BEMF_VTHH_H + 2, 0x03);
	put(REG_BEMF_VTHH_H + 3, 0xf8);
	bits(REG_BEMF_NUM, 0x0f, 3);            /* brake periods, as Android */
	put(REG_TIME_NZC, 0x23);
	put(REG_DRV_LVL, DRV_LVL);
	put(REG_DRV_LVL_OV, DRV_LVL);
	bits(REG_GO, 0x01, 0x01);
}

static void
motor_off(void)
{
	bits(REG_GO, 0x01, 0);
	delay(5000);
	bits(REG_SYSCTRL, 0x01, 0x01);          /* standby */
}

static int
vib_write(__unused dev_t dev, struct uio *uio, __unused int ioflag)
{
	int16_t samples[256];
	int error = 0;

	while (uio_resid(uio) >= 2) {
		user_ssize_t n = uio_resid(uio);

		n = (n > (user_ssize_t)sizeof(samples) ? (user_ssize_t)sizeof(samples) : n) & ~(user_ssize_t)1;
		if ((error = uiomove((caddr_t)samples, (int)n, uio)) != 0) {
			break;
		}
		for (unsigned i = 0; i < n / 2; i++) {
			if (samples[i] > SILENT_BELOW || samples[i] < -SILENT_BELOW) {
				__atomic_store_n(&heard_us, now_us(), __ATOMIC_RELEASE);
				break;
			}
		}
	}
	return error;
}

static int
vib_open(__unused dev_t dev, __unused int flags, __unused int type, __unused struct proc *p)
{
	return 0;
}

static const struct cdevsw vib_cdevsw = {
	.d_open = vib_open, .d_close = vib_open, .d_read = eno_rdwrt, .d_write = vib_write,
	.d_ioctl = eno_ioctl, .d_stop = eno_stop, .d_reset = eno_reset, .d_select = eno_select,
	.d_mmap = eno_mmap, .d_strategy = eno_strat, .d_type = 0
};

static void
vib_thread(void *arg, __unused wait_result_t result)
{
	uint32_t steps = (uint32_t)(uintptr_t)arg;
	uint64_t on_since = 0, rest_until = 0;

	alive = ml_io_map(ALIVE_PA, 0x1000);
	cmgp = ml_io_map(CMGP_GPIO_PA, 0x1000);
	if (!alive || !cmgp || !hakios_hsi2c_map(&bus, say)) {
		goto out;
	}
	hakios_hsi2c_power(&bus);
	/* gpm8-0 and gpm9-0 to function 2 (I2C), no pull: two banks, so not the bus's pins_pa */
	*(volatile uint32_t *)(cmgp + GPM8) = (*(volatile uint32_t *)(cmgp + GPM8) & ~0xfu) | 2u;
	*(volatile uint32_t *)(cmgp + GPM9) = (*(volatile uint32_t *)(cmgp + GPM9) & ~0xfu) | 2u;
	*(volatile uint32_t *)(cmgp + GPM8 + 8) &= ~0xfu;
	*(volatile uint32_t *)(cmgp + GPM9 + 8) &= ~0xfu;
	hakios_hsi2c_reset(&bus);
	reset_pin(false);
	delay(2000);
	reset_pin(true);
	delay(5000);
	uint8_t id = 0;

	for (unsigned retry = 0; retry < 5; retry++) {
		broken = false;
		id = get(REG_ID);
		if (!broken) {
			break;
		}
		delay(2000);
	}
	say("aw8695: 1: ID %#x (%s)\n", id, broken ? "no answer" : id == CHIP_ID ? "an AW8695" : "not the AW8695");
	if (broken || id != CHIP_ID || steps < 2) {
		goto out;
	}
	put(REG_ID, 0xAA);                      /* soft reset */
	delay(2000);
	__atomic_store_n(&ready, true, __ATOMIC_RELEASE);
	say("aw8695: 2: a 200 ms buzz\n");
	motor_on();
	delay_for_interval(200, NSEC_PER_MSEC);
	motor_off();
	say("aw8695: 2: stopped (%s)\n", broken ? "a write failed" : "ok");
	if (steps < 3 || broken) {
		goto out;
	}
	int major = cdevsw_add(-1, &vib_cdevsw);
	if (major < 0 || devfs_make_node(makedev(major, 0), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, "hakios-haptic") == NULL) {
		say("aw8695: 3: no /dev/hakios-haptic\n");
		goto out;
	}
	say("aw8695: 3: /dev/hakios-haptic\n");
	while (!__atomic_load_n(&leaving, __ATOMIC_ACQUIRE) && !broken) {
		uint64_t now = now_us();
		uint64_t heard = __atomic_load_n(&heard_us, __ATOMIC_ACQUIRE);
		bool want = heard != 0 && now - heard < ACTIVE_US && now >= rest_until;

		if (want && on_since == 0) {
			motor_on();
			on_since = now;
		} else if (on_since != 0 && (!want || now - on_since >= VIB_MAX_MS * 1000ULL)) {
			if (want) {
				rest_until = now + (now - on_since);
			}
			motor_off();
			on_since = 0;
		}
		delay_for_interval(4, NSEC_PER_MSEC);
	}
out:
	/* a chip that stopped answering is held in reset, which stops its motor */
	if (broken && ready) {
		reset_pin(false);
	}
	thread_terminate(current_thread());
}

void
hakios_haptic_init(void)
{
	uint32_t steps = 0;
	thread_t thread;

	if (!PE_parse_boot_argn("aw8695", &steps, sizeof(steps)) || steps == 0) {
		return;
	}
	if (kernel_thread_start(vib_thread, (void *)(uintptr_t)steps, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}

void
hakios_haptic_quiesce(void)
{
	__atomic_store_n(&leaving, true, __ATOMIC_RELEASE);
	/* (may run from an IPI: the pin only, which stops the motor) */
	if (__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) {
		reset_pin(false);
	}
}

void
hakios_haptic_pretend(uint32_t peak)
{
	if (peak > SILENT_BELOW) {
		__atomic_store_n(&heard_us, now_us(), __ATOMIC_RELEASE);
	}
}
