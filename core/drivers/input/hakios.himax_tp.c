/*
 * The touch screen of the Motorola One Action (XT2013, "troika", Exynos 9610): a Himax HX83112A at 0x48 on i2c_4
 * (0x13870000), part of the panel's TDDI chip, as a source of touch records for /dev/hakios-touch
 * (sys/hakios.input.h). Only with boot-arg himax=1: every address below belongs to this phone. docs/troika/TOQUE.md
 * has the plan and where each fact came from; docs/troika/TOQUE-TESTE.md the first run.
 *
 * The bus is the older Samsung I2C controller ("samsung,s3c2440-i2c"), polled, as in hakios.melfas_mss100.c, whose
 * transfers these are.
 *   I2C_4              0x13870000   IICCON +0, IICSTAT +4, IICDS +0xC, IICLC +0x10
 *   GPIO TOP           0x139B0000   gpp1 +0x20: pin 1 SCL, pin 0 SDA, function 2
 *                                   gpg3 +0x120: the panel's supplies; read, never written
 *   GPIO ALIVE         0x11850000   gpa1 +0x40: pin 3 the chip's reset, active low
 *                                   gpa2 +0x60: pin 4 the chip's interrupt (edge, as this phone's firmware sets it)
 *
 * The chip's protocol: a register is one byte, then its data written, or read after a repeated start. An internal
 * 32-bit address is read through the AHB window: (more than 4 bytes: 0x13 = 0x31, 0x0D = 0x10, the burst), 0x00 =
 * address little-endian, 0x0C = 0 (read), then 0x08. The id is at 0x900000D0, shifted right 8 bits: 0x83112a. The
 * points are the 56 bytes of register 0x30, read with 0x11 = 0 before and 0x11 = 1 after (hakios.himax_report.h).
 *
 * Nothing here resets, powers or writes the panel: the boot loader leaves the chip running. The reset pin is pulsed
 * only if the id cannot be read. This version sends the chip no firmware: it counts on the one in its flash.
 *
 * Written from facts, not copied or translated from any of these: the touch screen protocol is Himax Technologies'
 * (their Android driver, GPL-2.0, as Motorola adjusted it for this phone: hxchipset/ of vizPilot's
 * kernel_motorola_exynos9610); Linux's himax_hx83112b.c (Job Noorman, its HX83100A part Felix Kaechele, based on
 * Himax's code; GPL-2.0-only); the iOS ports to the Galaxy A21s (ElfariaKensington/a21s-ios27) and A22 5G
 * (nicolascuaces/hakios-a22-5g), whose SPI drivers show the same report for Himax chips; the phone's device tree.
 * Thanks to their authors.
 *
 * In steps, each said before it is made. Boot-arg himax_steps=N stops after the first N:
 *   1  map the blocks and read what they are set to          (nothing written)
 *   2  the bus's pins to I2C, the interrupt pin an input
 *   3  the bus set up: master, ack, the clock divided (himax_scale=, default 3: PERI / 512 / 4; himax_div16=1: / 16)
 *   4  the chip's id; if it cannot be read, one reset pulse and again
 *   5  read the points and say them, publish nothing
 *   6  publish them (the default)
 * himax_irq=0 (default) reads the points every himax_ms (10) milliseconds: an edge on the pin would be missed by
 * looking at it. himax_irq=1 reads them while the pin is low (looked at every 4 ms). himax_trace=N says the first N
 * finger samples. himax_pri=N the thread's priority (92).
 * himax_lift=1 takes a read with a wrong checksum but an empty report's tail as "no finger" (default 0: dropped, and
 * a finger whose lifting is never read well is lifted after a second). himax_bad=N says the first N different wrong
 * reads (8). With himax_steps=5 or himax_trace given, each contact is summed up in a line when it lifts.
 * With fb_aspect=2 the picture is bottom-aligned (1080x2338 from row 182, the rest black) and fingers
 * are mapped into that rectangle; a finger in the black band posts nothing until it lifts
 * (hakios.himax_report.h). Without it they are mapped over the whole panel, as the stretched picture is.
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/hakios.input.h>
#include <sys/hakios.viewport.h>
#include "hakios.himax_report.h"
#include <sys/systm.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern kern_return_t thread_terminate(thread_t thread);
extern void delay(int usec);
extern kern_return_t kernel_thread_start_priority(thread_continue_t continuation, void *parameter, integer_t priority,
    thread_t *new_thread);

/* (every line to the loader's log as well, as the other drivers do: see hakios.buttons.c) */
extern void loader_log_line(const char *line);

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

