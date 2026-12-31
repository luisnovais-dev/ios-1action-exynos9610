/*
 * The battery of the Motorola One Action (troika, Exynos 9610): the fuel gauge of its Samsung S2MU106, address 0x3B on
 * i2c_0 (0x13830000), handed to hakios_battery_report() (drivers/power/hakios.battery.c), the power source iOS reads.
 * Only with boot-arg s2mu106=1: every address below belongs to this phone. docs/troika/BATERIA.md
 *
 * The cable comes from the charger (0x3D) and the MUIC (0x3E) of the same chip, which are on another bus, i2c_1
 * (0x13840000; gpp0-2 SDA, gpp0-3 SCL, function 2): s2mu106_conv.h. s2mu106_cable=0 leaves that bus alone, and the
 * cable is then seen only by a current going into the battery.
 *
 * The flashlight's driver (drivers/camera/hakios.s2mu106_torch.c, s2mu106_torch=) writes the flash block's torch
 * registers through hakios_s2mu106_flash() below; this driver itself is
 * READ ONLY. Nothing is written to the charger or the MUIC, and no register of the gauge is written, with one exception that has to be asked
 * for: s2mu106_temp=1 writes the gauge's output selector (0x0C) to see the chip's temperature, and puts back what it
 * held. gpa2-1, the chip's interrupt line, is not touched: the gauge is polled.
 * The pack's thermistor, which is where Android takes the battery's temperature from, is on the SoC's ADC: not read.
 *
 * The bus is the older Samsung I2C ("samsung,s3c2440-i2c"; hakios.sm5713.c's polled transfers, repeated here), its
 * clock under hardware auto clock gating.
 *   I2C_0     0x13830000   IICCON +0, IICSTAT +4, IICDS +0xC, IICLC +0x10
 *   GPIO TOP  0x139B0000   gpp0 +0x00: pin 1 SCL, pin 0 SDA, function 2 (i2c0_bus of the phone's device tree)
 * The registers and scales are in hakios.s2mu106_conv.h; they are facts of the chip, seen in Motorola's kernel for
 * the phone (drivers/power/supply/s2mu106_fuelgauge.c), not copied.
 *
 * In steps, each said before it is made. Boot-arg s2mu106_steps=N stops after the first N:
 *   1  map the blocks and read what they are set to          (nothing written)
 *   2  the bus's pins to I2C
 *   3  the bus set up: master, ack, the clock divided (s2mu106_scale=, default 3)
 *   4  ask the chip once
 *   5  report every 5 s (the default)
 *
 * Boot-args:
 *   s2mu106_health=1  read RBATCAP (0x0E) and BATCAP (0x10) and publish the learnt full and designed
 *                     capacities for the health page; default 0, not seen on the phone yet, and a pair
 *                     that cannot be this battery publishes nothing (hakios.s2mu106_conv.h)
 */
#include <kern/clock.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/hakios.input.h>
#include <sys/systm.h>
#include "hakios.s2mu106_conv.h"

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern kern_return_t thread_terminate(thread_t thread);
extern void delay(int usec);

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
#define I2C_PA                  0x13830000UL
#define I2C1_PA                 0x13840000UL
#define TOP_PA                  0x139B0000UL
#define GPP0                    0x000
#define GPIO_CON                0x0
#define GPIO_DAT                0x4
#define GPIO_PUD                0x8
#define PIN_SDA                 0
#define PIN_SCL                 1
#define GAUGE                   0x3B
#define PIN_SDA1                2
#define PIN_SCL1                3
#define CHARGER                 0x3D
#define MUIC                    0x3E
#define SECOND_CHARGER          0x41    /* the S2MCS02, the parallel charger on the same bus */
#define CHG_STATUS0             0x0E
#define CHG_STATUS1             0x0F
#define CHG_INPUT_LIMIT         0x19    /* read only: the limit as set, logged, never written (CARGA.md) */
#define MUIC_DEVICE_TYP1        0x47
#define MUIC_DEVICE_TYP2        0x48
#define MUIC_CHG_TYP            0x4D
#define MUIC_DEVICE_APPLE       0x4E

/* ---- the bus (i2c-s3c2410.c's registers; the polled transfers of hakios.melfas_mss100.c) ---- */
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

