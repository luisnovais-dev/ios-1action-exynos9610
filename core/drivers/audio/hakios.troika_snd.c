/*
 * The two audio chips of the Motorola One Action (troika, Exynos 9610), looked at and left in reset: no sound is made
 * here, and nothing drives the speaker. From Motorola's device tree (exynos9609-robusta2_common.dtsi):
 *   CS35L41, the speaker's amplifier   spi_6 0x13900000 (SPI0: gpp2-0..3), reset gpg3-3
 *   CS47L35, the codec                 spi_9 0x13940000 (SPI2: gpc1-4..7), reset gpg3-2, enable gpg1-1
 * The amplifier is fed by the codec's AIF2, not by the SoC: a speaker needs ABOX to the codec, the codec, then the
 * amplifier. Both take their 1.8 V from the PMIC's LDO42, which this driver reads nothing of and never writes: an ID of
 * 0 or all ones may only mean that rail is off. Only with boot-arg troika_snd=N:
 *   1  clocks, pins and the SPI blocks mapped and said                                (nothing written)
 *   2  ... each chip out of reset, its ID read (CS35L41 0x35a40, CS47L35 0x6360), and back in reset
 * The waits are the vendor drivers' (sound/soc/codecs/cs35l41.c and the Madera core, GPL-2.0, read for facts, not
 * copied): the amplifier's OTP boot is polled for up to 100 ms before its ID, the codec is given its 25 ms boot
 * window. Compiled only. docs/troika/PERIFERICOS.md
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_time.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/systm.h>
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
	.qch = 0x304c, .div = 0x1804, .div_ratio = 0xff, .ipclk_mhz = 200,
	.pins_pa = 0x139B0040, .pins_mask = 0xffffu, .pins_want = 0x2222u, .pud_mask = 0xffffu,
	.fifo_bytes = 64, .fb_delay = 1,
};
static struct hakios_exynos_spi codec = {
	.name = "cs47l35 spi_9",
	.regs_pa = 0x13940000, .usi_mode_pa = 0x10011038,
	.cmu_pa = 0x10030000, .cmu_size = 0x4000,
	.gates = { 0x20a8, 0x20ac, 0x2014, 0x2088 }, .ngates = 4,
	.qch = 0x3054, .div = 0x180c, .div_ratio = 0xff, .ipclk_mhz = 200,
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
	if (steps < 2) {
		goto out;
	}

	hakios_exynos_spi_power(&amp);
	hakios_exynos_spi_reset(&amp);
	pin_out(GPG3, 3, false);
	delay(2000);
	pin_out(GPG3, 3, true);
	delay(2000);
	/* the OTP boot first (IRQ1_STATUS4's OTP_BOOT_DONE), up to the vendor driver's 100 ms */
	uint32_t otp = 0;
	unsigned waited;

	for (waited = 0; waited < 100 && !(otp & 0x02); waited++) {
		delay(1000);
		otp = read_reg(&amp, 0x0001001C, 4);
	}
	say("troika_snd: 2: CS35L41 OTP boot %s after %u ms (IRQ1_STATUS4 %#x)\n", otp & 0x02 ? "done" : "not done",
	    waited, otp);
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