/* ---- where things are ---- */
#define I2C_PA                  0x13870000UL
#define TOP_PA                  0x139B0000UL
#define ALIVE_PA                0x11850000UL
#define GPP1                    0x020
#define GPG3                    0x120
#define GPA1                    0x040
#define GPA2                    0x060
#define GPIO_CON                0x0
#define GPIO_DAT                0x4
#define GPIO_PUD                0x8
#define PIN_SDA                 0
#define PIN_SCL                 1
#define PIN_RESET               3
#define PIN_IRQ                 4
#define CHIP                    0x48

/* ---- the bus (i2c-s3c2410.c's registers) ---- */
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
#define STAT_START              (1u << 5)       /* written: START; read: the bus is busy */
#define STAT_TXRXEN             (1u << 4)
#define STAT_ARBITR             (1u << 3)
#define STAT_LASTBIT            (1u << 0)       /* after an address or a byte sent: 1, no ACK */
#define LC_FILTER_ON            (1u << 2)
#define LC_SDA_DELAY5           (1u << 0)

#define BYTE_TIMEOUT_US         5000

/* ---- the chip ---- */
#define REG_AHB_ADDRESS         0x00
#define REG_AHB_DATA            0x08
#define REG_AHB_DIRECTION       0x0c
#define REG_AHB_INCREMENT       0x0d
#define REG_STACK_SAFE          0x11
#define REG_AHB_BURST           0x13
#define REG_EVENT_STACK         0x30
#define ADDR_ICID               0x900000d0u
#define ICID_HX83112A           0x83112au

#define POLL_LEVEL_MS           4
#define POLL_READ_MS            10
#define SILENT_UP_MS            1000    /* a finger down and no report for so long: lifted */
#define QUIET_SAY_MS            15000   /* no report at all: said this often */
#define COUNTS_SAY_MS           30000

static vm_offset_t i2c, top, alive;
static uint32_t scale = 3, div16, irq_mode, poll_ms, trace_left, lift_tail, bad_left = 8, contacts_left;
static struct {
	uint32_t since, moves, x, y;
} contact[HIMAX_FINGERS];
static bool publish;
static struct hakios_viewport view;     /* fb_aspect=2: the picture's rows; height 0 without it */
static struct himax_fingers fingers;
static struct {
	uint64_t transfers, errors, reads, reports, zeros, bad, tails, esd, downs, pin_low, read_us;
	uint32_t read_us_max;
	uint32_t last_error;
} stats;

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

/* a pin's 4-bit field of a bank's CON (or PUD) */
static void
pin_field(vm_offset_t bank, uint32_t reg, uint32_t pin, uint32_t v)
{
	uint32_t shift = pin * 4;

	wr(bank, reg, (rd(bank, reg) & ~(0xfu << shift)) | (v << shift));
}

static uint32_t
now_ms(void)
{
	uint64_t ns;

	absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
	return (uint32_t)(ns / 1000000);
}

/* ---- the bus, polled ---- */

static uint32_t
bus_con(void)
{
	return CON_ACKEN | (div16 ? 0 : CON_TXDIV_512) | CON_IRQEN | (scale & 0xf);
}

/* the pending bit set: the address or byte is through (1: timed out) */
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

/* STOP, in the mode it is in, and the bus free again */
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
 * Write wlen bytes, then (rlen != 0) a repeated start and read rlen.
 * 0 or the step that failed: 1 the bus busy, 2 no ACK of the address, 3 of a byte, 4 of the read address,
 * 5 a timeout, 6 the arbitration lost.
 */
