/*
 * The flashlight of the Motorola One Action (troika, Exynos 9610): the flash LED block of its Samsung S2MU106, address
 * 0x3D on i2c_1 (0x13840000). Only with boot-arg s2mu106_torch=N. docs/troika/PERIFERICOS.md
 *   1  the bus, and the block's registers read                                        (no register written)
 *   2  ... and the light on once for 2 s, at 50 mA a channel
 *   3  ... /dev/hakios-torch: a 32-bit level 0 to 1000 written (0 off), 30 s at a time at most
 * The chip is also the phone's charger, on the bus the battery's driver reads the cable from: the transfers are made
 * there (hakios_s2mu106_flash(), drivers/power/hakios.s2mu106.c), which writes the flash block's torch registers alone
 * and reads each back; a write that fails ends all writing for the run. Needs s2mu106=1.
 * No pin of the SoC is used (the device tree leaves FLED_EN unconnected); gpa2-1, the chip's interrupt, is not touched.
 * Android (leds-s2mu106.c of Motorola's kernel, GPL-2.0, read for facts, not copied) uses channels 1 and 2, default
 * 50 mA, and puts FLED_CTRL0 in SYS mode before a torch by register (AUTO again when off): so does light().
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

/* ---- the flash block ---- */
#define FLED_STATUS1            0x14
#define FLED_CH1_CTRL1          0x54            /* [4:0] torch current, 10 mA a step from 10 mA */
#define FLED_CH2_CTRL1          0x57
#define FLED_CTRL0              0x5C            /* [7:6] operating mode (3 SYS, by register; 0 AUTO), [5] EN_FLED_PRE */
#define FLED_CTRL1              0x5D            /* channel 1: [2:0] torch enable, 5 is on by register */
#define FLED_CTRL2              0x5E            /* channel 2 */
#define EN_PRE                  0x20
#define MODE_SYS                0xC0            /* Android sets SYS before a torch by register, AUTO when off */
#define MODE_MASK               0xE0            /* the mode and EN_FLED_PRE together */
#define TORCH_EN                0x07
#define TORCH_ON                0x05
#define CODE_MAX                4               /* 50 mA a channel: Android's default, never more */
#define MAX_S                   30
#define HOT_C                   45

static lck_mtx_t *torch_lock;
static uint32_t lit;
static uint64_t lit_since;
static bool ready, broken;      /* ready: set by the thread, read at the run's end (release/acquire) */

static bool
get(uint8_t reg, uint8_t *v)
{
	return hakios_s2mu106_flash(reg, 0, 0, v);
}

static bool
put(uint8_t reg, uint8_t mask, uint8_t bits)
{
	uint8_t back = 0;

	if (broken) {
		return false;
	}
	if (!hakios_s2mu106_flash(reg, mask, bits, &back)) {
		say("s2mu106 torch: register %#x did not take %#x (reads %#x): no more writes\n", reg, bits, back);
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
	(void)put(FLED_CTRL0, MODE_MASK, 0);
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

	if (!put(FLED_CH1_CTRL1, 0x1f, code) || !put(FLED_CH2_CTRL1, 0x1f, code) ||
	    !put(FLED_CTRL0, MODE_MASK, MODE_SYS | EN_PRE) ||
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
	uint32_t level = 0;
	int error;

	if (uio_resid(uio) < (user_ssize_t)sizeof(level)) {
		return EINVAL;          /* a short write would leave part of the level uninitialised */
	}
	error = uiomove((caddr_t)&level, sizeof(level), uio);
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

	/* the battery's driver sets the bus up (s2mu106=1): 10 s for it */
	for (unsigned i = 0; i < 100 && !get(FLED_STATUS1, NULL); i++) {
		delay_for_interval(100, NSEC_PER_MSEC);
	}
	for (unsigned i = 0; i < sizeof(regs); i++) {
		uint8_t v = 0;

		if (!get(regs[i], &v)) {
			say("s2mu106 torch: 1: register %#x not read (s2mu106=1 and its cable bus?)\n", regs[i]);
			goto out;
		}
		say("s2mu106 torch: 1: register %#x = %#x\n", regs[i], v);
	}
	if (steps < 2) {
		goto out;
	}
	__atomic_store_n(&ready, true, __ATOMIC_RELEASE);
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
	torch_lock = lck_mtx_alloc_init(lck_grp_alloc_init("hakios.torch", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	if (kernel_thread_start(torch_thread, (void *)(uintptr_t)steps, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}

void
hakios_torch_quiesce(void)
{
	/* (may run from an IPI with interrupts off: no lock) */
	if (__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) {
		__atomic_store_n(&ready, false, __ATOMIC_RELEASE);
		hakios_s2mu106_flash_off();
	}
}
