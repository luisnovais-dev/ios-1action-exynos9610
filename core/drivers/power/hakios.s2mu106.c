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
 * The pack's thermistor, which is where Android takes the battery's temperature from, is read from the SoC's ADC,
 * channel 1 (0x11c30000; docs/troika/BATERIA.md) only when s2mu106_adc=1 asks for it: it has not been seen on
 * the phone yet, so a normal image does not touch the ADC at all, and nothing here watches or stops on the
 * reading. With the argument, the ADC's registers are written only to select the channel and start a conversion,
 * as Android's exynos_adc driver does, and the Peterson handshake in the sysreg at 0x11c10000 asks the sensor
 * hub (CHUB) for the shared block first. The gauge's own temperature stays a diagnostic read.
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
 *   s2mu106_adc=1  read the pack thermistor (the SoC's ADC, channel 1); default 0, not seen on the phone yet
 *   s2mu106_capcc=1  read and log CAPCC (0x3E); default 0. Read only, and nothing is published from it: whether
 *                    it accumulates charge or estimates the full capacity is what a run has to find out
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
#define FG_STATE_1E             0x1E    /* 0x03, and 0x1F 0, when the gauge has not been reset (diagnostic only) */
#define FG_STATE_1F             0x1F
#define FG_CAPCC                0x3E    /* logged only, with s2mu106_capcc=1 (hakios.s2mu106_conv.h) */
#define SEL_TEMPERATURE         0x18
#define POLL_MS                 5000

/* ---- the pack's thermistor: the SoC's ADC, channel 1 (samsung,exynos-adc-v3) ---- */
#define ADC_PA                  0x11C30000UL
#define ADC_SIZE                0x100
#define ADC_SYREG_PA            0x11C10000UL
#define ADC_SYREG_SIZE          0x4000
#define CMU_CMGP_PA             0x11C00000UL
#define CMU_CMGP_SIZE           0x4000
#define CMU_CMGP_ADC_GATE       0x200C  /* CLK_CON_GAT_GOUT_BLK_CMGP_UID_ADC_CMGP_IPCLKPORT_PCLK_S0 */
#define CMU_CMGP_ADC_QCH        0x3004  /* QCH_CON_ADC_CMGP_QCH_S0 */
#define GATE_MANUAL             (1u << 20)
#define GATE_CG_VAL             (1u << 21)
#define SYREG_AP_FLAG           0x3100
#define SYREG_CHUB_FLAG         0x3104
#define SYREG_INIT_TURN         0x3108
#define ADC_CON1                0x00
#define ADC_CON2                0x04
#define ADC_DAT                 0x08
#define ADC_INT_EN              0x10
#define ADC_INT_ST              0x14
#define ADC_CON1_EN_START       (1u << 0)
#define ADC_CON1_SOFT_RESET     (1u << 2)
#define ADC_CON1_SOFT_NON_RESET (1u << 1)
#define ADC_CON2_C_TIME(x)      (((x) & 7u) << 4)
#define ADC_CON2_ACH_MASK       0xFu
#define ADC_CHANNEL_BATTERY     1u
#define ADC_DAT_MASK            0xFFFu
#define ADC_TIMEOUT_MS          100u
#define ADC_SAMPLES             5

static vm_offset_t i2c, top, i2c1;      /* i2c: the bus of the transfer at hand (the battery thread only) */
static vm_offset_t adc, syreg, cmgp;    /* the pack thermistor's blocks; the battery thread only */
static lck_mtx_t *bus_lock;
/* held over a change of `i2c` and the transfers on it: the battery thread and the flashlight (below) */
static lck_mtx_t *chain_lock;
static volatile bool i2c1_ready, leaving;
static uint32_t scale = 3, temperature_asked, cable_asked = 1, thermistor_asked, capcc_asked;
static bool thermistor_failing;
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

/*
 * The SoC's ADC, its Peterson sysreg and CMU_CMGP. Reads only; the gate is checked before the ADC is touched.
 * The ADC is shared with four other thermistors and the sensor hub; only channel 1 is selected here.
 */
static bool
thermistor_start(void)
{
	uint32_t gate, qch;

	if (!thermistor_asked) {
		return false;
	}
	cmgp = ml_io_map(CMU_CMGP_PA, CMU_CMGP_SIZE);
	adc = ml_io_map(ADC_PA, ADC_SIZE);
	syreg = ml_io_map(ADC_SYREG_PA, ADC_SYREG_SIZE);
	if (!cmgp || !adc || !syreg) {
		say("s2mu106: thermistor: a block could not be mapped (CMU_CMGP %#lx, ADC %#lx, sysreg %#lx)\n",
		    (unsigned long)cmgp, (unsigned long)adc, (unsigned long)syreg);
		cmgp = adc = syreg = 0;
		return false;
	}
	gate = rd(cmgp, CMU_CMGP_ADC_GATE);
	qch = rd(cmgp, CMU_CMGP_ADC_QCH);
	say("s2mu106: thermistor: CMU_CMGP ADC gate %#x (MANUAL %u, CG_VAL %u), QCH %#x; sysreg AP %u CHUB %u INIT %u\n",
	    gate, (gate >> 20) & 1, (gate >> 21) & 1, qch, rd(syreg, SYREG_AP_FLAG), rd(syreg, SYREG_CHUB_FLAG),
	    rd(syreg, SYREG_INIT_TURN));
	return true;
}

/*
 * One reading of the pack thermistor, as Android's exynos_adc + ntc_thermistor do it: the Peterson handshake, the
 * ADC reset and configuration, five conversions of channel 1 polled through INT_ST (no interrupt is taken), the
 * mean of the three middle samples, and the conversion in hakios.s2mu106_conv.h. The block is left as the
 * vendor driver's exit_hw leaves it and the gate as it was found. A failure leaves the cell's temperature unknown.
 */
static void
thermistor_read(struct s2mu106_raw *r)
{
	int32_t sample[ADC_SAMPLES];
	int low = 0, high = 0, sum = 0, raw = -1, failed = 0;
	uint32_t gate_was, waited, diag[5] = { 0, 0, 0, 0, 0 };
	bool opened_gate = false;

	r->has_cell_temperature = 0;
	r->cell_temperature_hundredths = S2MU106_TEMP_UNKNOWN;
	r->thermistor_raw = 0;
	r->cell_asked = thermistor_asked != 0;
	if (!adc || !syreg || !cmgp) {
		return;
	}
	gate_was = rd(cmgp, CMU_CMGP_ADC_GATE);
	if ((gate_was & GATE_MANUAL) && !(gate_was & GATE_CG_VAL)) {
		/* forced shut: open it for this read and put it back */
		wr(cmgp, CMU_CMGP_ADC_GATE, gate_was | GATE_CG_VAL);
		opened_gate = true;
		delay(1000);
		if (!(rd(cmgp, CMU_CMGP_ADC_GATE) & GATE_CG_VAL)) {
			failed = 1;
			goto out;
		}
	}
	/* Peterson: AP_FLAG=1, INIT_TURN=1; wait up to 100 ms for the sensor hub to let go */
	wr(syreg, SYREG_AP_FLAG, 1);
	wr(syreg, SYREG_INIT_TURN, 1);
	for (waited = 0; waited < ADC_TIMEOUT_MS; waited++) {
		if (rd(syreg, SYREG_CHUB_FLAG) != 1 || rd(syreg, SYREG_INIT_TURN) != 1) {
			break;
		}
		delay(1000);       /* delay() is microseconds here: this waits the milliseconds the loop counts */
	}
	if (rd(syreg, SYREG_CHUB_FLAG) == 1 && rd(syreg, SYREG_INIT_TURN) == 1) {
		failed = 2;
		goto out;
	}
	/* the vendor driver's init_hw; INT_EN=1 so that INT_ST bit 0 reports the end of a conversion */
	wr(adc, ADC_CON1, ADC_CON1_SOFT_RESET);
	wr(adc, ADC_CON1, ADC_CON1_SOFT_NON_RESET);
	wr(adc, ADC_CON2, ADC_CON2_C_TIME(6));
	wr(adc, ADC_INT_EN, 1);
	wr(adc, ADC_INT_ST, 1);
	for (int i = 0; i < ADC_SAMPLES; i++) {
		uint32_t con2 = rd(adc, ADC_CON2);

		wr(adc, ADC_CON2, (con2 & ~ADC_CON2_ACH_MASK) | ADC_CHANNEL_BATTERY);
		wr(adc, ADC_CON1, rd(adc, ADC_CON1) | ADC_CON1_EN_START);
		for (waited = 0; waited < ADC_TIMEOUT_MS; waited++) {
			if (rd(adc, ADC_INT_ST) & 1) {
				break;
			}
			delay(1000);
		}
		if (!(rd(adc, ADC_INT_ST) & 1)) {
			diag[0] = rd(adc, ADC_CON1);
			diag[1] = rd(adc, ADC_CON2);
			diag[2] = rd(adc, ADC_DAT);
			diag[3] = rd(adc, ADC_INT_EN);
			diag[4] = rd(adc, ADC_INT_ST);
			failed = 3;
			break;
		}
		sample[i] = (int32_t)(rd(adc, ADC_DAT) & ADC_DAT_MASK);
		wr(adc, ADC_INT_ST, 1);
		if (i == 0 || sample[i] < sample[low]) {
			low = i;
		}
		if (i == 0 || sample[i] > sample[high]) {
			high = i;
		}
	}
	{
		uint32_t con2 = rd(adc, ADC_CON2);

		wr(adc, ADC_CON2, con2 & ~ADC_CON2_C_TIME(7));
		wr(adc, ADC_INT_EN, 0);
		wr(adc, ADC_INT_ST, 1);
	}
	if (failed == 0) {
		for (int i = 0; i < ADC_SAMPLES; i++) {
			sum += (i == low || i == high) ? 0 : sample[i];
		}
		raw = sum / (low == high ? ADC_SAMPLES - 1 : ADC_SAMPLES - 2);
		r->thermistor_raw = (uint16_t)raw;
		r->cell_temperature_hundredths = s2mu106_thermistor_hundredths((uint16_t)raw);
		/* a railed code is a broken sensor, not a temperature (hakios.s2mu106_conv.h) */
		r->has_cell_temperature = r->cell_temperature_hundredths != S2MU106_TEMP_UNKNOWN;
		if (!r->has_cell_temperature) {
			failed = 4;
		}
	}
out:
	if (opened_gate) {
		wr(cmgp, CMU_CMGP_ADC_GATE, gate_was);
	}
	wr(syreg, SYREG_AP_FLAG, 0);
	if (failed != 0) {
		if (!thermistor_failing) {
			thermistor_failing = true;
			say("s2mu106: thermistor: no reading (step %d; CMU_CMGP gate %#x QCH %#x; ADC CON1 %#x CON2 %#x DAT %#x INT_EN %#x INT_ST %#x; sysreg AP %u CHUB %u INIT %u)\n",
			    failed, rd(cmgp, CMU_CMGP_ADC_GATE), rd(cmgp, CMU_CMGP_ADC_QCH), diag[0], diag[1], diag[2], diag[3], diag[4],
			    rd(syreg, SYREG_AP_FLAG), rd(syreg, SYREG_CHUB_FLAG), rd(syreg, SYREG_INIT_TURN));
		}
	} else if (thermistor_failing) {
		int32_t t = r->cell_temperature_hundredths;

		thermistor_failing = false;
		say("s2mu106: thermistor: reading again (raw %u = %s%d.%02d C)\n", r->thermistor_raw, t < 0 ? "-" : "",
		    (t < 0 ? -t : t) / 100, (t < 0 ? -t : t) % 100);
	}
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
	thermistor_read(r);
	r->capcc_asked = capcc_asked != 0;
	r->has_capcc = capcc_asked && gauge_word(FG_CAPCC, &r->capcc);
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
	i2c = gauge_bus;
	if (ok) {
		s2mu106_cable(c, b);
	}
	return ok;
}

/*
 * For docs/troika/CARGA.md: what the boot loader leaves in the two chargers' control registers, once at the
 * start and again whenever the cable goes in or out, so that who sets the values can be told from how they move.
 * Reads only; the interrupt registers are left alone (reading them clears them).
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
		/* the fields docs/troika/CARGA.md names, decoded where the formula is known (read only) */
		if (reg == 0x19) {
			say("s2mu106: charger %#x = %#x (input limit %u mA)\n", reg, v, (unsigned)v * 25 + 50);
		} else if (reg == 0x1D) {
			say("s2mu106: charger %#x = %#x (float voltage %u mV)\n", reg, v, 3900 + (unsigned)(v & 0x7f) * 5);
		} else if (reg == 0x1F) {
			say("s2mu106: charger %#x = %#x (fast charge %u mA if the whole byte is the field)\n", reg, v,
			    ((unsigned)v + 1) * 50);
		} else if (reg == 0x22) {
			say("s2mu106: charger %#x = %#x (top-off %u mA)\n", reg, v, (unsigned)v * 25 + 100);
		} else {
			say("s2mu106: charger %#x = %#x\n", reg, v);
		}
	}
	/* every register is tried: on 2026-12-28 the first one did not answer and the rest were never asked */
	for (unsigned n = 0; n < sizeof(mcs); n++) {
		if (bus_read(SECOND_CHARGER, mcs[n], &v, 1) != 0) {
			say("s2mu106: s2mcs02: no answer at %#x (bus step %u)\n", mcs[n], stats.last_error);
			continue;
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
		say("s2mu106: cable: %s; charger 0x0E %#x 0x0F %#x, MUIC 0x4E %#x\n", b->external ? "in" : "out",
		    c->status0, c->status1, c->apple);
	} else {
		say("s2mu106: cable: no answer (bus step %u): judged by the current\n", stats.last_error);
	}
}

