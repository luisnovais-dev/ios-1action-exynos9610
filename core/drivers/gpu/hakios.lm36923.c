/*
 * The Motorola One Action's backlight (troika, an LCD): the device tree has "backlight_i2c@36" on hsi2c@11D10000 (a USI of
 * CMGP, USI mode word 0x11C12004, SCL gpm2-0 and SDA gpm3-0, function 3, 400 kHz) and names no chip. Taken here to be a
 * TI LM36923 (three strings, 25 mA each, 11-bit brightness), which is NOT CONFIRMED on the phone: the log of step 2 says
 * what is there, and nothing is written to the chip before step 3. The panel (HX83112A) may drive the chip's PWM input
 * (DCS 51); in the chip's "PWM only" mode the registers written here are ignored, and the log says so.
 * Facts from TI's datasheet SNVSA30A; no code of another's.
 *   0x00 revision [3:0]   0x10 enable (bit 0 device, 1-3 strings)   0x11 [6:5] brightness mode (01: PWM only), [7]
 *   exponential mapping   0x18 brightness [2:0]   0x19 brightness [10:3] (the current changes when this is written)
 *   0x1F fault flags
 *
 * Only with boot-arg lcd_bl=:
 *   1  read the USI's mode word and the two pins' CON; the I2C controller is not touched
 *   2  also the two pins taken for the bus (the boot loader leaves them GPIO outputs: test 14, CON 1 and 1), the
 *      controller set up and the chip's registers read; nothing written to the chip
 *   3  also the brightness taken (0x18 and 0x19 only), through hakios.backlight.cpp
 * lcd_bl_level=0..255 sets one level at start (step 3). The ceiling is the lower of the code the boot loader left and
 * lcd_bl_max percent of full scale (default 60, never above 80); level 0 is not dark but 1/50 of the ceiling, so that the
 * screen stays readable: nothing here turns the backlight off.
 */
#include <kern/locks.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <sys/hakios.exynos_hsi2c.h>
#include <sys/systm.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
extern kern_return_t kernel_thread_start(thread_continue_t continuation, void *parameter, thread_t *new_thread);
extern void thread_deallocate(thread_t thread);
int hakios_panel_register(const char *name, int (*set)(int level));
void hakios_lm36923_init(void);
int hakios_lm36923_power(int on);

#define CHIP            0x36
#define USI_MODE_PA     0x11C12004UL
#define PINCTRL_PA      0x11C20000UL
#define GPM2_CON        0x40            /* 0x20 a bank; CON +0, DAT +4, PUD +8 */
#define GPM3_CON        0x60

#define REG_REVISION    0x00
#define REG_ENABLE      0x10
#define REG_CONTROL     0x11
#define REG_LSB         0x18
#define REG_MSB         0x19
#define REG_FAULT       0x1F
#define CODE_MAX        2047u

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

static struct hakios_hsi2c bus = {
	.name = "lm36923",
	.regs_pa = 0x11D10000,
	.ipclk_mhz = 200,
	.bus_hz = 100000,       /* the device tree says 400 kHz */
};
static lck_mtx_t *lock;
static uint32_t ceiling;
static bool ready;                      /* step 3 reached: the chip answered as expected */

/* pin 0 of gpm2 and of gpm3 to function 3 with no pull, as the device tree's hsi2c3-bus says */
static void
pins_set(vm_offset_t pins)
{
	for (int i = 0; i < 2; i++) {
		volatile uint32_t *con = (volatile uint32_t *)(pins + (i == 0 ? GPM2_CON : GPM3_CON));
		uint32_t was = con[0];

		con[0] = (was & ~0xfu) | 3u;
		con[2] &= ~0xfu;        /* PUD */
		say("lm36923: gpm%d CON %08x -> %08x, PUD %08x, DAT %08x\n", i + 2, was, con[0], con[2], con[1]);
	}
}

static int
read_reg(uint8_t reg, uint8_t *value)
{
	return hakios_hsi2c_read_reg(&bus, CHIP, reg, value, 1) ? EIO : 0;
}

static int
write_reg(uint8_t reg, uint8_t value)
{
	uint8_t w[2] = { reg, value };

	return hakios_hsi2c_message(&bus, CHIP, false, w, 2, true) ? EIO : 0;
}

/* level 0-255 (hakios_panel_brightness) to a code between ceiling / 50 and ceiling; the LSBs first */
static int
set_level(int level)
{
	uint32_t floor = ceiling / 50 ? ceiling / 50 : 1;
	uint32_t code;
	int error;

	level = level < 0 ? 0 : level > 255 ? 255 : level;
	code = floor + ((ceiling - floor) * (uint32_t)level + 127) / 255;
	lck_mtx_lock(lock);
	error = write_reg(REG_LSB, (uint8_t)(code & 7));
	if (error == 0) {
		error = write_reg(REG_MSB, (uint8_t)(code >> 3));
	}
	lck_mtx_unlock(lock);
	if (error != 0) {
		say("lm36923: level %d (code %u) NOT SENT\n", level, code);
	}
	return error;
}

