/*
 * The two audio chips of the Motorola One Action (troika, Exynos 9610), looked at and left in reset: no sound is made
 * here, and nothing drives the speaker. From Motorola's device tree (exynos9609-robusta2_common.dtsi):
 *   CS35L41, the speaker's amplifier   spi_6 0x13900000 (SPI0: gpp2-0..3), reset gpg3-3
 *   CS47L35, the codec                 spi_9 0x13940000 (SPI2: gpc1-4..7), reset gpg3-2, enable gpg1-1
 * The amplifier is fed by the codec's AIF2, not by the SoC: a speaker needs ABOX to the codec, the codec, then the
 * amplifier. Both take their 1.8 V from the PMIC's LDO42 (VA and AVDD/DBVDD1/DBVDD2/CPVDD1 in the device tree;
 * VP and SPKVDD are V_SYS). On 2026-12-31 level 2 read both IDs as all ones: the rail is the likely cause, because
 * nothing here ever switched it on and the vendor drivers enable the supplies before releasing reset. Only with
 * boot-arg troika_snd=N:
 *   1  clocks, pins and the SPI blocks mapped and said                                (nothing written)
 *   2  ... each chip out of reset, its ID read (CS35L41 0x35a40, CS47L35 0x6360), and back in reset
 *   3  level 1, plus LDO42's control register read and said through ACPM               (nothing written)
 *   4  level 3, plus, if the rail is off, LDO42 set to 1.8 V and switched on (each write read back, and refused
 *      by the troika_pm gate without troika_pm_write=1 as well), the level-2 probe, and the rail put back as found
 * The waits are the vendor drivers' (sound/soc/codecs/cs35l41.c and the Madera core, GPL-2.0, read for facts, not
 * copied): the amplifier's OTP boot is polled for up to 100 ms before its ID, the codec is given its 25 ms boot
 * window, and 10 ms after the supplies before reset is released. The bus clocks are divided to a nominal
 * 3.125 MHz SCLK (200 MHz / 16 / 4): the device tree caps the amplifier at 9.6 MHz and the codec at 11 MHz, and
 * the vendor amplifier driver drops to 4 MHz for OTP reads; with the divider left at 0 (a nominal 50 MHz) the
 * codec answered on 2026-12-31 but the amplifier read back zeroes. LDO42 is the S2MPU09's register 0x63: [7:6] 3 on,
 * [5:0] the voltage at 0.7 V + 25 mV a step (the vendor regulator driver and header, GPL-2.0, read for facts).
 * docs/troika/PERIFERICOS.md
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_time.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/systm.h>
#include <sys/hakios.exynos_acpm.h>
#include <sys/hakios.exynos_spi.h>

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

void hakios_troika_snd_init(void);

#define TOP_GPIO_PA     0x139B0000UL
#define GPG1            0x0E0
#define GPG3            0x120

static struct hakios_exynos_spi amp = {
	.name = "cs35l41 spi_6",
	.regs_pa = 0x13900000, .usi_mode_pa = 0x10011030,
	.cmu_pa = 0x10030000, .cmu_size = 0x4000,
	.gates = { 0x2098, 0x209c, 0x200c, 0x2080 }, .ngates = 4,
	.qch = 0x304c, .div = 0x1804, .div_ratio = 15, .ipclk_mhz = 200,
	.pins_pa = 0x139B0040, .pins_mask = 0xffffu, .pins_want = 0x2222u, .pud_mask = 0xffffu,
	.fifo_bytes = 64, .fb_delay = 1,
};
static struct hakios_exynos_spi codec = {
	.name = "cs47l35 spi_9",
	.regs_pa = 0x13940000, .usi_mode_pa = 0x10011038,
	.cmu_pa = 0x10030000, .cmu_size = 0x4000,
	.gates = { 0x20a8, 0x20ac, 0x2014, 0x2088 }, .ngates = 4,
	.qch = 0x3054, .div = 0x180c, .div_ratio = 15, .ipclk_mhz = 200,
	.pins_pa = 0x139B0080, .pins_mask = 0xffff0000u, .pins_want = 0x22220000u, .pud_mask = 0xffff0000u,
	.fifo_bytes = 256, .fb_delay = 0,
};

static vm_offset_t top;

static void
pin_out(uint32_t bank, uint32_t pin, bool high)
{
	volatile uint32_t *con = (volatile uint32_t *)(top + bank);

	con[1] = high ? (con[1] | (1u << pin)) : (con[1] & ~(1u << pin));
	con[0] = (con[0] & ~(0xfu << (4 * pin))) | (1u << (4 * pin));
}

/*
 * A read: the 32-bit address, most significant byte first, its bit 31 set; 16 bits of padding; then the register,
 * `bytes` of it (the CS35L41's are 4; the CS47L35's below 0x3000 are 2).
 */
static uint32_t
read_reg(struct hakios_exynos_spi *bus, uint32_t reg, uint32_t bytes)
{
	uint8_t tx[10] = { (uint8_t)(0x80 | reg >> 24), (uint8_t)(reg >> 16), (uint8_t)(reg >> 8), (uint8_t)reg },
	    rx[10] = { 0 };
	uint32_t v = 0;

	hakios_exynos_spi_select(bus, true);
	uint32_t error = hakios_exynos_spi_transfer(bus, tx, rx, 6 + bytes);
	hakios_exynos_spi_select(bus, false);
	for (uint32_t i = 0; i < bytes; i++) {
		v = v << 8 | rx[6 + i];
	}
	if (error) {
		say("%s: the transfer did not finish (STATUS %#x)\n", bus->name, error);
	}
	return v;
}