static uint32_t
bus_xfer(const uint8_t *w, uint32_t wlen, uint8_t *r, uint32_t rlen)
{
	uint32_t error = 0, con = bus_con();

	stats.transfers++;
	for (uint32_t us = 0; us < BYTE_TIMEOUT_US && (rd(i2c, IICSTAT) & STAT_START); us++) {
		delay(1);
	}
	if (rd(i2c, IICSTAT) & STAT_START) {
		error = 1;
		goto out;
	}
	wr(i2c, IICSTAT, STAT_MASTER_TX | STAT_TXRXEN);
	wr(i2c, IICDS, CHIP << 1);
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
	for (uint32_t i = 0; i < wlen; i++) {
		wr(i2c, IICDS, w[i]);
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
	}
	if (rlen == 0) {
		goto stop_tx;
	}
	/* the repeated start: the read address, master receive, then the pending bit cleared */
	wr(i2c, IICDS, CHIP << 1 | 1);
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
		/* no ACK after the last byte: the chip lets the bus go */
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
	return error;
}

/* ---- the chip's registers ---- */

static uint32_t
reg_write8(uint8_t reg, uint8_t value)
{
	uint8_t w[2] = { reg, value };

	return bus_xfer(w, 2, NULL, 0);
}

static uint32_t
reg_read(uint8_t reg, uint8_t *answer, uint32_t len)
{
	return bus_xfer(&reg, 1, answer, len);
}

/* len bytes of an internal address */
static uint32_t
ahb_read(uint32_t address, uint8_t *answer, uint32_t len)
{
	uint8_t w[5] = { REG_AHB_ADDRESS, (uint8_t)address, (uint8_t)(address >> 8), (uint8_t)(address >> 16),
		         (uint8_t)(address >> 24) };
	uint32_t error = 0;

	if (len > 4) {
		error = reg_write8(REG_AHB_BURST, 0x31);
		if (error == 0) {
			error = reg_write8(REG_AHB_INCREMENT, 0x10);
		}
	}
	if (error == 0) {
		error = bus_xfer(w, sizeof(w), NULL, 0);
	}
	if (error == 0) {
		error = reg_write8(REG_AHB_DIRECTION, 0x00);
	}
	if (error == 0) {
		error = reg_read(REG_AHB_DATA, answer, len);
	}
	return error;
}

/* the id read (a few tries: the first transfer may be lost): true if it is the HX83112A's */
static bool
read_icid(void)
{
	uint8_t a[4] = { 0 };
	uint32_t error = 1, id = 0;

	for (uint32_t tries = 0; tries < 5; tries++) {
		error = ahb_read(ADDR_ICID, a, 4);
		if (error == 0) {
			id = ((uint32_t)a[3] << 24 | (uint32_t)a[2] << 16 | (uint32_t)a[1] << 8 | a[0]) >> 8;
			if (id == ICID_HX83112A) {
				say("himax: ICID 0x%x: the HX83112A answers\n", id);
				return true;
			}
		}
		delay_for_interval(20, NSEC_PER_MSEC);
	}
	if (error != 0) {
		say("himax: the id cannot be read (I2C step %u failed; IICSTAT %x)\n", error, rd(i2c, IICSTAT));
	} else {
		say("himax: ICID 0x%x (bytes %02x %02x %02x %02x), not 0x%x\n", id, a[0], a[1], a[2], a[3], ICID_HX83112A);
	}
	return false;
}

/* gpa1-3 low for 20 ms, high, 50 ms: Motorola's own pulse */
static void
reset_chip(void)
{
	/* the level before the function, so that the pin never drives low on the way */
	wr(alive + GPA1, GPIO_DAT, rd(alive + GPA1, GPIO_DAT) | 1u << PIN_RESET);
	pin_field(alive + GPA1, GPIO_CON, PIN_RESET, 1);
	wr(alive + GPA1, GPIO_DAT, rd(alive + GPA1, GPIO_DAT) & ~(1u << PIN_RESET));
	delay_for_interval(20, NSEC_PER_MSEC);
	wr(alive + GPA1, GPIO_DAT, rd(alive + GPA1, GPIO_DAT) | 1u << PIN_RESET);
	delay_for_interval(50, NSEC_PER_MSEC);
}

static bool
irq_low(void)
{
	return ((rd(alive, GPA2 + GPIO_DAT) >> PIN_IRQ) & 1) == 0;
}

/* ---- reports ---- */