static void
say_state(const char *when, const struct hakios_battery_state *b, const struct s2mu106_raw *r)
{
	say("s2mu106: %s: %d.%02d%%, %d mV, %d mA, %s; raw VBAT %#x CURRENT %#x SOC %#x\n", when,
	    b->percent_hundredths / 100, b->percent_hundredths % 100, b->voltage_uv / 1000, b->current_ua / 1000,
	    status_name(b->status), r->vbat, r->current, r->soc);
	if (r->has_cell_temperature) {
		int32_t c = r->cell_temperature_hundredths;

		say("s2mu106: %s: battery thermistor raw %u = %s%d.%02d C\n", when, r->thermistor_raw, c < 0 ? "-" : "",
		    (c < 0 ? -c : c) / 100, (c < 0 ? -c : c) % 100);
	} else if (r->cell_asked) {
		say("s2mu106: %s: battery thermistor: not read (raw %u)\n", when, r->thermistor_raw);
	}
	if (r->has_capcc) {
		say("s2mu106: %s: capcc raw %d = %d uAh\n", when, (int)(int16_t)r->capcc, s2mu106_capcc_uah(r->capcc));
	} else if (r->capcc_asked) {
		say("s2mu106: %s: capcc: not read\n", when);
	}
	if (r->has_temperature) {
		int32_t t = (int32_t)((int64_t)(int16_t)r->temperature * 100 / 256);

		say("s2mu106: %s: the chip at %s%d.%02d C (raw %#x)\n", when, t < 0 ? "-" : "",
		    (t < 0 ? -t : t) / 100, (t < 0 ? -t : t) % 100, r->temperature);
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

	(void)thermistor_start();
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

			if (changed && said_external >= 0 && b.external != said_external && cable_asked) {
				charger_dump();
			}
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
	PE_parse_boot_argn("s2mu106_adc", &thermistor_asked, sizeof(thermistor_asked));
	PE_parse_boot_argn("s2mu106_capcc", &capcc_asked, sizeof(capcc_asked));
	if (steps == 0 || scale > 15) {
		return;
	}
	bus_lock = lck_mtx_alloc_init(lck_grp_alloc_init("hakios.s2mu106", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	chain_lock = lck_mtx_alloc_init(lck_grp_alloc_init("hakios.s2mu106.chain", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	if (kernel_thread_start(battery_thread, (void *)(uintptr_t)steps, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