#define L42CTRL         0x63    /* the S2MPU09's LDO42: VA, AVDD, DBVDD1, DBVDD2 and CPVDD1 */
#define LDO_ON          0xc0    /* [7:6] 3: on in normal mode */
#define LDO_VSEL        0x3f
#define L42_1V8         44      /* (1800000 - 700000) / 25000 */

static bool
ldo42_read(uint8_t *v)
{
	int e = hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, L42CTRL, v);

	if (e != 0) {
		say("troika_snd: LDO42's register could not be read (%d)\n", e);
		return false;
	}
	say("troika_snd: LDO42 reads %02x: %s, voltage field %u: %u mV\n", *v,
	    (*v & LDO_ON) == LDO_ON ? "on" : "NOT on", *v & LDO_VSEL, 700 + (*v & LDO_VSEL) * 25);
	return true;
}

static bool
ldo42_update(uint8_t value, uint8_t mask, uint8_t *back)
{
	if (hakios_acpm_pmic_update(HAKIOS_ACPM_PMIC_PMIC, L42CTRL, value, mask) != 0 || !ldo42_read(back) ||
	    (*back & mask) != value) {
		say("troika_snd: LDO42 could not be updated to %02x under mask %02x\n", value, mask);
		return false;
	}
	return true;
}

/* level 2's probe: each chip out of reset, its ID read, and back in reset; nothing touches the speaker */
static void
probe_chips(void)
{
	hakios_exynos_spi_power(&amp);
	hakios_exynos_spi_reset(&amp);
	pin_out(GPG3, 3, false);
	delay(2000);
	pin_out(GPG3, 3, true);
	delay(2000);
	/* the OTP boot first (IRQ1_STATUS4's OTP_BOOT_DONE), up to the vendor driver's 100 ms; all ones is not done */
	uint32_t otp = 0;
	unsigned waited;

	for (waited = 0; waited < 100 && otp != 0xffffffffu && !(otp & 0x02); waited++) {
		delay(1000);
		otp = read_reg(&amp, 0x0001001C, 4);
	}
	say("troika_snd: 2: CS35L41 OTP boot %s after %u ms (IRQ1_STATUS4 %#x)\n",
	    otp != 0xffffffffu && (otp & 0x02) ? "done" : "not done", waited, otp);
	say("troika_snd: 2: CS35L41 ID %#x (0x35a40 expected)\n", read_reg(&amp, 0, 4));
	pin_out(GPG3, 3, false);

	hakios_exynos_spi_power(&codec);
	hakios_exynos_spi_reset(&codec);
	pin_out(GPG1, 1, true);
	pin_out(GPG3, 2, false);
	delay(2000);
	pin_out(GPG3, 2, true);
	/* the codec's boot window is 25 ms in the Madera core: poll its ID through it */
	uint32_t id = 0;

	for (unsigned waited = 0; waited < 25 && id != 0x6360; waited++) {
		delay(1000);
		id = read_reg(&codec, 0, 2);
	}
	say("troika_snd: 2: CS47L35 ID %#x (0x6360 expected)\n", id);
	pin_out(GPG3, 2, false);
}

static void
snd_thread(void *arg, __unused wait_result_t result)
{
	uint32_t steps = (uint32_t)(uintptr_t)arg;

	top = ml_io_map(TOP_GPIO_PA, 0x1000);
	if (!top || !hakios_exynos_spi_map(&amp, say) || !hakios_exynos_spi_map(&codec, say)) {
		goto out;
	}
	say("troika_snd: 1: gpg1 CON %x DAT %x; gpg3 CON %x DAT %x\n", *(volatile uint32_t *)(top + GPG1),
	    *(volatile uint32_t *)(top + GPG1 + 4), *(volatile uint32_t *)(top + GPG3),
	    *(volatile uint32_t *)(top + GPG3 + 4));
	if (steps == 2) {
		probe_chips();
		goto out;
	}
	if (steps < 3) {
		goto out;
	}
	if (!hakios_acpm_init(say)) {
		say("troika_snd: no ACPM: LDO42 cannot be read\n");
		goto out;
	}
	uint8_t found = 0, v = 0;

	if (!ldo42_read(&found)) {
		goto out;
	}
	if (steps < 4) {
		goto out;
	}
	/* level 4: the rail on at 1.8 V for the probe, then back as found; a rail on at another voltage is left alone */
	if ((found & LDO_ON) == LDO_ON && (found & LDO_VSEL) != L42_1V8) {
		say("troika_snd: LDO42 is on at another voltage than 1.8 V: left alone, no probe\n");
		goto out;
	}
	bool switched = (found & LDO_ON) != LDO_ON;

	if (switched) {
		if ((found & LDO_VSEL) != L42_1V8 && !ldo42_update(L42_1V8, LDO_VSEL, &v)) {
			goto out;
		}
		if (!ldo42_update(LDO_ON, LDO_ON, &v)) {
			goto restore;
		}
		delay(15000);   /* the Madera core's 10 ms after the supplies, and the rail's 12 ms ramp */
	}
	probe_chips();
restore:
	if (switched) {
		if (ldo42_update(0, LDO_ON, &v) && (found & LDO_VSEL) >= 4 && (found & LDO_VSEL) <= 50 &&
		    (found & LDO_VSEL) != L42_1V8) {
			(void)ldo42_update(found & LDO_VSEL, LDO_VSEL, &v);
		}
		say("troika_snd: LDO42 put back as found (%02x)\n", found);
	}
out:
	thread_terminate(current_thread());
}

void
hakios_troika_snd_init(void)
{
	uint32_t steps = 0;
	thread_t thread;

	if (!PE_parse_boot_argn("troika_snd", &steps, sizeof(steps)) || steps == 0) {
		return;
	}
	if (kernel_thread_start(snd_thread, (void *)(uintptr_t)steps, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