static void
touch(__unused void *context, uint32_t type, uint32_t finger, uint32_t x, uint32_t y)
{
	uint32_t px = (x * HIMAX_X_MAX + 32767) / 65535;
	uint32_t py = view.height ? view.y + (y * (view.height - 1) + 32767) / 65535 :
	    (y * HIMAX_Y_MAX + 32767) / 65535;

	if (type == HAKIOS_TOUCH_DOWN) {
		stats.downs++;
		contact[finger].since = now_ms();
		contact[finger].moves = 0;
		contact[finger].x = px;
		contact[finger].y = py;
	} else if (type == HAKIOS_TOUCH_MOVE) {
		contact[finger].moves++;
	} else if (contacts_left > 0) {
		contacts_left--;
		say("himax: contact: finger %u from %u,%u to %u,%u, %u moves, %u ms\n", finger, contact[finger].x,
		    contact[finger].y, px, py, contact[finger].moves, now_ms() - contact[finger].since);
	}
	if (trace_left > 0) {
		trace_left--;
		say("himax: t %u ms: finger %u %s at %u,%u (of 1080x2520)\n", now_ms(), finger,
		    type == HAKIOS_TOUCH_UP ? "up" : (type == HAKIOS_TOUCH_MOVE ? "moved" : "down"),
		    px, py);
	}
	if (publish) {
		hakios_touch_post(type, finger, x, y);
	}
}

/* one report's fingers posted: into the picture's rectangle with fb_aspect=2, over the whole panel without */
static void
track(struct himax_fingers *now)
{
	if (view.height) {
		himax_report_track_viewport(&fingers, now, view.y, view.height, touch, NULL);
	} else {
		himax_report_track(&fingers, now, touch, NULL);
	}
}

static void
all_up(void)
{
	struct himax_fingers none = { 0 };

	track(&none);
}

static void
say_report(const char *what, const uint8_t *r)
{
	char hex[HIMAX_REPORT * 3 + 1];

	for (uint32_t i = 0; i < HIMAX_REPORT; i++) {
		snprintf(hex + 3 * i, 4, " %02x", r[i]);
	}
	say("himax: %s:%s\n", what, hex);
}

/* one report read and, if it is good, its fingers: true if it was */
static bool
read_report(void)
{
	static bool said_report, said_esd;
	static uint8_t said_bad[HIMAX_REPORT];
	struct himax_fingers now;
	uint8_t r[HIMAX_REPORT];
	uint32_t error;
	uint64_t start = mach_absolute_time(), ns;

	error = reg_write8(REG_STACK_SAFE, 0x00);
	if (error == 0) {
		error = reg_read(REG_EVENT_STACK, r, sizeof(r));
		/* put back whether the read worked or not */
		(void)reg_write8(REG_STACK_SAFE, 0x01);
	}
	if (error != 0) {
		return false;
	}
	absolutetime_to_nanoseconds(mach_absolute_time() - start, &ns);
	stats.read_us += ns / 1000;
	if (ns / 1000 > stats.read_us_max) {
		stats.read_us_max = (uint32_t)(ns / 1000);
	}
	if (stats.reads++ == 0) {
		say("himax: a read of the event stack takes %llu us\n", ns / 1000);
		say_report("the first read", r);
	}
	enum himax_result result = himax_report_parse(r, &now);

	switch (result) {
	case HIMAX_REPORT_ZERO:
		stats.zeros++;
		return false;
	case HIMAX_REPORT_BAD_SUM:
	case HIMAX_REPORT_EMPTY_TAIL:
		stats.bad++;
		stats.tails += result == HIMAX_REPORT_EMPTY_TAIL;
		if (bad_left > 0 && memcmp(said_bad, r, sizeof(r)) != 0) {
			bad_left--;
			memcpy(said_bad, r, sizeof(r));
			say_report(result == HIMAX_REPORT_EMPTY_TAIL ? "wrong checksum, empty tail" : "wrong checksum", r);
		}
		if (result == HIMAX_REPORT_EMPTY_TAIL && lift_tail) {
			all_up();
			return true;
		}
		return false;
	case HIMAX_REPORT_ESD:
		stats.esd++;
		if (!said_esd) {
			said_esd = true;
			say("himax: the chip reads all %02x: it asks for ESD recovery, which this version does not do\n", r[0]);
		}
		all_up();
		return false;
	case HIMAX_REPORT_OK:
		break;
	}
	stats.reports++;
	if (!said_report) {
		said_report = true;
		say_report("the first good report", r);
	}
	track(&now);
	return true;
}