/*
 * The light off and on (hakios.hx83112a.c, as iOS turns its screen off): the enable register's device bit (0x10 bit 0)
 * alone; the strings and the brightness code stay, so it comes back at the level it had.
 */
int
hakios_lm36923_power(int on)
{
	uint8_t enable = 0;
	int error;

	if (!ready) {
		return ENODEV;
	}
	lck_mtx_lock(lock);
	error = read_reg(REG_ENABLE, &enable);
	if (error == 0) {
		error = write_reg(REG_ENABLE, on ? (uint8_t)(enable | 1) : (uint8_t)(enable & ~1));
	}
	lck_mtx_unlock(lock);
	return error;
}

static void
bring_up(void *argument, __unused wait_result_t result)
{
	static const uint8_t regs[] = { 0x00, 0x10, 0x11, 0x12, 0x13, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1E, 0x1F };
	uint32_t step = (uint32_t)(uintptr_t)argument, percent = 60, level = 0, boot_code;
	uint8_t value[sizeof(regs)], enable = 0, control = 0, lsb = 0, msb = 0, fault = 0;
	vm_offset_t usi = ml_io_map(USI_MODE_PA & ~0xfffUL, 0x1000), pins = ml_io_map(PINCTRL_PA, 0x1000);

	if (!usi || !pins) {
		say("lm36923: cannot map the USI's mode word or the pins\n");
		return;
	}
	uint32_t mode = *(volatile uint32_t *)(usi + (USI_MODE_PA & 0xfff));

	say("lm36923: step %u: USI mode %x (4 is I2C), gpm2 CON %08x, gpm3 CON %08x (pin 0 of each: 3 is this bus)\n", step,
	    mode, *(volatile uint32_t *)(pins + GPM2_CON), *(volatile uint32_t *)(pins + GPM3_CON));
	if (step < 2) {
		return;
	}
	if ((mode & 7) != 4) {
		say("lm36923: the USI is not left an I2C by the boot loader: the controller is not touched\n");
		return;
	}
	pins_set(pins);
	if (!hakios_hsi2c_map(&bus, say)) {
		return;
	}
	hakios_hsi2c_reset(&bus);
	for (unsigned k = 0; k < sizeof(regs); k++) {
		if (read_reg(regs[k], &value[k]) != 0) {
			say("lm36923: register %02x cannot be read (error %x): given up\n", regs[k], bus.last_error);
			return;
		}
		say("lm36923: register %02x = %02x\n", regs[k], value[k]);
	}
	if (step < 3) {
		return;
	}
	if (read_reg(REG_ENABLE, &enable) || read_reg(REG_CONTROL, &control) || read_reg(REG_LSB, &lsb) ||
	    read_reg(REG_MSB, &msb) || read_reg(REG_FAULT, &fault)) {
		return;
	}
	boot_code = (uint32_t)msb << 3 | (lsb & 7);
	if (!(enable & 1) || (fault & 0x1f) || boot_code == 0 || (value[0] & 0xf0)) {
		say("lm36923: not as expected (enable %02x, faults %02x, code %u, revision %02x): nothing written\n", enable,
		    fault, boot_code, value[0]);
		return;
	}
	if (((control >> 5) & 3) == 1) {
		say("lm36923: brightness mode PWM only (control %02x): the registers are ignored, nothing written\n", control);
		return;
	}
	(void)PE_parse_boot_argn("lcd_bl_max", &percent, sizeof(percent));
	percent = percent < 1 ? 1 : percent > 80 ? 80 : percent;
	ceiling = CODE_MAX * percent / 100;
	ceiling = ceiling > boot_code ? boot_code : ceiling;
	say("lm36923: the boot loader's code %u, control %02x (%s mapping, mode %u): ceiling %u of %u\n", boot_code, control,
	    (control & 0x80) ? "exponential" : "linear", (control >> 5) & 3, ceiling, CODE_MAX);
	if (PE_parse_boot_argn("lcd_bl_level", &level, sizeof(level))) {
		say("lm36923: lcd_bl_level=%u: %s\n", level, set_level((int)(level > 255 ? 255 : level)) ? "failed" : "set");
	}
	ready = true;
	(void)hakios_panel_register("lm36923", set_level);
}

void
hakios_lm36923_init(void)
{
	uint32_t step = 0;
	thread_t thread;

	if (!PE_parse_boot_argn("lcd_bl", &step, sizeof(step)) || step == 0) {
		return;
	}
	lock = lck_mtx_alloc_init(lck_grp_alloc_init("lm36923", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	if (kernel_thread_start(bring_up, (void *)(uintptr_t)step, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