/* ---- the gauge ---- */
#define FG_VBAT                 0x04
#define FG_CURRENT              0x06
#define FG_SOC                  0x08
#define FG_MONOUT               0x0A
#define FG_MONOUT_SEL           0x0C
#define FG_RBATCAP              0x0E    /* learnt full capacity, mAh = raw >> 2 (s2mu106_health=1) */
#define FG_BATCAP               0x10    /* designed capacity, mAh as it stands */
#define FG_STATE_1E             0x1E    /* 0x03, and 0x1F 0, when the gauge has not been reset (diagnostic only) */
#define FG_STATE_1F             0x1F
#define SEL_TEMPERATURE         0x18
#define POLL_MS                 5000

static vm_offset_t i2c, top, i2c1;      /* i2c: the bus of the transfer at hand (the battery thread only) */
static lck_mtx_t *bus_lock;
/* held over a change of `i2c` and the transfers on it: the battery thread and the flashlight (below) */
static lck_mtx_t *chain_lock;
static volatile bool i2c1_ready, leaving;
static uint32_t scale = 3, temperature_asked, cable_asked = 1, health_asked;
static struct {
	uint64_t transfers, errors;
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

static void
pin_field(vm_offset_t bank, uint32_t reg, uint32_t pin, uint32_t v)
{
	uint32_t shift = pin * 4;

	wr(bank, reg, (rd(bank, reg) & ~(0xfu << shift)) | (v << shift));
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

	if (!leaving) {
		lck_mtx_lock(bus_lock);
	}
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
	if (!leaving) {
		lck_mtx_unlock(bus_lock);
	}
	return error;
}

/* One register written: the chip's address, the register, the value. 0 or the step that failed (as bus_read). */
static uint32_t
bus_write(uint8_t chip, uint8_t reg, uint8_t value)
{
	uint32_t error = 0, con = bus_con();
	const uint8_t bytes[2] = { reg, value };

	if (!leaving) {
		lck_mtx_lock(bus_lock);
	}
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
	if (!leaving) {
		lck_mtx_unlock(bus_lock);
	}
	return error;
}

static bool
gauge_byte(uint8_t reg, uint8_t *v)
{
	return bus_read(GAUGE, reg, v, 1) == 0 || bus_read(GAUGE, reg, v, 1) == 0;
}

/* a 16-bit value, one byte at a time; the high byte read again so that a change between the two is not mixed */
static bool
gauge_word(uint8_t reg, uint16_t *v)
{
	uint8_t lo = 0, hi = 0, again = 0;

	for (unsigned retry = 0; retry < 3; retry++) {
		if (!gauge_byte(reg + 1, &hi) || !gauge_byte(reg, &lo) || !gauge_byte(reg + 1, &again)) {
			return false;
		}
		if (hi == again) {
			*v = (uint16_t)(lo | hi << 8);
			return true;
		}
	}
	return false;
}

/* The chip's temperature, if the selector is already on it, or (s2mu106_temp=1) put there for the read and put back. */
static void
temperature_read(struct s2mu106_raw *r)
{
	uint8_t sel = 0;

	r->has_temperature = 0;
	if (!gauge_byte(FG_MONOUT_SEL, &sel)) {
		return;
	}
	if (sel == SEL_TEMPERATURE) {
		r->has_temperature = gauge_word(FG_MONOUT, &r->temperature);
		return;
	}
	if (!temperature_asked) {
		return;
	}
	if (bus_write(GAUGE, FG_MONOUT_SEL, SEL_TEMPERATURE) == 0) {
		delay_for_interval(50, NSEC_PER_MSEC);
		r->has_temperature = gauge_word(FG_MONOUT, &r->temperature);
	}
	if (bus_write(GAUGE, FG_MONOUT_SEL, sel) != 0 && bus_write(GAUGE, FG_MONOUT_SEL, sel) != 0) {
		say("s2mu106: the selector 0x0C could not be put back to %#x: no more writes\n", sel);
		temperature_asked = 0;
	}
}

/*
 * The flashlight's way to the charger's chip (drivers/camera/hakios.s2mu106_torch.c): i2c_1 is this file's, so its
 * transfers are made here. Writes reach the flash block's torch registers alone (0x54, 0x57, 0x5C, 0x5D, 0x5E), each
 * read back. False before i2c_1 is set up (s2mu106=1 with s2mu106_cable not 0).
 */
static bool
flash_locked(uint8_t reg, uint8_t mask, uint8_t bits, uint8_t *value)
{
	uint8_t old = 0, back = 0;
	vm_offset_t gauge_bus = i2c;
	bool ok = false;

	i2c = i2c1;
	if (bus_read(CHARGER, reg, &old, 1) == 0) {
		back = old;
		ok = true;
		if (mask != 0) {
			uint8_t want = (uint8_t)((old & ~mask) | (bits & mask));

			ok = (reg == 0x54 || reg == 0x57 || reg == 0x5C || reg == 0x5D || reg == 0x5E) &&
			    bus_write(CHARGER, reg, want) == 0 && bus_read(CHARGER, reg, &back, 1) == 0 &&
			    (back & mask) == (want & mask);
		}
	}
	i2c = gauge_bus;
	if (value != NULL) {
		*value = back;
	}
	return ok;
}

bool
hakios_s2mu106_flash(uint8_t reg, uint8_t mask, uint8_t bits, uint8_t *value)
{
	if (!i2c1_ready) {
		return false;
	}
	lck_mtx_lock(chain_lock);
	bool ok = flash_locked(reg, mask, bits, value);
	lck_mtx_unlock(chain_lock);
	return ok;
}

/* at the run's end, from an IPI with the other cores stopped: no lock is taken from here on */
void
hakios_s2mu106_flash_off(void)
{
	if (i2c1_ready) {
		leaving = true;
		(void)flash_locked(0x5D, 0x07, 0, NULL);
		(void)flash_locked(0x5E, 0x07, 0, NULL);
		(void)flash_locked(0x5C, 0x20, 0, NULL);
	}
}

static bool
battery_read(struct hakios_battery_state *b, struct s2mu106_raw *r)
{
	memset(r, 0, sizeof(*r));
	if (!gauge_word(FG_VBAT, &r->vbat) || !gauge_word(FG_CURRENT, &r->current) || !gauge_word(FG_SOC, &r->soc)) {
		return false;
	}
	temperature_read(r);
	/* extra, like the cable's type: failing to read them loses the health, not the reading */
	r->has_health = health_asked && gauge_word(FG_RBATCAP, &r->rbatcap) && gauge_word(FG_BATCAP, &r->batcap);
	return s2mu106_convert(r, b) == 0;
}

/* i2c_1 set up as i2c_0 was. Nothing here is written to a chip. */
static void
cable_start(void)
{
	vm_offset_t gauge_bus = i2c;

	say("s2mu106: cable: map I2C_1, gpp0-2/3 to I2C\n");
	i2c1 = ml_io_map(I2C1_PA, 0x1000);
	if (!i2c1) {
		say("s2mu106: cable: I2C_1 could not be mapped\n");
		return;
	}
	say("s2mu106: cable: I2C_1 IICCON %x IICSTAT %x\n", rd(i2c1, IICCON), rd(i2c1, IICSTAT));
	pin_field(top + GPP0, GPIO_CON, PIN_SDA1, 2);
	pin_field(top + GPP0, GPIO_CON, PIN_SCL1, 2);
	pin_field(top + GPP0, GPIO_PUD, PIN_SDA1, 0);
	pin_field(top + GPP0, GPIO_PUD, PIN_SCL1, 0);
	i2c = i2c1;
	wr(i2c, IICSTAT, 0);
	wr(i2c, IICLC, LC_FILTER_ON | LC_SDA_DELAY5);
	wr(i2c, IICCON, bus_con());
	wr(i2c, IICSTAT, STAT_TXRXEN);
	i2c = gauge_bus;
}

/* The cable over the gauge's reading. False, and the reading left as it was, when the chip does not answer. */
static bool
cable_read(struct hakios_battery_state *b, struct s2mu106_cable_raw *c)
{
	vm_offset_t gauge_bus = i2c;
	bool ok;

	memset(c, 0, sizeof(*c));
	if (!i2c1) {
		return false;
	}
	i2c = i2c1;
	ok = bus_read(CHARGER, CHG_STATUS0, &c->status0, 1) == 0 && bus_read(CHARGER, CHG_STATUS1, &c->status1, 1) == 0 &&
	    bus_read(MUIC, MUIC_DEVICE_APPLE, &c->apple, 1) == 0;
	if (ok) {
		/* the type and the limit are extra: failing to read them loses the type, not the cable */
		c->has_type = bus_read(MUIC, MUIC_DEVICE_TYP1, &c->typ1, 1) == 0 &&
		    bus_read(MUIC, MUIC_DEVICE_TYP2, &c->typ2, 1) == 0 &&
		    bus_read(MUIC, MUIC_CHG_TYP, &c->chg_typ, 1) == 0;
		c->has_input_limit = bus_read(CHARGER, CHG_INPUT_LIMIT, &c->input_limit, 1) == 0;
	}
	i2c = gauge_bus;
	if (ok) {
		s2mu106_cable(c, b);
	}
	return ok;
}

/*
 * Once, for docs/troika/CARGA.md: what the boot loader leaves in the two chargers' control registers. Reads only;
 * the interrupt registers are left alone (reading them clears them).
 */
static void
charger_dump(void)
{
	static const uint8_t mcs[] = { 0x07, 0x08, 0x09, 0x0E, 0x0F, 0x4A, 0x52, 0x54, 0x59, 0x5E, 0x5F, 0x60, 0x61 };
	vm_offset_t gauge_bus = i2c;
	uint8_t v;

	if (!i2c1) {
		return;
	}
	i2c = i2c1;
	for (uint8_t reg = 0x0E; reg <= 0x25; reg++) {
		if (bus_read(CHARGER, reg, &v, 1) != 0) {
			say("s2mu106: charger: no answer at %#x (bus step %u)\n", reg, stats.last_error);
			break;
		}
		say("s2mu106: charger %#x = %#x\n", reg, v);
	}
	for (unsigned n = 0; n < sizeof(mcs); n++) {
		if (bus_read(SECOND_CHARGER, mcs[n], &v, 1) != 0) {
			say("s2mu106: s2mcs02: no answer at %#x (bus step %u)\n", mcs[n], stats.last_error);
			break;
		}
		say("s2mu106: s2mcs02 %#x = %#x\n", mcs[n], v);
	}
	i2c = gauge_bus;
}

static const char *
status_name(int status)
{
	return status == 1 ? "charging" : status == 4 ? "full, on the cable" : status == 3 ? "on the cable, not charging" :
	       "not charging";
}

static void
say_cable(const struct hakios_battery_state *b, const struct s2mu106_cable_raw *c, bool ok)
{
	if (ok) {
		say("s2mu106: cable: %s, %s; charger 0x0E %#x 0x0F %#x, MUIC 0x47 %#x 0x48 %#x 0x4D %#x 0x4E %#x, "
		    "input limit %d mA as set\n", b->external ? "in" : "out",
		    !b->external ? "nothing on the other end" :
		    b->usb_type == 1 ? "a computer's port" : b->usb_type == 3 ? "a charging downstream port" :
		    b->usb_type == 2 ? "a charger" : "the other end not classified",
		    c->status0, c->status1, c->typ1, c->typ2, c->chg_typ, c->apple, s2mu106_input_limit_ma(c));
	} else {
		say("s2mu106: cable: no answer (bus step %u): judged by the current\n", stats.last_error);
	}
}

static void
say_state(const char *when, const struct hakios_battery_state *b, const struct s2mu106_raw *r)
{
	int32_t t = b->temperature_hundredths;

	say("s2mu106: %s: %d.%02d%%, %d mV, %d mA, %s; raw VBAT %#x CURRENT %#x SOC %#x\n", when,
	    b->percent_hundredths / 100, b->percent_hundredths % 100, b->voltage_uv / 1000, b->current_ua / 1000,
	    status_name(b->status), r->vbat, r->current, r->soc);
	if (r->has_temperature) {
		say("s2mu106: %s: the chip at %s%d.%02d C (raw %#x)\n", when, t < 0 ? "-" : "",
		    (t < 0 ? -t : t) / 100, (t < 0 ? -t : t) % 100, r->temperature);
	}
	if (r->has_health) {
		say("s2mu106: %s: health raw RBATCAP %#x BATCAP %#x: learnt full %d mAh, designed %d mAh, "
		    "published %d of %d mAh\n", when, r->rbatcap, r->batcap, r->rbatcap >> 2, r->batcap,
		    b->full_uah / 1000, b->design_uah / 1000);
	}
}

static void
battery_thread(void *arg, __unused wait_result_t wr_)
{
	uint32_t steps = (uint32_t)(uintptr_t)arg, step = 0, failed = 0;
	int said_status = -1, said_external = -1;
	bool cable_ok = false;
	struct s2mu106_cable_raw cable;
	uint8_t sel = 0, s1e = 0, s1f = 0;
	struct s2mu106_raw raw;
	struct hakios_battery_state b;

	say("s2mu106: step 1: map I2C_0 and the GPIO block; read what they are set to\n");
	i2c = ml_io_map(I2C_PA, 0x1000);
	top = ml_io_map(TOP_PA, 0x1000);
	if (!i2c || !top) {
		say("s2mu106: a block could not be mapped\n");
		goto out;
	}
	say("s2mu106: I2C_0 IICCON %x IICSTAT %x IICLC %x; gpp0 CON %x DAT %x PUD %x\n", rd(i2c, IICCON),
	    rd(i2c, IICSTAT), rd(i2c, IICLC), rd(top + GPP0, GPIO_CON), rd(top + GPP0, GPIO_DAT),
	    rd(top + GPP0, GPIO_PUD));
	if (++step >= steps) {
		goto out;
	}

	say("s2mu106: step 2: the pins to I2C (gpp0-0 SDA, gpp0-1 SCL)\n");
	pin_field(top + GPP0, GPIO_CON, PIN_SDA, 2);
	pin_field(top + GPP0, GPIO_CON, PIN_SCL, 2);
	pin_field(top + GPP0, GPIO_PUD, PIN_SDA, 0);
	pin_field(top + GPP0, GPIO_PUD, PIN_SCL, 0);
	say("s2mu106: gpp0 CON now %x\n", rd(top + GPP0, GPIO_CON));
	if (++step >= steps) {
		goto out;
	}

	say("s2mu106: step 3: the bus: master, ACK, PERI / 512 / %u, filter on\n", scale + 1);
	wr(i2c, IICSTAT, 0);
	wr(i2c, IICLC, LC_FILTER_ON | LC_SDA_DELAY5);
	wr(i2c, IICCON, bus_con());
	wr(i2c, IICSTAT, STAT_TXRXEN);
	if (++step >= steps) {
		goto out;
	}

	say("s2mu106: step 4: ask the gauge (0x%x)\n", GAUGE);
	if (!gauge_byte(FG_MONOUT_SEL, &sel) || !gauge_byte(FG_STATE_1E, &s1e) || !gauge_byte(FG_STATE_1F, &s1f)) {
		say("s2mu106: the gauge does not answer (step %u failed; IICSTAT %x)\n", stats.last_error,
		    rd(i2c, IICSTAT));
		goto out;
	}
	say("s2mu106: selector 0x0C %#x, 0x1E %#x, 0x1F %#x\n", sel, s1e, s1f);
	if (battery_read(&b, &raw)) {
		say_state("now", &b, &raw);
	} else {
		say("s2mu106: no usable reading (bus step %u; raw VBAT %#x CURRENT %#x SOC %#x)\n", stats.last_error,
		    raw.vbat, raw.current, raw.soc);
		goto out;
	}
	if (cable_asked) {
		cable_start();
		cable_ok = cable_read(&b, &cable);
		say_cable(&b, &cable, cable_ok);
		charger_dump();
		i2c1_ready = i2c1 != 0;
	}
	if (++step >= steps) {
		goto out;
	}

	say("s2mu106: step 5: reporting every %u s\n", POLL_MS / 1000);
	for (unsigned tick = 0;; tick++) {
		lck_mtx_lock(chain_lock);
		if (battery_read(&b, &raw)) {
			cable_ok = cable_asked && cable_read(&b, &cable);
			hakios_battery_report(&b);
			/* (a run is short, and the cable may be pulled during it) */
			bool changed = b.status != said_status || b.external != said_external;

			if (tick % 6 == 0 || changed) {
				say_state(changed ? "changed" : "every 30 s", &b, &raw);
				if (cable_asked) {
					say_cable(&b, &cable, cable_ok);
				}
				said_status = b.status;
				said_external = b.external;
			}
		} else if (failed++ % 60 == 0) {
			say("s2mu106: a reading failed (%u so far; bus step %u)\n", failed, stats.last_error);
		}
		lck_mtx_unlock(chain_lock);
		delay_for_interval(POLL_MS, NSEC_PER_MSEC);
	}
out:
	if (steps < 5) {
		say("s2mu106: stopping here (s2mu106_steps=%u)\n", steps);
	}
	thread_terminate(current_thread());
}

void
hakios_s2mu106_init(void)
{
	uint32_t enabled = 0, steps = 5;
	thread_t thread;

	if (!PE_parse_boot_argn("s2mu106", &enabled, sizeof(enabled)) || enabled == 0) {
		return;
	}
	PE_parse_boot_argn("s2mu106_steps", &steps, sizeof(steps));
	PE_parse_boot_argn("s2mu106_scale", &scale, sizeof(scale));
	PE_parse_boot_argn("s2mu106_temp", &temperature_asked, sizeof(temperature_asked));
	PE_parse_boot_argn("s2mu106_cable", &cable_asked, sizeof(cable_asked));
	PE_parse_boot_argn("s2mu106_health", &health_asked, sizeof(health_asked));
	if (steps == 0 || scale > 15) {
		return;
	}
	bus_lock = lck_mtx_alloc_init(lck_grp_alloc_init("hakios.s2mu106", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	chain_lock = lck_mtx_alloc_init(lck_grp_alloc_init("hakios.s2mu106.chain", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	if (kernel_thread_start(battery_thread, (void *)(uintptr_t)steps, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