static void
say_counts(uint32_t seconds)
{
	say("himax: %u s: %llu reads, %llu good reports, %llu zero, %llu wrong checksum (%llu with an empty tail), %llu ESD, "
	    "%llu touches, pin seen low %llu times, %llu of %llu transfers failed (last %u)\n", seconds, stats.reads,
	    stats.reports, stats.zeros, stats.bad, stats.tails, stats.esd, stats.downs, stats.pin_low, stats.errors,
	    stats.transfers, stats.last_error);
	say("himax: a read takes %llu us on average, %u at most\n", stats.reads ? stats.read_us / stats.reads : 0,
	    stats.read_us_max);
}

static void
watch(void)
{
	uint32_t start = now_ms(), last_report = start, last_said = start;

	say("himax: step %d: %s every %u ms%s\n", publish ? 6 : 5,
	    irq_mode ? "looking at the interrupt pin (read while low)" : "reading the event stack", poll_ms,
	    publish ? ", publishing to /dev/hakios-touch" : ", publishing NOTHING");
	for (;;) {
		bool low = irq_low(), good = false;
		uint32_t now;

		stats.pin_low += low;
		if (!irq_mode) {
			good = read_report();
		} else {
			for (int rounds = 0; rounds < 4 && low; rounds++, low = irq_low()) {
				good |= read_report();
			}
		}
		now = now_ms();
		if (good) {
			last_report = now;
		} else if (fingers.down != 0 && now - last_report >= SILENT_UP_MS) {
			say("himax: no report for %u ms with a finger down: every finger up\n", SILENT_UP_MS);
			all_up();
		}
		if (stats.reports == 0 && now - last_said >= QUIET_SAY_MS) {
			last_said = now;
			say_counts((now - start) / 1000);
			say("himax: the ICID answers but NO REPORT has come. Touch the screen; if this stays so, the chip is not "
			    "scanning or has no firmware: this driver sends none (plan B, docs/troika/TOQUE.md, Firmware)\n");
		} else if (stats.reports != 0 && now - last_said >= COUNTS_SAY_MS) {
			last_said = now;
			say_counts((now - start) / 1000);
		}
		if (stats.errors >= 1000 && stats.errors * 2 > stats.transfers) {
			say("himax: more than half of %llu transfers have failed: giving up\n", stats.transfers);
			all_up();
			return;
		}
		delay_for_interval(poll_ms, NSEC_PER_MSEC);
	}
}

/* ---- the steps ---- */

static void
say_pins(void)
{
	say("himax: gpp1 CON %x DAT %x PUD %x; gpa1 CON %x DAT %x (reset gpa1-3 %s); gpa2 CON %x DAT %x PUD %x "
	    "(interrupt gpa2-4 %s); gpg3 CON %x DAT %x\n", rd(top + GPP1, GPIO_CON), rd(top + GPP1, GPIO_DAT),
	    rd(top + GPP1, GPIO_PUD), rd(alive + GPA1, GPIO_CON), rd(alive + GPA1, GPIO_DAT),
	    (rd(alive + GPA1, GPIO_DAT) >> PIN_RESET) & 1 ? "high" : "LOW", rd(alive + GPA2, GPIO_CON),
	    rd(alive + GPA2, GPIO_DAT), rd(alive + GPA2, GPIO_PUD), irq_low() ? "low" : "high",
	    rd(top + GPG3, GPIO_CON), rd(top + GPG3, GPIO_DAT));
}

static void
run_steps(uint32_t steps)
{
	say("himax: step 1: map the I2C and the GPIO blocks; read what they are set to\n");
	i2c = ml_io_map(I2C_PA, 0x1000);
	top = ml_io_map(TOP_PA, 0x1000);
	alive = ml_io_map(ALIVE_PA, 0x1000);
	if (!i2c || !top || !alive) {
		say("himax: a block could not be mapped\n");
		return;
	}
	say("himax: I2C_4 IICCON %x IICSTAT %x IICLC %x\n", rd(i2c, IICCON), rd(i2c, IICSTAT), rd(i2c, IICLC));
	say_pins();
	if (steps == 1) {
		return;
	}

	say("himax: step 2: the pins to I2C (gpp1-0, gpp1-1), the interrupt an input; no reset, no supply\n");
	pin_field(top + GPP1, GPIO_CON, PIN_SDA, 2);
	pin_field(top + GPP1, GPIO_CON, PIN_SCL, 2);
	pin_field(top + GPP1, GPIO_PUD, PIN_SDA, 0);
	pin_field(top + GPP1, GPIO_PUD, PIN_SCL, 0);
	pin_field(alive + GPA2, GPIO_CON, PIN_IRQ, 0);
	say_pins();
	if (steps == 2) {
		return;
	}

	say("himax: step 3: the bus: master, ACK, PERI / %u / %u, filter on\n", div16 ? 16 : 512, scale + 1);
	wr(i2c, IICSTAT, 0);
	wr(i2c, IICLC, LC_FILTER_ON | LC_SDA_DELAY5);
	wr(i2c, IICCON, bus_con());
	wr(i2c, IICSTAT, STAT_TXRXEN);
	say("himax: IICCON %x IICSTAT %x IICLC %x\n", rd(i2c, IICCON), rd(i2c, IICSTAT), rd(i2c, IICLC));
	if (rd(i2c, IICSTAT) & STAT_START) {
		say("himax: the bus is busy: stopping\n");
		return;
	}
	if (steps == 3) {
		return;
	}

	say("himax: step 4: the id of the chip at 0x%x, without a reset\n", CHIP);
	if (!read_icid()) {
		say("himax: one reset pulse (gpa1-3 low 20 ms, then 50 ms): watch the picture\n");
		reset_chip();
		if (!read_icid()) {
			say("himax: no HX83112A after the reset: stopping\n");
			return;
		}
	}
	if (steps == 4) {
		return;
	}

	publish = steps >= 6;
	watch();
}

static void
touch_thread(void *arg, __unused wait_result_t wr_)
{
	uint32_t steps = (uint32_t)(uintptr_t)arg;

	run_steps(steps);
	if (steps < 5) {
		say("himax: stopping here (himax_steps=%u)\n", steps);
	}
	thread_terminate(current_thread());
}

void
hakios_himax_tp_init(void)
{
	uint32_t enabled = 0, steps = 6, pri = 92;
	bool trace_given;
	thread_t thread;

	if (!PE_parse_boot_argn("himax", &enabled, sizeof(enabled)) || enabled == 0) {
		return;
	}
	PE_parse_boot_argn("himax_steps", &steps, sizeof(steps));
	PE_parse_boot_argn("himax_scale", &scale, sizeof(scale));
	PE_parse_boot_argn("himax_div16", &div16, sizeof(div16));
	PE_parse_boot_argn("himax_irq", &irq_mode, sizeof(irq_mode));
	trace_given = PE_parse_boot_argn("himax_trace", &trace_left, sizeof(trace_left));
	if (!PE_parse_boot_argn("himax_ms", &poll_ms, sizeof(poll_ms)) || poll_ms == 0) {
		poll_ms = irq_mode ? POLL_LEVEL_MS : POLL_READ_MS;
	}
	PE_parse_boot_argn("himax_pri", &pri, sizeof(pri));
	PE_parse_boot_argn("himax_lift", &lift_tail, sizeof(lift_tail));
	{
		uint32_t aspect = 0;

		PE_parse_boot_argn("fb_aspect", &aspect, sizeof(aspect));
		if (aspect == 2 && hakios_viewport_fit_bottom(1125, 2436, HIMAX_X_MAX, HIMAX_Y_MAX, &view)) {
			say("himax: fb_aspect=2: fingers in the picture's %ux%u at %u,%u; the band above it posts nothing\n",
			    view.width, view.height, view.x, view.y);
		} else {
			view.height = 0;
		}
	}
	PE_parse_boot_argn("himax_bad", &bad_left, sizeof(bad_left));
	if (steps == 0 || scale > 15) {
		return;
	}
	/* step 5 is there to be looked at */
	if (steps == 5 && !trace_given) {
		trace_left = 40;
	}
	if (steps == 5 || trace_given) {
		contacts_left = 100;
	}
	if (kernel_thread_start_priority((thread_continue_t)touch_thread, (void *)(uintptr_t)steps, (integer_t)pri,
	    &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
