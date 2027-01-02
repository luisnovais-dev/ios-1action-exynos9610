/*
 * The Motorola One Action's sensors (troika, Exynos 9610), read by this kernel straight from the chips over I2C. Under
 * Android they sit behind the SoC's sensor hub (CHUB, a Cortex-M4 running Motorola's firmware); here the hub is left in
 * reset and nothing of that firmware is used. Only with boot-arg tsens=N; docs/troika/SENSORES.md has where each fact
 * came from and what was seen.
 *
 *   the chips   LSM6DSM (accelerometer and gyroscope), MMC5603NJ (magnetometer), TMD3702 (proximity and light), BH1726
 *               (light): named by the hub's own log under Android
 *   the buses   the CMGP HSI2C the board's device tree names for the sensors. The first session (2027-01-01)
 *               looked on USI03/USI04 (gpm12-19) and nothing answered; the board names gpm4/5 SENSOR and
 *               gpm6/7 LT_SENSOR, and gpm16/17 NC, so now:
 *               0x11D20000 (USI01, gpm4/5, function 2), 0x11D30000 (its I2C half, gpm6/7, function 3),
 *               0x11D60000 (USI03, gpm12/13, function 2: the hub node's clock comment puts the TMD3702 here),
 *               0x11D70000 (its I2C half, gpm14/15, function 3: kept as a control)
 *               which chip is on which bus is not known before step 2: each is looked for on all four.
 *               The LSM6DSM may be on SPI to the hub instead (the board's sleep names ACC_SPI on gph0):
 *               not finding it on I2C does not prove it absent.
 *   the clocks  CMU_CMGP 0x11C00000: gates of each bus's IP and APB clocks and its Q-channel
 *
 * In steps, each said before it is made (boot-arg tsens=N):
 *   1  read only: the hub's reset state in the PMU, the USI mode words, the eight pins, the clock gates
 *   2  also the four buses set up (clocks, USI to I2C, pins) and each chip's identity register READ; nothing is
 *      written to a chip
 *   3  also the chips found configured and read for as long as the phone runs, their samples on /dev/hakios-sensors
 *      (sys/hakios.sensors.h: iOS's side is userland/src/inject.c)
 *   4  the two chips step 2 did not find, looked for where the board says they may be instead (2027-01-01: the
 *      MMC5603NJ and the TMD3702 answered on the corrected buses and publish; the LSM6DSM and the BH1726 did not):
 *      the BH1726's identity on the CMGP I2C buses not yet probed (0x11D50000, the SAR pins gpm10/11, and
 *      0x11D90000, gpm18/19, whose DAT read 1), and the LSM6DSM's WHO_AM_I by bit-banged SPI on the SHUB pins
 *      gph0-0..3 (ACC_SPI_CLK/MOSI/MISO/CS_N in the board's sleep names; pinctrl@11080000), mode 3, slow, the
 *      pins put back as found. Nothing is written to a chip. With tsens_ldo=1 troika_pm=2 the LDO controls are
 *      read too (without troika_pm=2 the ACPM is passive and every read is ENXIO, as the second session saw).
 *   5  the LSM6DSM after step 4's mute MISO: whether the AP can drive the SHUB pins with the hub in reset,
 *      whether MISO follows the SoC pull, and the I2C variant on the same pins with CS high (SCL on CLK,
 *      SDA on MOSI, SA0 on MISO), WHO_AM_I, CTRL3_C and CTRL4_C read raw. Identity reads only, pins restored.
 *   6  the LSM6DSM after step 5 (pins drivable, MISO holding 0, I2C NACK at both addresses): the line
 *      levels of gph0 and gph1 against the SoC pulls, SPI modes 3 and 0 capturing MISO and MOSI both
 *      (the 3-wire SIM bit returns data on MOSI), and I2C with SCL/SDA swapped. Identity reads only.
 * tchub=1: stage 1 of the CHUB bring-up design (docs/troika/SENSORES.md): read only the hub's inherited state,
 * without releasing its CPU and without generating a mailbox event. Only the PMU reset registers the tsens steps
 * already read and the CMU QCH words the design names are read; the mailbox version/status and the SRAM are left
 * unread because their offsets and read side effects are not closed in a manufacturer source, and no clock or gate
 * is turned on to reach them. Nothing is written anywhere.
 * tchub=2: stage 2, load the hub firmware into its SRAM without releasing its CPU and without a mailbox event,
 * stopping before the option register. The firmware comes from the phone's own vendor, embedded only in the test
 * image through a generated header that is not in this repository (hakios.troika_chub_fw.h, git-ignored); without
 * that header this step refuses and writes nothing. Sizes and SHA-256 are checked before any SRAM write, the SRAM
 * is zeroed, the bootloader goes to its base and the OS to the code offset its bootargs declare, and the whole
 * SRAM is read back and compared. Boot mode, hub clock, QCH, the register dump and the option register are stage
 * 3 and are not touched here.
 * tchub=3 releases the hub CPU in the manufacturer's order and proves alive; tchub=4 also reads the
 * mailbox version, the SensorMap and the app list without turning a sensor on. tchub=5 turns the
 * sensors on through the hub one at a time (accelerometer and gyroscope first) with the contexthub
 * ConfigCmd and reads their batches; tchub=6 turns all five on and publishes them on
 * /dev/hakios-sensors. The direct tsens path stays stopped whenever tchub runs: one owner per chip.
 * tsens_force=1: go on although the hub seems to be running. tsens_accel=, tsens_mag=: how the chip's axes turn into
 * the phone's (Android's frame: x right, y up, z out of the screen), three signed letters, "+x+y+z" by default (not
 * measured yet). tsens_near=N: proximity counts above N are "near" (default 100, not calibrated).
 *
 * Facts from the chips' datasheets (register names and addresses) and this phone's device tree; the settings written
 * are this file's own choices, not the vendor's tables.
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
#include <sys/errno.h>
#include <sys/hakios.exynos_acpm.h>
#include <sys/hakios.exynos_hsi2c.h>
#include <sys/hakios.input.h>
#include <sys/hakios.sensors.h>
#include <sys/proc.h>
#include <sys/systm.h>
#include <sys/uio.h>

#include "hakios.troika_sensors.h"   /* the conversions, checked on the host: tools/troika-sensors-test.sh */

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

/* ---- where things are ---- */
#define PMU_CHUB_PA     0x11863000UL    /* +0xD20 configuration, +0xD24 status, +0xD28 option (bit 15: released) */
#define CMU_QCH_PA      0x11003000UL    /* +0x10 QCH of the hub block, +0x18 QCH of its CM4 (design inventory) */
#define CHUB_SRAM_PA    0x11200000UL    /* the hub's SRAM, 256 KiB (design inventory) */
#define CHUB_SRAM_SIZE  0x40000U
#define SYSREG_CMGP_PA  0x11C10000UL
#define PINCTRL_PA      0x11C20000UL    /* gpm(n) at n * 0x20: CON +0, DAT +4, PUD +8 */
#define CMU_CMGP_PA     0x11C00000UL

#define NBUS            4
static struct hakios_hsi2c buses[NBUS] = {
	{ .name = "tsens-usi01", .regs_pa = 0x11D20000, .usi_mode_pa = 0x11C12010, .cmu_pa = CMU_CMGP_PA, .cmu_size = 0x4000,
	  .gates = { 0x2080, 0x2084, 0x204c }, .ngates = 3, .qch = 0x3048, .div = 0x180c, .mux = 0x100c,
	  .ipclk_mhz = 200, .bus_hz = 100000 },
	{ .name = "tsens-i2c01", .regs_pa = 0x11D30000, .usi_mode_pa = 0x11C12014, .cmu_pa = CMU_CMGP_PA, .cmu_size = 0x4000,
	  .gates = { 0x2020, 0x2024, 0x2044 }, .ngates = 3, .qch = 0x3018, .div = 0x1804, .mux = 0x1004,
	  .ipclk_mhz = 200, .bus_hz = 100000 },
	{ .name = "tsens-usi03", .regs_pa = 0x11D60000, .usi_mode_pa = 0x11C12030, .cmu_pa = CMU_CMGP_PA, .cmu_size = 0x4000,
	  .gates = { 0x2090, 0x2094, 0x2054 }, .ngates = 3, .qch = 0x3050, .div = 0x1814, .mux = 0x1014,
	  .ipclk_mhz = 200, .bus_hz = 100000 },
	{ .name = "tsens-i2c03", .regs_pa = 0x11D70000, .usi_mode_pa = 0x11C12034, .cmu_pa = CMU_CMGP_PA, .cmu_size = 0x4000,
	  .gates = { 0x2030, 0x2034, 0x2044 }, .ngates = 3, .qch = 0x3020, .div = 0x1804, .mux = 0x1004,
	  .ipclk_mhz = 200, .bus_hz = 100000 },
};
/* bus i's SCL and SDA: pin 0 of gpm(first) and gpm(first + 1), and the function that makes them this bus's */
static const struct { uint8_t first, function; } pins[NBUS] = { { 4, 2 }, { 6, 3 }, { 12, 2 }, { 14, 3 } };

enum { LSM, MMC, TMD, BH, NCHIP };
static const struct {
	const char *name;
	uint8_t addr[3], id_reg, id;
} chips[NCHIP] = {
	[LSM] = { "LSM6DSM", { 0x6a, 0x6b, 0 }, 0x0f, 0x6a },
	[MMC] = { "MMC5603NJ", { 0x30, 0, 0 }, 0x39, 0x10 },
	[TMD] = { "TMD3702", { 0x49, 0x39, 0 }, 0x92, 0x10 },   /* 0x49: the VC variant's datasheet address */
	[BH]  = { "BH1726", { 0x29, 0x39 }, 0x92, 0x72 },     /* the ROHM part takes its registers with bit 7 set */
};
static struct {
	struct hakios_hsi2c *bus;
	uint8_t addr;
} found[NCHIP];

static vm_offset_t sysreg, pinctrl, pmu;
static int axes_accel[3] = { 1, 2, 3 }, axes_mag[3] = { 1, 2, 3 };    /* +-1..3: which chip axis, its sign */
static uint32_t near_counts = 100;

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

/* ---- /dev/hakios-sensors, as hakios.ssp.c makes it on the Galaxy S9 (never both in one kernel's phone) ---- */
#define QUEUE 256
static LCK_GRP_DECLARE(tsens_grp, "hakios_tsens");
static LCK_MTX_DECLARE(tsens_lock, &tsens_grp);
static struct hakios_sensor_sample queue[QUEUE];
static uint32_t q_head, q_tail, q_readers, q_lost;
static bool q_waiting;

static void
post(uint32_t type, int32_t scale, int32_t x, int32_t y, int32_t z)
{
	struct hakios_sensor_sample o = { .time = mach_absolute_time(), .type = type, .scale = scale, .v = { x, y, z, 0 } };

	absolutetime_to_nanoseconds(o.time, &o.hub_ns);
	lck_mtx_lock(&tsens_lock);
	if (q_readers > 0) {
		if (q_head - q_tail >= QUEUE) {
			q_tail++;
			q_lost++;
		}
		queue[q_head++ % QUEUE] = o;
		if (q_waiting) {
			q_waiting = false;
			wakeup(&q_head);
		}
	}
	lck_mtx_unlock(&tsens_lock);
}

static int
tsens_open(__unused dev_t dev, __unused int flags, __unused int devtype, __unused proc_t p)
{
	lck_mtx_lock(&tsens_lock);
	q_readers++;
	q_tail = q_head;
	lck_mtx_unlock(&tsens_lock);
	return 0;
}

static int
tsens_close(__unused dev_t dev, __unused int flags, __unused int devtype, __unused proc_t p)
{
	lck_mtx_lock(&tsens_lock);
	if (q_readers > 0) {
		q_readers--;
	}
	lck_mtx_unlock(&tsens_lock);
	return 0;
}

static int
tsens_read(__unused dev_t dev, struct uio *uio, __unused int ioflag)
{
	int error = 0;

	lck_mtx_lock(&tsens_lock);
	while (q_head == q_tail) {
		q_waiting = true;
		error = msleep(&q_head, &tsens_lock, PZERO | PCATCH, HAKIOS_SENSORS_NAME, NULL);
		if (error != 0) {
			lck_mtx_unlock(&tsens_lock);
			return error;
		}
	}
	while (q_head != q_tail && uio_resid(uio) >= (user_ssize_t)sizeof(struct hakios_sensor_sample)) {
		struct hakios_sensor_sample o = queue[q_tail++ % QUEUE];

		lck_mtx_unlock(&tsens_lock);
		error = uiomove((caddr_t)&o, sizeof(o), uio);
		lck_mtx_lock(&tsens_lock);
		if (error != 0) {
			break;
		}
	}
	lck_mtx_unlock(&tsens_lock);
	return error;
}

static const struct cdevsw tsens_cdevsw = {
	.d_open = tsens_open,
	.d_close = tsens_close,
	.d_read = tsens_read,
	.d_write = eno_rdwrt,
	.d_ioctl = eno_ioctl,
	.d_stop = eno_stop,
	.d_reset = eno_reset,
	.d_select = eno_select,
	.d_mmap = eno_mmap,
	.d_strategy = eno_strat,
	.d_type = 0,
};

/* ---- the chips ---- */
static int
chip_read(int c, uint8_t reg, uint8_t *buf, uint32_t len)
{
	if (c == BH) {
		reg |= 0x80;
	}
	return hakios_hsi2c_read_reg(found[c].bus, found[c].addr, reg, buf, len) ? EIO : 0;
}

static int
chip_write(int c, uint8_t reg, uint8_t value)
{
	uint8_t w[2] = { c == BH ? reg | 0x80 : reg, value };

	return hakios_hsi2c_message(found[c].bus, found[c].addr, false, w, 2, true) ? EIO : 0;
}

static void
parse_axes(const char *arg, int axes[3])
{
	char s[16] = "";
	int a[3];

	if (!PE_parse_boot_argn(arg, s, sizeof(s))) {
		return;
	}
	for (int i = 0; i < 3; i++) {
		char sign = s[2 * i], letter = s[2 * i + 1];

		if ((sign != '+' && sign != '-') || letter < 'x' || letter > 'z') {
			say("tsens: %s=%s is not three signed axes: ignored\n", arg, s);
			return;
		}
		a[i] = (letter - 'x' + 1) * (sign == '-' ? -1 : 1);
	}
	memcpy(axes, a, sizeof(a));
}

/* step 1: reads only */
static bool
look(void)
{
	vm_offset_t cmu = ml_io_map(CMU_CMGP_PA, 0x4000);

	pmu = ml_io_map(PMU_CHUB_PA, 0x1000);
	sysreg = ml_io_map(SYSREG_CMGP_PA + 0x2000, 0x1000);
	pinctrl = ml_io_map(PINCTRL_PA, 0x1000);
	if (!pmu || !sysreg || !pinctrl || !cmu) {
		say("tsens: 1: a block could not be mapped\n");
		return false;
	}
	say("tsens: 1: the hub: configuration %08x, status %08x, option %08x (bit 15: out of reset)\n", rd(pmu + 0xd20),
	    rd(pmu + 0xd24), rd(pmu + 0xd28));
	for (int i = 0; i < NBUS; i++) {
		vm_offset_t a = pinctrl + pins[i].first * 0x20;

		say("tsens: 1: %s: USI mode %x, gpm%u CON %x DAT %x PUD %x, gpm%u CON %x DAT %x PUD %x, gates %x %x %x, "
		    "mux %x, divider %x, Q-channel %x\n", buses[i].name, rd(sysreg + (buses[i].usi_mode_pa & 0xfff)),
		    pins[i].first, rd(a), rd(a + 4), rd(a + 8), pins[i].first + 1, rd(a + 0x20), rd(a + 0x24), rd(a + 0x28),
		    rd(cmu + buses[i].gates[0]), rd(cmu + buses[i].gates[1]), rd(cmu + buses[i].gates[2]),
		    rd(cmu + buses[i].mux), rd(cmu + buses[i].div), rd(cmu + buses[i].qch));
	}
	/* the neighbouring CMGP pins, for comparison in the same boot: LCD, motor, SAR and the proximity interrupt */
	for (int n = 2; n <= 11; n++) {
		vm_offset_t a = pinctrl + n * 0x20;

		say("tsens: 1: gpm%d CON %x DAT %x PUD %x\n", n, rd(a), rd(a + 4), rd(a + 8));
	}
	say("tsens: 1: gpm20 CON %x DAT %x PUD %x (PSENSOR_INT)\n", rd(pinctrl + 20 * 0x20), rd(pinctrl + 20 * 0x20 + 4),
	    rd(pinctrl + 20 * 0x20 + 8));
	return true;
}

/*
 * tsens_ldo=1, with step 1: the S2MPU09's LDO control registers read through ACPM (no PMIC register is written;
 * the request itself writes the APM's queue). L1CTRL..L44CTRL are 0x39..0x65, then LDO_CTRL1/2 and EXT_EN; in
 * each LDO register bits 7:6 are the enable and bits 5:0 the voltage selection. Which LDO feeds which sensor
 * is not known: this only says which rails the bootloader left on.
 */
static void
look_ldos(void)
{
	/* the registers are named by address: L2 has two controls (0x3a, 0x3b), so a plain count would drift */
	for (uint32_t reg = 0x39; reg <= 0x65; reg += 8) {
		char line[200];
		int at = snprintf(line, sizeof(line), "tsens: 1: LDO control %02x..:", reg);

		for (uint32_t r = reg; r < reg + 8 && r <= 0x65; r++) {
			uint8_t v = 0;
			int error = hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, r, &v);

			at += snprintf(line + at, sizeof(line) - at, error ? " err%d" : " %02x", error ? error : v);
		}
		say("%s\n", line);
	}
	for (uint32_t reg = 0x6f; reg <= 0x70; reg++) {
		uint8_t v = 0;
		int error = hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, reg, &v);

		say("tsens: 1: LDO_CTRL%u (%02x) = %02x (error %d)\n", reg - 0x6e, reg, v, error);
	}
	{
		uint8_t v = 0;
		int error = hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, 0xad, &v);

		say("tsens: 1: EXT_EN (ad) = %02x (error %d)%s\n", v, error,
		    error == ENXIO ? " (ENXIO: the ACPM is passive, nothing was sent; troika_pm=2 lets reads through)" : "");
	}
}

static bool
hub_running(void)
{
	return (rd(pmu + 0xd28) & (1u << 15)) != 0;
}

/* step 2: clocks, USI, pins and controller; then only identity registers are read */
static void
scan(void)
{
	for (int i = 0; i < NBUS; i++) {
		if (!hakios_hsi2c_map(&buses[i], say)) {
			continue;
		}
		hakios_hsi2c_power(&buses[i]);
		for (int p = 0; p < 2; p++) {
			vm_offset_t a = pinctrl + (pins[i].first + p) * 0x20;

			wr(a, (rd(a) & ~0xfu) | pins[i].function);
			wr(a + 8, rd(a + 8) & ~0xfu);
		}
		say("tsens: 2: %s: pins set: gpm%u CON %x DAT %x, gpm%u CON %x DAT %x\n", buses[i].name, pins[i].first,
		    rd(pinctrl + pins[i].first * 0x20), rd(pinctrl + pins[i].first * 0x20 + 4), pins[i].first + 1,
		    rd(pinctrl + (pins[i].first + 1) * 0x20), rd(pinctrl + (pins[i].first + 1) * 0x20 + 4));
		hakios_hsi2c_reset(&buses[i]);
		for (int c = 0; c < NCHIP; c++) {
			for (int k = 0; k < 3 && chips[c].addr[k] != 0 && !found[c].bus; k++) {
				uint8_t reg = c == BH ? chips[c].id_reg | 0x80 : chips[c].id_reg, id = 0;
				uint32_t error = 0;

				/* three tries: a first transfer after a reset can be lost, as other drivers here record */
				for (int t = 0; t < 3; t++) {
					error = hakios_hsi2c_read_reg(&buses[i], chips[c].addr[k], reg, &id, 1);
					if (error == 0) {
						break;
					}
					say("tsens: 2: %s address %02x register %02x try %d failed, error %x (%s)\n",
					    buses[i].name, chips[c].addr[k], reg, t + 1, error, chips[c].name);
				}
				if (error != 0) {
					continue;
				}
				say("tsens: 2: %s address %02x register %02x = %02x (%s wants %02x)\n", buses[i].name,
				    chips[c].addr[k], reg, id, chips[c].name, chips[c].id);
				if (id == chips[c].id) {
					found[c].bus = &buses[i];
					found[c].addr = chips[c].addr[k];
				}
			}
		}
		say("tsens: 2: %s: %llu transfers, %llu errors, last error %x\n", buses[i].name, buses[i].transfers,
		    buses[i].errors, buses[i].last_error);
	}
	for (int c = 0; c < NCHIP; c++) {
		say("tsens: 2: %s: %s\n", chips[c].name, found[c].bus ? found[c].bus->name : "not found");
	}
}

/*
 * Step 4a: the BH1726 (and, for completeness, the LSM6DSM) on the two CMGP I2C buses step 2 did not probe.
 * The BH1726's datasheet closes its address (0x29 or 0x39 by its ADDR pin), its command byte (0x80 + register)
 * and its PART ID (0x12 = 0x72, as the hub's log showed under Android), so silence so far is the bus or its
 * 2.3 V or more supply, not the protocol. The board comment puts it on CMGP_I2C, the clock every dedicated
 * CMGP I2C shares; of those, 0x11D50000 (gpm10/11, the SAR pins) and 0x11D90000 (gpm18/19, DAT 1 in step 1)
 * are the ones never probed. Gates, Q-channel and mode words follow the same CMU and SYSREG pattern as the
 * four buses above and the SAR and backlight buses other drivers here use. Identity reads only.
 */
static struct hakios_hsi2c probe_buses[2] = {
	{ .name = "tsens-i2c02", .regs_pa = 0x11D50000, .usi_mode_pa = 0x11C12024, .cmu_pa = CMU_CMGP_PA, .cmu_size = 0x4000,
	  .gates = { 0x2028, 0x202c, 0x2044 }, .ngates = 3, .qch = 0x301c, .div = 0x1804, .mux = 0x1004,
	  .ipclk_mhz = 200, .bus_hz = 100000 },
	{ .name = "tsens-i2c04", .regs_pa = 0x11D90000, .usi_mode_pa = 0x11C12044, .cmu_pa = CMU_CMGP_PA, .cmu_size = 0x4000,
	  .gates = { 0x2038, 0x203c, 0x2044 }, .ngates = 3, .qch = 0x3024, .div = 0x1804, .mux = 0x1004,
	  .ipclk_mhz = 200, .bus_hz = 100000 },
};
static const struct { uint8_t first, function; } probe_pins[2] = { { 10, 3 }, { 18, 3 } };

static void
probe_bh(void)
{
	static const int want[2] = { BH, LSM };

	for (int i = 0; i < 2; i++) {
		vm_offset_t a = pinctrl + probe_pins[i].first * 0x20;

		say("tsens: 4: %s as found: gpm%u CON %x DAT %x PUD %x, gpm%u CON %x DAT %x PUD %x\n", probe_buses[i].name,
		    probe_pins[i].first, rd(a), rd(a + 4), rd(a + 8), probe_pins[i].first + 1, rd(a + 0x20), rd(a + 0x24),
		    rd(a + 0x28));
		if (!hakios_hsi2c_map(&probe_buses[i], say)) {
			continue;
		}
		hakios_hsi2c_power(&probe_buses[i]);
		for (int p = 0; p < 2; p++) {
			vm_offset_t b = pinctrl + (probe_pins[i].first + p) * 0x20;

			wr(b, (rd(b) & ~0xfu) | probe_pins[i].function);
			wr(b + 8, rd(b + 8) & ~0xfu);
		}
		hakios_hsi2c_reset(&probe_buses[i]);
		for (int w = 0; w < 2; w++) {
			int c = want[w];

			for (int k = 0; k < 3 && chips[c].addr[k] != 0; k++) {
				uint8_t reg = c == BH ? chips[c].id_reg | 0x80 : chips[c].id_reg, id = 0;
				uint32_t error = hakios_hsi2c_read_reg(&probe_buses[i], chips[c].addr[k], reg, &id, 1);

				say("tsens: 4: %s address %02x register %02x: error %x, value %02x (%s wants %02x)\n",
				    probe_buses[i].name, chips[c].addr[k], reg, error, id, chips[c].name, chips[c].id);
			}
		}
		say("tsens: 4: %s: %llu transfers, %llu errors, last error %x\n", probe_buses[i].name,
		    probe_buses[i].transfers, probe_buses[i].errors, probe_buses[i].last_error);
	}
}

/*
 * Step 4b: the LSM6DSM's WHO_AM_I by bit-banged SPI on the SHUB pins. The board's sleep names are
 * ACC_SPI_CLK/MOSI/MISO/CS_N on gph0-0..3 and ACCEL_GRY0_INT1/INT2 on gph1-0/1 (pinctrl@11080000, the SHUB
 * block; gph0 bank +0x00, gph1 +0x20, CON +0, DAT +4, PUD +8, a pin's function in CON's nibble: 0 in, 1 out).
 * The chip's datasheet: SPI up to 10 MHz, clock idle high, data driven on the falling edge and captured on
 * the rising one (mode 3), a read is 0x80 + register then a byte clocked back; WHO_AM_I is 0x0f = 0x6a.
 * Slow on purpose (about 100 kHz), three reads, the pins restored as found, nothing written to the chip.
 * Silence here is a result: no supply, pins the AP cannot drive with the hub in reset, or the 3-wire bit a
 * previous firmware left set. It does not by itself prove the chip absent.
 */
#define PINCTRL_SHUB_PA 0x11080000UL

static void
probe_lsm_spi(void)
{
	vm_offset_t gpio = ml_io_map(PINCTRL_SHUB_PA, 0x1000);
	uint32_t con, pud, dat;

	if (!gpio) {
		say("tsens: 4: the SHUB pin block could not be mapped\n");
		return;
	}
	con = rd(gpio);
	pud = rd(gpio + 8);
	dat = rd(gpio + 4);
	say("tsens: 4: gph0 as found: CON %08x DAT %x PUD %08x; gph1 CON %08x DAT %x PUD %08x\n", con, dat & 0xf, pud,
	    rd(gpio + 0x20), rd(gpio + 0x24) & 0x7, rd(gpio + 0x28));
	/* CLK, MOSI, CS_N out (function 1), MISO in (function 0), no pull on any of the four */
	wr(gpio, (con & ~0xffffu) | 0x1101u);
	wr(gpio + 8, pud & ~0xffffu);
	for (int t = 0; t < 3; t++) {
		uint8_t tx[2] = { 0x8f, 0x00 }, rx[2] = { 0, 0 };

		/* CS_N high, CLK high, MOSI low: the idle the datasheet asks for */
		wr(gpio + 4, (rd(gpio + 4) & ~0xfu) | 0x9u);
		sleep_ms(1);
		wr(gpio + 4, rd(gpio + 4) & ~0x8u);     /* CS_N low */
		for (int byte = 0; byte < 2; byte++) {
			for (int bit = 7; bit >= 0; bit--) {
				uint32_t v = rd(gpio + 4) & ~0x3u;

				if (tx[byte] & (1u << bit)) {
					v |= 0x2u;      /* MOSI, set while CLK is high */
				}
				wr(gpio + 4, v | 0x1u);
				delay_for_interval(5, NSEC_PER_USEC);
				wr(gpio + 4, v & ~0x1u);        /* falling edge: the chip drives MISO */
				delay_for_interval(5, NSEC_PER_USEC);
				wr(gpio + 4, v | 0x1u);         /* rising edge: capture */
				if (rd(gpio + 4) & 0x4u) {
					rx[byte] |= 1u << bit;
				}
				delay_for_interval(5, NSEC_PER_USEC);
			}
		}
		wr(gpio + 4, rd(gpio + 4) | 0x9u);      /* CS_N and CLK back high */
		say("tsens: 4: LSM6DSM SPI WHO_AM_I try %d: sent 8f 00, back %02x %02x (wants 6a in the second byte)\n",
		    t + 1, rx[0], rx[1]);
		sleep_ms(1);
	}
	wr(gpio, con);
	wr(gpio + 8, pud);
	say("tsens: 4: gph0 put back: CON %08x PUD %08x\n", rd(gpio), rd(gpio + 8));
}

/*
 * Step 5: the LSM6DSM again after step 4's mute MISO (00 00 three times, 2027-01-01), still identity
 * reads only, nothing written to the chip. Three parts, each separating one of the recorded hypotheses:
 *   a) can the AP drive the SHUB pins at all with the hub in reset: CLK, MOSI and CS_N as outputs in two
 *      patterns, read back in DAT; and does MISO follow the SoC's own pull (PUD 3 up, 1 down, 0 none, two
 *      bits a pin) or hold a level of its own. DAT following the pattern proves the pins are the AP's;
 *      MISO following the pull proves nothing on the chip side drives it in that state.
 *   b) the I2C variant on the same pins: the datasheet selects I2C with CS high, SCL on the SPI CLK pin
 *      (gph0-0), SDA on the MOSI pin (gph0-1) and the address bit on SDO/SA0, which is the MISO pin
 *      (gph0-2), so 0x6a and 0x6b are both tried and SA0's level is read first. SCL and SDA are
 *      open-drain by hand: driven low as outputs, released as inputs with the SoC pull-up (PUD 3), slow
 *      (about 100 kHz), clock stretching waited out. WHO_AM_I (0x0f, wants 0x6a) and, if anything ACKs,
 *      CTRL3_C (0x12) read raw, so the 3-wire SIM bit is seen without writing it.
 * The USI controller at 0x110C0000 is not touched here. Its registers, CMU_SHUB clocks and gates were
 * raised off-line from the vendor sources (docs/troika/SENSORES.md), but whether the SHUB domain comes
 * up powered and released in this boot state, and the exact QCH/HWACG semantics bare-metal, are not
 * proven on the device; guessing gates is how a bus stays silent for the wrong reason. That stage stays
 * designed and blocked until this step says whether the pins and the chip answer at all. The I2C
 * transfer below is the transport step 3 would reuse if this answers; it is not wired into step 3 yet.
 */
static vm_offset_t lsm_gpio;
static int lsm_scl_pin = 0, lsm_sda_pin = 1;

static void
lsm_pin(int pin, int function, int pull)
{
	uint32_t con = rd(lsm_gpio), pud = rd(lsm_gpio + 8);

	con = (con & ~(0xfu << (4 * pin))) | ((uint32_t)function << (4 * pin));
	pud = (pud & ~(0x3u << (2 * pin))) | ((uint32_t)pull << (2 * pin));
	wr(lsm_gpio, con);
	wr(lsm_gpio + 8, pud);
}

static void
lsm_line(int pin, bool high)
{
	if (high) {
		lsm_pin(pin, 0, 3);     /* released: input with pull-up, the open-drain high */
	} else {
		wr(lsm_gpio + 4, rd(lsm_gpio + 4) & ~(1u << pin));
		lsm_pin(pin, 1, 0);     /* driven low */
	}
}

static bool
lsm_scl_high(void)
{
	for (int i = 0; i < 100; i++) {
		if (rd(lsm_gpio + 4) & (1u << lsm_scl_pin)) {
			return true;
		}
		delay_for_interval(10, NSEC_PER_USEC);
	}
	return false;
}

static bool
lsm_i2c_byte(uint8_t byte)
{
	for (int bit = 7; bit >= 0; bit--) {
		lsm_line(lsm_sda_pin, (byte & (1u << bit)) != 0);
		delay_for_interval(5, NSEC_PER_USEC);
		lsm_line(lsm_scl_pin, true);
		(void)lsm_scl_high();
		delay_for_interval(5, NSEC_PER_USEC);
		lsm_line(lsm_scl_pin, false);
	}
	lsm_line(lsm_sda_pin, true);
	delay_for_interval(5, NSEC_PER_USEC);
	lsm_line(lsm_scl_pin, true);
	(void)lsm_scl_high();
	delay_for_interval(5, NSEC_PER_USEC);
	bool ack = (rd(lsm_gpio + 4) & (1u << lsm_sda_pin)) == 0;

	lsm_line(lsm_scl_pin, false);
	return ack;
}

static uint8_t
lsm_i2c_read_byte(bool ack)
{
	uint8_t byte = 0;

	lsm_line(lsm_sda_pin, true);
	for (int bit = 7; bit >= 0; bit--) {
		delay_for_interval(5, NSEC_PER_USEC);
		lsm_line(lsm_scl_pin, true);
		(void)lsm_scl_high();
		delay_for_interval(5, NSEC_PER_USEC);
		if (rd(lsm_gpio + 4) & (1u << lsm_sda_pin)) {
			byte |= 1u << bit;
		}
		lsm_line(lsm_scl_pin, false);
	}
	lsm_line(lsm_sda_pin, !ack);
	delay_for_interval(5, NSEC_PER_USEC);
	lsm_line(lsm_scl_pin, true);
	(void)lsm_scl_high();
	delay_for_interval(5, NSEC_PER_USEC);
	lsm_line(lsm_scl_pin, false);
	lsm_line(lsm_sda_pin, true);
	return byte;
}

static void
lsm_i2c_start(void)
{
	lsm_line(lsm_sda_pin, true);
	lsm_line(lsm_scl_pin, true);
	(void)lsm_scl_high();
	delay_for_interval(5, NSEC_PER_USEC);
	lsm_line(lsm_sda_pin, false);
	delay_for_interval(5, NSEC_PER_USEC);
	lsm_line(lsm_scl_pin, false);
}

static void
lsm_i2c_stop(void)
{
	lsm_line(lsm_sda_pin, false);
	delay_for_interval(5, NSEC_PER_USEC);
	lsm_line(lsm_scl_pin, true);
	(void)lsm_scl_high();
	delay_for_interval(5, NSEC_PER_USEC);
	lsm_line(lsm_sda_pin, true);
	sleep_ms(1);
}

/* one register read over the bit-banged I2C; the ACKs are the result as much as the byte */
static bool
lsm_i2c_reg(uint8_t addr, uint8_t reg, uint8_t *value, bool acks[3])
{
	lsm_i2c_start();
	acks[0] = lsm_i2c_byte((uint8_t)(addr << 1));
	acks[1] = acks[0] && lsm_i2c_byte(reg);
	lsm_i2c_start();
	acks[2] = acks[1] && lsm_i2c_byte((uint8_t)(addr << 1 | 1));
	*value = acks[2] ? lsm_i2c_read_byte(false) : 0;
	lsm_i2c_stop();
	return acks[2];
}

static void
probe_lsm_i2c(void)
{
	uint32_t con, pud, dat;

	lsm_gpio = ml_io_map(PINCTRL_SHUB_PA, 0x1000);
	if (!lsm_gpio) {
		say("tsens: 5: the SHUB pin block could not be mapped\n");
		return;
	}
	con = rd(lsm_gpio);
	pud = rd(lsm_gpio + 8);
	dat = rd(lsm_gpio + 4);
	say("tsens: 5: gph0 as found: CON %08x DAT %x PUD %08x; gph1 CON %08x DAT %x PUD %08x\n", con,
	    rd(lsm_gpio + 4) & 0xf, pud, rd(lsm_gpio + 0x20), rd(lsm_gpio + 0x24) & 0x7, rd(lsm_gpio + 0x28));
	/* a) drive CLK, MOSI, CS_N; MISO in, no pull */
	lsm_pin(0, 1, 0);
	lsm_pin(1, 1, 0);
	lsm_pin(2, 0, 0);
	lsm_pin(3, 1, 0);
	static const uint32_t pattern[2] = { 0x9, 0x2 };

	for (int i = 0; i < 2; i++) {
		wr(lsm_gpio + 4, (rd(lsm_gpio + 4) & ~0xfu) | pattern[i]);
		sleep_ms(1);
		say("tsens: 5: drove gph0 DAT %x, read back %x (CLK MOSI MISO CS_N; MISO is the chip's to drive)\n",
		    pattern[i] & ~0x4u, rd(lsm_gpio + 4) & 0xf);
	}
	/* MISO against the SoC's own pull, CS_N high as the datasheet's I2C selection */
	wr(lsm_gpio + 4, rd(lsm_gpio + 4) | 0x8u);
	static const struct { int pull; const char *name; } pulls[3] = { { 3, "up" }, { 1, "down" }, { 0, "none" } };

	for (int i = 0; i < 3; i++) {
		lsm_pin(2, 0, pulls[i].pull);
		sleep_ms(1);
		say("tsens: 5: MISO/SA0 with pull %s reads %u\n", pulls[i].name, (rd(lsm_gpio + 4) >> 2) & 1u);
	}
	lsm_pin(2, 0, 0);
	/* b) I2C with CS_N held high */
	for (int k = 0; k < 2; k++) {
		uint8_t addr = k == 0 ? 0x6a : 0x6b, who = 0, ctrl3 = 0;
		bool acks[3] = { false, false, false }, acks3[3] = { false, false, false };

		bool ok = lsm_i2c_reg(addr, 0x0f, &who, acks);

		say("tsens: 5: LSM6DSM I2C address %02x WHO_AM_I: ACKs %d %d %d, value %02x (wants 6a)\n", addr,
		    acks[0], acks[1], acks[2], who);
		if (ok || acks[0]) {
			uint8_t ctrl4 = 0;
			bool acks4[3] = { false, false, false };

			(void)lsm_i2c_reg(addr, 0x12, &ctrl3, acks3);
			say("tsens: 5: LSM6DSM I2C address %02x CTRL3_C: ACKs %d %d %d, value %02x (raw; SIM is bit 3, read not written)\n",
			    addr, acks3[0], acks3[1], acks3[2], ctrl3);
			(void)lsm_i2c_reg(addr, 0x13, &ctrl4, acks4);
			say("tsens: 5: LSM6DSM I2C address %02x CTRL4_C: ACKs %d %d %d, value %02x (raw; I2C_disable is bit 2)\n",
			    addr, acks4[0], acks4[1], acks4[2], ctrl4);
		}
	}
	wr(lsm_gpio + 4, dat);
	wr(lsm_gpio, con);
	wr(lsm_gpio + 8, pud);
	say("tsens: 5: gph0 put back: CON %08x PUD %08x\n", rd(lsm_gpio), rd(lsm_gpio + 8));
}

/*
 * Step 6: the LSM6DSM after step 5 (2027-01-01: the AP drives CLK, MOSI and CS_N, MISO/SA0 holds 0
 * against every SoC pull with CS high, and I2C NACKs at 0x6a and 0x6b). Still identity reads only,
 * nothing written to the chip, pins restored. What this separates, in one short boot:
 *   a) every gph0 and gph1 line as an input against pull-up, pull-down and no pull. A line that
 *      follows the pull is driven by nothing on the chip side; a line that holds its level against
 *      the pull is driven or clamped there. INT1/INT2 are chip outputs if it is powered, and the
 *      step 5 state as found (gph1 DAT 5 with pull-downs, gph0 DAT 2) already hints some lines sit
 *      high against a pull-down, which only an external pull-up on a live rail or a powered output
 *      explains; this makes that a measurement instead of a hint.
 *   b) SPI WHO_AM_I in modes 3 and 0 capturing MISO and MOSI both, MOSI released with a pull-up for
 *      the second byte and MISO pulled up too: with the 3-wire SIM bit set the answer returns on
 *      MOSI and MISO stays mute, which step 4 could not see; a hi-Z line reads back all ones under
 *      the pull-up, a driven one reads its byte, a clamped one reads zero.
 *   c) I2C again with the idle levels printed before the start (a bus that never rises NACKs for a
 *      reason that is not the chip), and with SCL and SDA swapped, the one pin permutation a sleep
 *      name order could hide. CS is held high as an output, as in step 5.
 * Supply, I2C_disable and mapping stay the hypotheses; this only reads lines and identity.
 */
static void
lsm_spi_capture(int mode)
{
	uint8_t rx_miso = 0, rx_mosi = 0;
	int idle_clk = mode == 3 ? 1 : 0;

	lsm_pin(0, 1, 0);       /* CLK out */
	lsm_pin(1, 1, 0);       /* MOSI out */
	lsm_pin(2, 0, 3);       /* MISO in, pull-up: hi-Z reads ones */
	lsm_pin(3, 1, 0);       /* CS_N out */
	wr(lsm_gpio + 4, (rd(lsm_gpio + 4) & ~0xbu) | (idle_clk ? 0x9u : 0x8u));
	sleep_ms(1);
	wr(lsm_gpio + 4, rd(lsm_gpio + 4) & ~0x8u);     /* CS_N low */
	for (int bit = 7; bit >= 0; bit--) {            /* 0x8f: read WHO_AM_I */
		uint32_t v = rd(lsm_gpio + 4) & ~0x3u;

		if (0x8f & (1u << bit)) {
			v |= 0x2u;
		}
		if (mode == 3) {
			wr(lsm_gpio + 4, v | 0x1u);
			delay_for_interval(5, NSEC_PER_USEC);
			wr(lsm_gpio + 4, v & ~0x1u);
		} else {
			wr(lsm_gpio + 4, v & ~0x1u);
			delay_for_interval(5, NSEC_PER_USEC);
			wr(lsm_gpio + 4, v | 0x1u);
		}
		delay_for_interval(5, NSEC_PER_USEC);
	}
	/* second byte: MOSI released, so a 3-wire answer can drive it; capture both data lines */
	wr(lsm_gpio + 4, (rd(lsm_gpio + 4) & ~0x1u) | (idle_clk ? 0x1u : 0u));
	lsm_pin(1, 0, 3);
	for (int bit = 7; bit >= 0; bit--) {
		if (mode == 3) {
			delay_for_interval(5, NSEC_PER_USEC);
			wr(lsm_gpio + 4, rd(lsm_gpio + 4) & ~0x1u);    /* falling: the chip drives */
			delay_for_interval(5, NSEC_PER_USEC);
			wr(lsm_gpio + 4, rd(lsm_gpio + 4) | 0x1u);     /* rising: capture */
		} else {
			delay_for_interval(5, NSEC_PER_USEC);
			wr(lsm_gpio + 4, rd(lsm_gpio + 4) | 0x1u);     /* rising: capture */
		}
		delay_for_interval(5, NSEC_PER_USEC);
		if (rd(lsm_gpio + 4) & 0x4u) {
			rx_miso |= 1u << bit;
		}
		if (rd(lsm_gpio + 4) & 0x2u) {
			rx_mosi |= 1u << bit;
		}
		if (mode == 0) {
			wr(lsm_gpio + 4, rd(lsm_gpio + 4) & ~0x1u);
		}
	}
	wr(lsm_gpio + 4, rd(lsm_gpio + 4) | 0x9u);      /* CS_N and CLK high */
	say("tsens: 6: LSM6DSM SPI mode %d WHO_AM_I: MISO %02x, MOSI %02x (wants 6a on one of them; ff is hi-Z under the pull-up)\n",
	    mode, rx_miso, rx_mosi);
	sleep_ms(1);
}

static void
probe_lsm_lines(void)
{
	uint32_t con, pud, dat, con1, pud1, dat1;

	lsm_gpio = ml_io_map(PINCTRL_SHUB_PA, 0x1000);
	if (!lsm_gpio) {
		say("tsens: 6: the SHUB pin block could not be mapped\n");
		return;
	}
	con = rd(lsm_gpio);
	pud = rd(lsm_gpio + 8);
	dat = rd(lsm_gpio + 4);
	con1 = rd(lsm_gpio + 0x20);
	pud1 = rd(lsm_gpio + 0x28);
	dat1 = rd(lsm_gpio + 0x24);
	say("tsens: 6: gph0 as found: CON %08x DAT %x PUD %08x; gph1 CON %08x DAT %x PUD %08x\n", con,
	    dat & 0xf, pud, con1, dat1 & 0x7, pud1);
	/* a) every line an input, against each SoC pull in turn */
	static const struct { int pull; const char *name; } pulls[3] = { { 3, "up" }, { 1, "down" }, { 0, "none" } };

	for (int i = 0; i < 3; i++) {
		uint32_t p = 0;

		for (int pin = 0; pin < 4; pin++) {
			lsm_pin(pin, 0, pulls[i].pull);
		}
		for (int pin = 0; pin < 3; pin++) {
			p |= (uint32_t)pulls[i].pull << (2 * pin);
		}
		wr(lsm_gpio + 0x20, con1 & ~0xfffu);    /* gph1-0..2 in */
		wr(lsm_gpio + 0x28, (pud1 & ~0x3fu) | p);
		sleep_ms(1);
		say("tsens: 6: pull %s: gph0 DAT %x (CLK MOSI MISO CS_N), gph1 DAT %x (INT1 INT2 -)\n",
		    pulls[i].name, rd(lsm_gpio + 4) & 0xf, rd(lsm_gpio + 0x24) & 0x7);
	}
	/* b) SPI, both modes, both data lines */
	lsm_spi_capture(3);
	lsm_spi_capture(0);
	/* c) I2C idle levels, then identity, normal and with SCL/SDA swapped; CS_N held high */
	lsm_pin(3, 1, 0);
	wr(lsm_gpio + 4, rd(lsm_gpio + 4) | 0x8u);
	lsm_pin(2, 0, 0);
	for (int swap = 0; swap < 2; swap++) {
		lsm_scl_pin = swap ? 1 : 0;
		lsm_sda_pin = swap ? 0 : 1;
		lsm_line(lsm_scl_pin, true);
		lsm_line(lsm_sda_pin, true);
		sleep_ms(1);
		say("tsens: 6: I2C %s idle released: SCL pin %d reads %u, SDA pin %d reads %u, SA0 reads %u\n",
		    swap ? "swapped" : "normal", lsm_scl_pin, (rd(lsm_gpio + 4) >> lsm_scl_pin) & 1u,
		    lsm_sda_pin, (rd(lsm_gpio + 4) >> lsm_sda_pin) & 1u, (rd(lsm_gpio + 4) >> 2) & 1u);
		for (int k = 0; k < 2; k++) {
			uint8_t addr = k == 0 ? 0x6a : 0x6b, who = 0;
			bool acks[3] = { false, false, false };

			(void)lsm_i2c_reg(addr, 0x0f, &who, acks);
			say("tsens: 6: I2C %s address %02x WHO_AM_I: ACKs %d %d %d, value %02x (wants 6a)\n",
			    swap ? "swapped" : "normal", addr, acks[0], acks[1], acks[2], who);
		}
	}
	lsm_scl_pin = 0;
	lsm_sda_pin = 1;
	wr(lsm_gpio + 4, dat);
	wr(lsm_gpio, con);
	wr(lsm_gpio + 8, pud);
	wr(lsm_gpio + 0x24, dat1);
	wr(lsm_gpio + 0x20, con1);
	wr(lsm_gpio + 0x28, pud1);
	say("tsens: 6: gph0 put back: CON %08x PUD %08x; gph1 CON %08x PUD %08x\n", rd(lsm_gpio),
	    rd(lsm_gpio + 8), rd(lsm_gpio + 0x20), rd(lsm_gpio + 0x28));
}


/* step 3: what is written to the chips (all volatile: gone at power off) */
static void
configure(void)
{
	if (found[LSM].bus) {
		(void)chip_write(LSM, 0x12, 0x01);      /* CTRL3_C: software reset */
		sleep_ms(20);
		(void)chip_write(LSM, 0x12, 0x44);      /* block data update, address increment */
		(void)chip_write(LSM, 0x10, 0x4c);      /* accelerometer: 104 Hz, 8 g */
		(void)chip_write(LSM, 0x11, 0x4c);      /* gyroscope: 104 Hz, 2000 dps */
	}
	if (found[TMD].bus) {
		(void)chip_write(TMD, 0x81, 35);        /* ATIME: about 100 ms of light integration */
		(void)chip_write(TMD, 0x80, 0x07);      /* ENABLE: power, light, proximity */
	}
	if (found[BH].bus) {
		(void)chip_write(BH, 0x00, 0x03);       /* CONTROL: power and conversion on */
	}
}

static void
read_motion(void)
{
	uint8_t b[12];
	int32_t in[3], out[3];

	if (!found[LSM].bus || chip_read(LSM, 0x22, b, sizeof(b))) {
		return;
	}
	for (int i = 0; i < 3; i++) {
		in[i] = tsens_le16(b + 6 + 2 * i);
	}
	tsens_turn(axes_accel, in, out);
	post(HAKIOS_SENSOR_ACCEL, TSENS_ACCEL_RANGE_G, out[0], out[1], out[2]);
	for (int i = 0; i < 3; i++) {
		in[i] = tsens_le16(b + 2 * i);
	}
	tsens_turn(axes_accel, in, out);
	post(HAKIOS_SENSOR_GYRO, 0, tsens_gyro_counts(out[0]), tsens_gyro_counts(out[1]), tsens_gyro_counts(out[2]));
}

static void
read_compass(int32_t last[3])
{
	uint8_t status = 0, b[6];
	int32_t in[3], out[3];

	if (!found[MMC].bus || chip_write(MMC, 0x1b, 0x21)) {     /* one measurement, with the chip's set/reset */
		return;
	}
	for (int i = 0; i < 5 && !(status & 0x40); i++) {
		sleep_ms(4);
		(void)chip_read(MMC, 0x18, &status, 1);
	}
	if (!(status & 0x40) || chip_read(MMC, 0x00, b, sizeof(b))) {
		return;
	}
	for (int i = 0; i < 3; i++) {
		in[i] = tsens_mag_counts((uint32_t)(b[2 * i] << 8 | b[2 * i + 1]));
	}
	tsens_turn(axes_mag, in, out);
	memcpy(last, out, sizeof(out));
	post(HAKIOS_SENSOR_MAG, 0, out[0], out[1], out[2]);
}

static void
read_around(int32_t last[2])
{
	uint8_t b[2];
	static bool near;

	if (found[TMD].bus && !chip_read(TMD, 0x9c, b, 2)) {
		uint32_t p = (uint32_t)(b[0] | b[1] << 8);

		near = tsens_near(near, p, near_counts);
		last[1] = (int32_t)p;
		post(HAKIOS_SENSOR_PROXIMITY, 0, near, (int32_t)p, 0);
	}
	/* light: not calibrated, the clear channel's counts as lux */
	if (found[BH].bus && !chip_read(BH, 0x14, b, 2)) {
		last[0] = b[0] | b[1] << 8;
	} else if (found[TMD].bus && !chip_read(TMD, 0x94, b, 2)) {
		last[0] = b[0] | b[1] << 8;
	} else {
		return;
	}
	post(HAKIOS_SENSOR_LIGHT, 0, last[0], 0, 0);
}

static void
tsens_thread(void *argument, __unused wait_result_t result)
{
	uint32_t step = (uint32_t)(uintptr_t)argument, force = 0;
	int32_t mag[3] = { 0 }, around[2] = { 0 };

	if (!look()) {
		return;
	}
	{
		uint32_t ldo = 0;

		if (PE_parse_boot_argn("tsens_ldo", &ldo, sizeof(ldo)) && ldo != 0) {
			look_ldos();
		}
	}
	if (step < 2) {
		return;
	}
	PE_parse_boot_argn("tsens_force", &force, sizeof(force));
	if (hub_running() && !force) {
		say("tsens: the hub is out of reset and would be on these buses too: stopped here (tsens_force=1 goes on)\n");
		return;
	}
	if (step == 4) {
		probe_bh();
		probe_lsm_spi();
		say("tsens: 4: done\n");
		return;
	}
	if (step == 5) {
		probe_lsm_i2c();
		say("tsens: 5: done\n");
		return;
	}
	if (step == 6) {
		probe_lsm_lines();
		say("tsens: 6: done\n");
		return;
	}
	scan();
	if (step < 3) {
		return;
	}
	configure();
	sleep_ms(120);
	for (uint32_t tick = 0;; tick++) {
		read_motion();                  /* every 20 ms */
		if (tick % 5 == 2) {
			read_compass(mag);
		}
		if (tick % 10 == 5) {
			read_around(around);
		}
		if (tick % 250 == 0) {          /* about every 5 s */
			uint8_t b[6] = { 0 };

			if (found[LSM].bus) {
				(void)chip_read(LSM, 0x28, b, sizeof(b));
			}
			say("tsens: accel raw %d %d %d, mag %d %d %d, light %d, proximity %d, queue lost %u, bus errors %llu %llu "
			    "%llu %llu\n", tsens_le16(b), tsens_le16(b + 2), tsens_le16(b + 4), mag[0], mag[1], mag[2], around[0], around[1], q_lost,
			    buses[0].errors, buses[1].errors, buses[2].errors, buses[3].errors);
		}
		sleep_ms(20);
	}
}

/*
 * tchub=1, stage 1 of the CHUB design: the hub's inherited state, read only. The PMU reset registers are the ones
 * every tsens step already read with the CPU in reset (configuration, status, option with bit 15 clear), read twice
 * so a changing value is seen as changing. The CMU QCH words are read because the design names them and a CMU read
 * turns nothing on. The mailbox at 0x11980000 and the SRAM at 0x11200000 are deliberately not read: which mailbox
 * offsets hold version and status, and whether reading them clears an interrupt, is not closed in a manufacturer
 * source, and whether the SRAM answers with the domain as found is the very thing not known. No event is generated,
 * the CPU is not released and nothing is written.
 */
static void
tchub_look(void)
{
	vm_offset_t pmu_block = ml_io_map(PMU_CHUB_PA, 0x1000);
	vm_offset_t qch = ml_io_map(CMU_QCH_PA, 0x1000);

	if (!pmu_block || !qch) {
		say("tchub: 1: a block could not be mapped\n");
		return;
	}
	for (int i = 0; i < 2; i++) {
		say("tchub: 1: read %d: configuration %08x, status %08x, option %08x (bit 15: %s), "
		    "QCH %08x, QCH CM4 %08x\n", i, rd(pmu_block + 0xd20), rd(pmu_block + 0xd24),
		    rd(pmu_block + 0xd28), (rd(pmu_block + 0xd28) & 0x8000) ? "released" : "in reset",
		    rd(qch + 0x10), rd(qch + 0x18));
		sleep_ms(100);
	}
	say("tchub: 1: mailbox and SRAM not read (offsets and read side effects not closed); nothing written\n");
	say("tchub: 1: done\n");
}

/*
 * tchub=2, stage 2 of the CHUB design: load the firmware into the hub SRAM without releasing its CPU, without a
 * mailbox event and stopping before the option register. The map is the bootargs inside the bootloader image at
 * SRAM+256, read in stage 0 from this phone's vendor and closed against the manufacturer driver's structure
 * (drivers/staging/nanohub/chub_ipc.h, facts only): magic "Nanohub OS", ipc_version 190128, then start/end pairs
 * bl 0..0x800, code 0x800..0x2a800, ipc 0x2a800..0x2ec00, ram 0x2ec00..0x40000, shared 0x40000..0x40000 and
 * dump 0..0x40000. The driver zeroes the SRAM, copies the bootloader to the base and the OS to code_start, and
 * only later, in its power-on path, writes boot mode and hub clock, adjusts QCH and releases the CPU; those are
 * stage 3 here and are not touched. Its IPC map initialisation also writes inside the SRAM and raises a mailbox
 * event, which this stage does not do either.
 *
 * The firmware bytes are embedded only in the test image, through hakios.troika_chub_fw.h generated on the build
 * machine from this phone's own vendor and never committed: the bootloader, os.checked_0 and, since the stage 3
 * boot on 2027-01-02 asked for it by number, os.checked_1 for the multi-OS request stages 3 and 4 answer.
 * Without that header, or with a size or SHA-256 that does not match stage 0 and the read-only extraction,
 * nothing is written.
 */
#if __has_include("hakios.troika_chub_fw.h")
#include "hakios.troika_chub_fw.h"
#define TCHUB_HAVE_FW 1
#endif

/* SHA-256, written here so the load can check the embedded firmware before writing any of it. */
static const uint32_t tchub_sha_k[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

static uint32_t
tchub_rotr(uint32_t x, int n)
{
	return (x >> n) | (x << (32 - n));
}

static void
tchub_sha256(const unsigned char *data, uint32_t len, unsigned char out[32])
{
	uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
	uint64_t bits = (uint64_t)len * 8;
	uint32_t total = ((len + 9 + 63) / 64) * 64;

	for (uint32_t base = 0; base < total; base += 64) {
		uint32_t w[64];
		for (int i = 0; i < 16; i++) {
			uint32_t v = 0;
			for (int j = 0; j < 4; j++) {
				uint32_t at = base + i * 4 + j;
				unsigned char c = 0;
				if (at < len) {
					c = data[at];
				} else if (at == len) {
					c = 0x80;
				} else if (at >= total - 8) {
					c = (unsigned char)(bits >> (8 * (total - 1 - at)));
				}
				v = (v << 8) | c;
			}
			w[i] = v;
		}
		for (int i = 16; i < 64; i++) {
			uint32_t s0 = tchub_rotr(w[i - 15], 7) ^ tchub_rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
			uint32_t s1 = tchub_rotr(w[i - 2], 17) ^ tchub_rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
			w[i] = w[i - 16] + s0 + w[i - 7] + s1;
		}
		uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
		for (int i = 0; i < 64; i++) {
			uint32_t s1 = tchub_rotr(e, 6) ^ tchub_rotr(e, 11) ^ tchub_rotr(e, 25);
			uint32_t ch = (e & f) ^ (~e & g);
			uint32_t t1 = hh + s1 + ch + tchub_sha_k[i] + w[i];
			uint32_t s0 = tchub_rotr(a, 2) ^ tchub_rotr(a, 13) ^ tchub_rotr(a, 22);
			uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
			uint32_t t2 = s0 + maj;
			hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
		}
		h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
	}
	for (int i = 0; i < 8; i++) {
		out[i * 4] = (unsigned char)(h[i] >> 24);
		out[i * 4 + 1] = (unsigned char)(h[i] >> 16);
		out[i * 4 + 2] = (unsigned char)(h[i] >> 8);
		out[i * 4 + 3] = (unsigned char)h[i];
	}
}

static bool
tchub_hash_is(const unsigned char *data, uint32_t len, const unsigned char want[32])
{
	unsigned char got[32];
	tchub_sha256(data, len, got);
	for (int i = 0; i < 32; i++) {
		if (got[i] != want[i]) {
			return false;
		}
	}
	return true;
}

static uint32_t
tchub_le32(const unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void
tchub_state(uint32_t stage, const char *when, vm_offset_t pmu_block, vm_offset_t qch)
{
	say("tchub: %u: %s: configuration %08x, status %08x, option %08x (bit 15: %s), QCH %08x, QCH CM4 %08x\n",
	    stage, when, rd(pmu_block + 0xd20), rd(pmu_block + 0xd24), rd(pmu_block + 0xd28),
	    (rd(pmu_block + 0xd28) & 0x8000) ? "released" : "in reset", rd(qch + 0x10), rd(qch + 0x18));
}

/* the embedded firmware against stage 0, before anything is written anywhere */
static bool
tchub_fw_ok(uint32_t stage)
{
#ifndef TCHUB_HAVE_FW
	say("tchub: %u: no firmware embedded in this image (hakios.troika_chub_fw.h absent); nothing written\n", stage);
	return false;
#else
	/*
	 * Stage 0 sizes and the hashes the read-only extraction of both vendor slots recorded, checked
	 * against the generated header, which the build script makes from those same files with slot to
	 * slot comparison. All nine OS variants are embedded because the variant the firmware asks for
	 * changed between boots (1, then 2).
	 */
	{
		struct {
			const char *name;
			const unsigned char *data;
			uint32_t length;
			uint32_t want_length;
			const unsigned char *header;
		} fw[10] = {
			{ "bl.unchecked", tchub_bl, TCHUB_BL_LENGTH, 1016, tchub_bl_sha256 },
			{ "os.checked_0", tchub_os, TCHUB_OS_LENGTH, 113340, tchub_os_sha256 },
			{ "os.checked_1", tchub_os1, TCHUB_OS1_LENGTH, 144476, tchub_os1_sha256 },
			{ "os.checked_2", tchub_os2, TCHUB_OS2_LENGTH, 151308, tchub_os2_sha256 },
			{ "os.checked_3", tchub_os3, TCHUB_OS3_LENGTH, 136828, tchub_os3_sha256 },
			{ "os.checked_4", tchub_os4, TCHUB_OS4_LENGTH, 143660, tchub_os4_sha256 },
			{ "os.checked_5", tchub_os5, TCHUB_OS5_LENGTH, 142412, tchub_os5_sha256 },
			{ "os.checked_6", tchub_os6, TCHUB_OS6_LENGTH, 149244, tchub_os6_sha256 },
			{ "os.checked_7", tchub_os7, TCHUB_OS7_LENGTH, 134740, tchub_os7_sha256 },
			{ "os.checked_8", tchub_os8, TCHUB_OS8_LENGTH, 141572, tchub_os8_sha256 },
		};
		for (int i = 0; i < 10; i++) {
			unsigned char got[32];
			int bad = 0;
			if (fw[i].length != fw[i].want_length || !tchub_variant_fits(fw[i].length)) {
				say("tchub: %u: embedded %s is %u bytes, stage 0 recorded %u; nothing written\n",
				    stage, fw[i].name, fw[i].length, fw[i].want_length);
				return false;
			}
			tchub_sha256(fw[i].data, fw[i].length, got);
			for (int j = 0; j < 32; j++) {
				if (got[j] != fw[i].header[j]) {
					bad++;
				}
			}
			if (bad) {
				say("tchub: %u: embedded %s hash mismatch: %d bytes vs header\n",
				    stage, fw[i].name, bad);
				say("tchub: %u: nothing written\n", stage);
				return false;
			}
		}
	}
	say("tchub: %u: firmware sizes and SHA-256 match stage 0 (bl %d bytes, os.checked_0 to "
	    "os.checked_8 embedded)\n", stage, TCHUB_BL_LENGTH);

	/* The bootargs inside the bootloader image declare the map; check it before trusting any offset. */
	const unsigned char *map = tchub_bl + 256;
	static const char magic[11] = "Nanohub OS";
	for (int i = 0; i < 10; i++) {
		if (map[i] != (unsigned char)magic[i]) {
			say("tchub: %u: bootargs magic is not Nanohub OS; nothing written\n", stage);
			return false;
		}
	}
	uint32_t ipc_version = tchub_le32(map + 16);
	uint32_t bl_start = tchub_le32(map + 20), bl_end = tchub_le32(map + 24);
	uint32_t code_start = tchub_le32(map + 28), code_end = tchub_le32(map + 32);
	uint32_t ipc_start = tchub_le32(map + 36), ipc_end = tchub_le32(map + 40);
	uint32_t ram_start = tchub_le32(map + 44), ram_end = tchub_le32(map + 48);
	uint32_t shared_start = tchub_le32(map + 52), shared_end = tchub_le32(map + 56);
	uint32_t dump_start = tchub_le32(map + 60), dump_end = tchub_le32(map + 64);
	uint32_t bootmode_word = tchub_le32(map + 72);
	say("tchub: %u: bootargs ipc_version %u, bl %x..%x, code %x..%x, ipc %x..%x, ram %x..%x, shared %x..%x, dump %x..%x, "
	    "chubclk %u, bootmode %u, runtimelog %u as embedded\n",
	    stage, ipc_version, bl_start, bl_end, code_start, code_end, ipc_start, ipc_end, ram_start, ram_end,
	    shared_start, shared_end, dump_start, dump_end, tchub_le32(map + 68),
	    bootmode_word & 0xffff, bootmode_word >> 16);
	if (ipc_version != 190128 || bl_start != 0 || bl_end != 0x800 || code_start != 0x800 || code_end != 0x2a800 ||
	    ipc_start != 0x2a800 || ipc_end != 0x2ec00 || ram_start != 0x2ec00 || ram_end != CHUB_SRAM_SIZE ||
	    shared_start != CHUB_SRAM_SIZE || shared_end != CHUB_SRAM_SIZE || dump_start != 0 ||
	    dump_end != CHUB_SRAM_SIZE || TCHUB_BL_LENGTH > bl_end - bl_start ||
	    TCHUB_OS_LENGTH > code_end - code_start || !tchub_variant_fits(TCHUB_OS_LENGTH)) {
		say("tchub: %u: bootargs map does not match the stage 0 map; nothing written\n", stage);
		return false;
	}
	return true;
#endif
}

/* zero the SRAM, bootloader at its base, OS at the code offset, whole SRAM read back; no second load */
static bool
tchub_load_sram(uint32_t stage, vm_offset_t sram)
{
#ifdef TCHUB_HAVE_FW
	for (uint32_t at = 0; at < CHUB_SRAM_SIZE; at += 4) {
		wr(sram + at, 0);
	}
	for (uint32_t at = 0; at < TCHUB_BL_LENGTH; at += 4) {
		wr(sram + at, tchub_le32(tchub_bl + at));
	}
	for (uint32_t at = 0; at < TCHUB_OS_LENGTH; at += 4) {
		wr(sram + 0x800 + at, tchub_le32(tchub_os + at));
	}
	say("tchub: %u: SRAM zeroed, bootloader at 0 (%d bytes), OS at %x (%d bytes); option register not touched yet\n",
	    stage, TCHUB_BL_LENGTH, 0x800, TCHUB_OS_LENGTH);

	uint32_t bad = 0, first_bad = 0;
	for (uint32_t at = 0; at < CHUB_SRAM_SIZE; at += 4) {
		uint32_t want = 0;
		if (at < TCHUB_BL_LENGTH) {
			want = tchub_le32(tchub_bl + at);
		} else if (at >= 0x800 && at < 0x800 + TCHUB_OS_LENGTH) {
			want = tchub_le32(tchub_os + (at - 0x800));
		}
		if (rd(sram + at) != want) {
			if (bad == 0) {
				first_bad = at;
			}
			bad++;
		}
	}
	if (bad) {
		say("tchub: %u: read-back differs in %u words, first at SRAM+%x; not loading again\n", stage, bad, first_bad);
		return false;
	}
	say("tchub: %u: read-back identical over the whole %u KiB SRAM\n", stage, CHUB_SRAM_SIZE / 1024);
	return true;
#else
	(void)sram;
	say("tchub: %u: no firmware embedded; SRAM not written\n", stage);
	return false;
#endif
}

static void
tchub_load(void)
{
	vm_offset_t pmu_block = ml_io_map(PMU_CHUB_PA, 0x1000);
	vm_offset_t qch = ml_io_map(CMU_QCH_PA, 0x1000);

	if (!pmu_block || !qch) {
		say("tchub: 2: a block could not be mapped; nothing written\n");
		return;
	}
	tchub_state(2, "before", pmu_block, qch);
	if (rd(pmu_block + 0xd28) & 0x8000) {
		say("tchub: 2: the hub CPU is not in reset; refusing to load, nothing written\n");
		return;
	}
	if (!tchub_fw_ok(2)) {
		return;
	}
	vm_offset_t sram = ml_io_map(CHUB_SRAM_PA, CHUB_SRAM_SIZE);
	if (!sram) {
		say("tchub: 2: the SRAM could not be mapped; nothing written\n");
		return;
	}
	bool ok = tchub_load_sram(2, sram);

	tchub_state(2, "after", pmu_block, qch);
	say("tchub: 2: %s; CPU not released, no mailbox event, boot mode, hub clock and QCH untouched\n",
	    ok ? "done" : "failed");
}

/*
 * tchub=3 and tchub=4, stages 3 and 4 of the CHUB design: release the hub CPU in the manufacturer's order and
 * prove it alive, then (stage 4) read what it announces without turning any sensor on. The direct tsens path
 * is not started in this image: one owner per chip, and the firmware takes the buses it configures.
 *
 * Every offset and value is a fact from the manufacturer's GPL kernel (LineageOS/android_kernel_motorola_
 * exynos9610, drivers/staging/nanohub and the Exynos 9610 CAL tables), read for facts, no code copied; the
 * reasoning is in docs/troika/SENSORES.md. The probe order there: enable the APM DLL and switch the SHUB bus
 * mux to it, prepare and enable chub_bus, cmgp_usi01, cmgp_usi03 and cmgp_i2c in that order, and configure
 * the BAAW window. The power-on order: zero and load the SRAM, initialise the IPC map in it, ISSR0 with
 * os_load, chubclk, bootmode and runtimelog in the bootargs, the register dump on, the CM4 QCH adjusted,
 * bit 15 of the option register, wait for bit 0 of the configuration, the QCH readjusted, and the alive
 * event. The embedded bootargs bootmode is 1, which the driver reads as multi-OS: the first OS asks for the
 * variant it wants in ISSR1/ISSR2 and the AP downloads that variant over the code region, writes ISSR0 with
 * os_load and the ready value 99 as the pair ISSR1 = 99, ISSR2 = 0, and proves alive again. The stage 3 boot
 * on 2027-01-02 asked for variant 1 (ISSR1 00000001, ISSR2 00000000) and stopped there, because only
 * os.checked_0 was embedded; os.checked_1 is embedded now too, 144476 bytes in the 172032-byte code region,
 * and a request for a variant other than 0 and 1 is still named and stops the stage there, without releasing
 * again; that number is what the next image must embed.
 */
#define CHUB_MAILBOX_PA 0x11980000UL
#define CHUB_DUMP_PA    0x111f0000UL
#define CHUB_BAAW_PA    0x11100000UL
#define CMU_APM_PA      0x11800000UL
#define SYSREG_APM_PA   0x11810000UL
#define DLL_APM_PA      0x118b0000UL
#define CMU_SHUB_PA     0x11000000UL
/* mailbox offsets: generation, clear and status for the two directions, version, the shared registers */
#define MBOX_INTGR0 0x008
#define MBOX_INTCR0 0x00c
#define MBOX_INTSR0 0x014
#define MBOX_INTGR1 0x01c
#define MBOX_INTCR1 0x020
#define MBOX_INTSR1 0x028
#define MBOX_VERSION 0x070
#define MBOX_ISSR(n) (0x080 + 4 * (n))
/* the IPC map inside the SRAM, at the bootargs ipc offset: sizes from the manufacturer's structures */
#define IPC_BASE 0x2a800
#define IPC_DATA_C2A (IPC_BASE + 116)
#define IPC_DATA_A2C (IPC_BASE + 4548)
#define IPC_EVT_C2A (IPC_BASE + 8980)
#define IPC_EVT_A2C (IPC_BASE + 9616)
#define IPC_SENSORMAP (IPC_BASE + 10264)
#define IPC_MAGIC_AT (IPC_BASE + 96)
#define IPC_LOGBUF_SIZE_AT (IPC_BASE + 10320 + 6728)
#define IPC_LOGBUF_RAW_SIZE_AT (IPC_BASE + 10320 + 6760)

struct tchub_hw {
	vm_offset_t pmu, qch, sram, mailbox, dump, baaw, cmu_apm, sysreg_apm, dll_apm, cmu_shub, cmu_cmgp;
	uint32_t stage;
	uint32_t seq;
};

static bool
tchub_wait_bit(vm_offset_t at, uint32_t mask, bool want, uint32_t tries, uint32_t usec)
{
	for (uint32_t i = 0; i < tries; i++) {
		if (((rd(at) & mask) != 0) == want) {
			return true;
		}
		delay_for_interval(usec, NSEC_PER_USEC);
	}
	return ((rd(at) & mask) != 0) == want;
}

static void
tchub_hw_state(struct tchub_hw *hw, const char *when)
{
	tchub_state(hw->stage, when, hw->pmu, hw->qch);
	say("tchub: %u: %s: mailbox INTSR0 %08x INTSR1 %08x ISSR %08x %08x %08x %08x, BAAW %08x %08x %08x %08x, "
	    "dump %08x\n", hw->stage, when, rd(hw->mailbox + MBOX_INTSR0), rd(hw->mailbox + MBOX_INTSR1),
	    rd(hw->mailbox + MBOX_ISSR(0)), rd(hw->mailbox + MBOX_ISSR(1)), rd(hw->mailbox + MBOX_ISSR(2)),
	    rd(hw->mailbox + MBOX_ISSR(3)), rd(hw->baaw), rd(hw->baaw + 4), rd(hw->baaw + 8), rd(hw->baaw + 12),
	    rd(hw->dump));
	say("tchub: %u: %s: DLL n_dco %08x, DLL ctrl %08x lock %08x, mux dll user %08x, mux shub bus %08x, "
	    "div shub bus %08x, gate shub bus %08x, user mux shub %08x\n", hw->stage, when,
	    rd(hw->dll_apm + 4), rd(hw->sysreg_apm + 0x440), rd(hw->sysreg_apm + 0x444),
	    rd(hw->cmu_apm + 0x120), rd(hw->cmu_apm + 0x1000), rd(hw->cmu_apm + 0x1800),
	    rd(hw->cmu_apm + 0x2010), rd(hw->cmu_shub + 0x100));
	say("tchub: %u: %s: cmgp mux/div usi01 %08x/%08x usi03 %08x/%08x i2c %08x/%08x, gates usi01 %08x %08x %08x, "
	    "usi03 %08x %08x %08x, i2c %08x %08x %08x, QCH usi01 %08x usi03 %08x i2c01 %08x\n", hw->stage, when,
	    rd(hw->cmu_cmgp + 0x100c), rd(hw->cmu_cmgp + 0x180c), rd(hw->cmu_cmgp + 0x1014),
	    rd(hw->cmu_cmgp + 0x1814), rd(hw->cmu_cmgp + 0x1004), rd(hw->cmu_cmgp + 0x1804),
	    rd(hw->cmu_cmgp + 0x2080), rd(hw->cmu_cmgp + 0x2084), rd(hw->cmu_cmgp + 0x204c),
	    rd(hw->cmu_cmgp + 0x2090), rd(hw->cmu_cmgp + 0x2094), rd(hw->cmu_cmgp + 0x2054),
	    rd(hw->cmu_cmgp + 0x2020), rd(hw->cmu_cmgp + 0x2024), rd(hw->cmu_cmgp + 0x2044),
	    rd(hw->cmu_cmgp + 0x3048), rd(hw->cmu_cmgp + 0x3050), rd(hw->cmu_cmgp + 0x3018));
}

/* the APM DLL, in the manufacturer's order and values; the rate it makes is read back, not assumed */
static bool
tchub_dll_enable(struct tchub_hw *hw)
{
	wr(hw->dll_apm + 4, 0x1574);
	wr(hw->sysreg_apm + 0x440, 0x111);
	if (!tchub_wait_bit(hw->sysreg_apm + 0x444, 1, true, 1000, 10)) {
		say("tchub: %u: the APM DLL did not lock (lock register %08x); stopping before the release\n",
		    hw->stage, rd(hw->sysreg_apm + 0x444));
		return false;
	}
	wr(hw->cmu_apm + 0x120, rd(hw->cmu_apm + 0x120) | (1u << 4));
	if (!tchub_wait_bit(hw->cmu_apm + 0x120, 1u << 7, false, 100, 1)) {
		say("tchub: %u: the DLL user mux stayed busy (%08x); stopping before the release\n",
		    hw->stage, rd(hw->cmu_apm + 0x120));
		return false;
	}
	wr(hw->cmu_apm + 0x1000, rd(hw->cmu_apm + 0x1000) | 1u);
	if (!tchub_wait_bit(hw->cmu_apm + 0x1000, 1u << 16, false, 100, 1)) {
		say("tchub: %u: the SHUB bus mux stayed busy (%08x); stopping before the release\n",
		    hw->stage, rd(hw->cmu_apm + 0x1000));
		return false;
	}
	say("tchub: %u: APM DLL enabled and locked, SHUB bus mux on the DLL branch (n_dco %08x, muxes %08x %08x)\n",
	    hw->stage, rd(hw->dll_apm + 4), rd(hw->cmu_apm + 0x120), rd(hw->cmu_apm + 0x1000));
	return true;
}

/*
 * The probe clocks, enabled in the manufacturer's order. Enabling a clock there turns its leaf gates on;
 * it does not choose muxes or dividers, so none is chosen here either: mux and divider values are read and
 * logged, and the bus rate told to the firmware is computed from them as found. The CMGP gates and
 * Q-channels are the ones the direct path already proved on these buses; no controller is reset and no pin
 * is touched, because the firmware configures its own buses.
 */
static uint32_t
tchub_clocks_enable(struct tchub_hw *hw)
{
	static const uint32_t cmgp_gates[] = { 0x2080, 0x2084, 0x204c, 0x2090, 0x2094, 0x2054, 0x2020, 0x2024, 0x2044 };
	static const uint32_t cmgp_qch[] = { 0x3048, 0x3050, 0x3018 };
	uint32_t user_mux, div, rate;

	wr(hw->cmu_apm + 0x2010, rd(hw->cmu_apm + 0x2010) | (3u << 20));	/* chub_bus gate */
	for (uint32_t i = 0; i < sizeof(cmgp_gates) / sizeof(cmgp_gates[0]); i++) {
		wr(hw->cmu_cmgp + cmgp_gates[i], rd(hw->cmu_cmgp + cmgp_gates[i]) | (3u << 20));
	}
	for (uint32_t i = 0; i < sizeof(cmgp_qch) / sizeof(cmgp_qch[0]); i++) {
		wr(hw->cmu_cmgp + cmgp_qch[i], rd(hw->cmu_cmgp + cmgp_qch[i]) | 3u);
	}
	user_mux = rd(hw->cmu_shub + 0x100);
	div = rd(hw->cmu_apm + 0x1800);
	rate = tchub_clock_hz((user_mux & (1u << 4)) != 0, div & 7, rd(hw->dll_apm + 4));
	say("tchub: %u: clocks enabled in probe order chub_bus, cmgp_usi01, cmgp_usi03, cmgp_i2c; user mux %08x "
	    "(%s branch), divider %08x, so chubclk is %u Hz as found\n", hw->stage, user_mux,
	    (user_mux & (1u << 4)) ? "divided DLL" : "RCO", div, rate);
	return rate;
}

static void
tchub_baaw_config(struct tchub_hw *hw)
{
	wr(hw->baaw, 0x40300);
	wr(hw->baaw + 4, 0x40800);
	wr(hw->baaw + 8, 0x11900);
	wr(hw->baaw + 12, 0x80000003);
	say("tchub: %u: BAAW window %08x %08x %08x %08x read back\n", hw->stage, rd(hw->baaw), rd(hw->baaw + 4),
	    rd(hw->baaw + 8), rd(hw->baaw + 12));
}

/* the IPC map the driver initialises in the SRAM before the OS is downloaded; the area is zeroed by the load */
static void
tchub_ipc_map_init(struct tchub_hw *hw)
{
	static const char magic[10] = "IPC magic";

	for (uint32_t i = 0; i < 10; i += 4) {
		uint32_t word = 0;

		for (uint32_t j = 0; j < 4 && i + j < 10; j++) {
			word |= (uint32_t)(uint8_t)magic[i + j] << (8 * j);
		}
		wr(hw->sram + IPC_MAGIC_AT + i, word);
	}
	wr(hw->sram + IPC_LOGBUF_SIZE_AT, 84 * 80);
	wr(hw->sram + IPC_LOGBUF_RAW_SIZE_AT, 0x4400 - 17088);
	say("tchub: %u: IPC map initialised at SRAM+%x (magic, log buffer %u, raw log %u)\n", hw->stage, IPC_BASE,
	    rd(hw->sram + IPC_LOGBUF_SIZE_AT), rd(hw->sram + IPC_LOGBUF_RAW_SIZE_AT));
}

/* one alive event: ISSR3 = 1, generation bit 15, answer bit 31 of INTSR0, cleared in INTCR0 */
static bool
tchub_alive_once(struct tchub_hw *hw, uint32_t wait_ms)
{
	wr(hw->mailbox + MBOX_ISSR(3), 1);
	wr(hw->mailbox + MBOX_INTGR1, 1u << 15);
	for (uint32_t waited = 0; waited < wait_ms; waited += 10) {
		if (rd(hw->mailbox + MBOX_INTSR0) & (1u << 31)) {
			wr(hw->mailbox + MBOX_INTCR0, 1u << 31);
			return true;
		}
		sleep_ms(10);
	}
	return false;
}

static bool
tchub_alive(struct tchub_hw *hw, uint32_t sends)
{
	for (uint32_t i = 0; i < sends; i++) {
		sleep_ms(100);
		if (tchub_alive_once(hw, 200)) {
			say("tchub: %u: alive answered on send %u of %u\n", hw->stage, i + 1, sends);
			return true;
		}
		say("tchub: %u: alive send %u of %u unanswered (INTSR0 %08x, ISSR %08x %08x %08x %08x)\n",
		    hw->stage, i + 1, sends, rd(hw->mailbox + MBOX_INTSR0), rd(hw->mailbox + MBOX_ISSR(0)),
		    rd(hw->mailbox + MBOX_ISSR(1)), rd(hw->mailbox + MBOX_ISSR(2)), rd(hw->mailbox + MBOX_ISSR(3)));
	}
	return false;
}

/*
 * Stage 4 only, after alive: what the firmware announces, read without turning any sensor on. The mailbox
 * version register, the SensorMap in the IPC area, and two host packets over the IPC queues: OS/HW versions
 * (reason 0x1000, no payload) and the app list (reason 0x1002, an index in, id/version/size out, until it
 * stops answering). No READ or WRITE reason, no sensor command, no calibration.
 */
static void
tchub_drain_events(struct tchub_hw *hw)
{
	vm_offset_t evt = hw->sram + IPC_EVT_C2A;
	uint32_t eq = rd(evt + 600), dq = rd(evt + 604);

	for (uint32_t guard = 0; dq != eq && guard < 64; guard++) {
		vm_offset_t entry = evt + (dq % 50) * 12;
		uint32_t irq = rd(entry + 4);

		say("tchub: %u: hub event %u on irq %u (status %u)\n", hw->stage, rd(entry), irq, rd(entry + 8));
		wr(entry + 8, 0);
		if (irq < 16) {
			/* the pending byte for this irq in the event control, after eq/dq/full/empty/irq */
			vm_offset_t pending = evt + 620 + irq;
			uint32_t word = rd(pending & ~(vm_offset_t)3);

			wr(pending & ~(vm_offset_t)3, word & ~(0xffu << (8 * (pending & 3))));
			wr(hw->mailbox + MBOX_INTCR0, 1u << (16 + irq));
		}
		dq = (dq + 1) % 50;
		wr(evt + 604, dq);
	}
	uint32_t status = rd(hw->mailbox + MBOX_INTSR0);

	if (status & 0xffff0000u) {
		wr(hw->mailbox + MBOX_INTCR0, status & 0xffff0000u);
	}
}

static bool
tchub_ipc_send(struct tchub_hw *hw, const uint8_t *packet, uint32_t len)
{
	vm_offset_t data = hw->sram + IPC_DATA_A2C;
	vm_offset_t evt = hw->sram + IPC_EVT_A2C;
	uint32_t eq = rd(data), dq = rd(data + 4);

	if (eq >= 16 || dq >= 16 || (eq + 1) % 16 == dq) {
		say("tchub: %u: the AP-to-hub data queue is full or corrupt (eq %u, dq %u)\n", hw->stage, eq, dq);
		return false;
	}
	vm_offset_t channel = data + 16 + eq * 276;

	for (uint32_t at = 0; at < len; at += 4) {
		uint32_t word = 0;

		for (uint32_t i = 0; i < 4 && at + i < len; i++) {
			word |= (uint32_t)packet[at + i] << (8 * i);
		}
		wr(channel + 4 + at, word);
	}
	wr(channel, len);
	wr(data, (eq + 1) % 16);

	/* one event, data channel 0, on the first generation bit the hub has not taken */
	uint32_t evt_eq = rd(evt + 600), evt_dq = rd(evt + 604);

	if (evt_eq >= 50 || evt_dq >= 50 || (evt_eq + 1) % 50 == evt_dq) {
		say("tchub: %u: the AP-to-hub event queue is full or corrupt (eq %u, dq %u)\n", hw->stage, evt_eq, evt_dq);
		return false;
	}
	vm_offset_t entry = evt + evt_eq * 12;

	wr(entry, 0);
	wr(entry + 8, 1);
	wr(evt + 600, (evt_eq + 1) % 50);
	for (uint32_t irq = 0; irq < 14; irq++) {
		vm_offset_t pending = evt + 620 + irq;
		uint32_t byte = (rd(pending & ~(vm_offset_t)3) >> (8 * (pending & 3))) & 0xff;

		if (byte == 0 && (rd(hw->mailbox + MBOX_INTSR1) & (1u << irq)) == 0) {
			uint32_t word = rd(pending & ~(vm_offset_t)3);

			wr(pending & ~(vm_offset_t)3, word | (1u << (8 * (pending & 3))));
			wr(entry + 4, irq);
			wr(hw->mailbox + MBOX_INTGR1, 1u << irq);
			return true;
		}
	}
	say("tchub: %u: no free generation bit for the data event (INTSR1 %08x)\n", hw->stage,
	    rd(hw->mailbox + MBOX_INTSR1));
	return false;
}

/* collect packets for a while; returns the reply payload length, or -1, naming what arrived */
static int
tchub_ipc_query(struct tchub_hw *hw, uint32_t reason, const uint8_t *data, uint32_t data_len,
    uint8_t *reply, uint32_t reply_max)
{
	uint8_t packet[TCHUB_PACKET_MAX];
	uint32_t seq = ++hw->seq;
	uint32_t len = tchub_packet_build(packet, seq, reason, data, data_len);
	bool acked = false;

	if (len == 0 || !tchub_ipc_send(hw, packet, len)) {
		say("tchub: %u: query reason %x seq %u could not be sent\n", hw->stage, reason, seq);
		return -1;
	}
	say("tchub: %u: query reason %x seq %u sent (%u bytes)\n", hw->stage, reason, seq, len);
	for (uint32_t waited = 0; waited < 2000; waited += 10) {
		vm_offset_t queue = hw->sram + IPC_DATA_C2A;
		uint32_t eq = rd(queue), dq = rd(queue + 4);

		tchub_drain_events(hw);
		if (eq >= 16 || dq >= 16) {
			say("tchub: %u: the hub-to-AP data queue is corrupt (eq %u, dq %u)\n", hw->stage, eq, dq);
			return -1;
		}
		if (eq == dq) {
			sleep_ms(10);
			continue;
		}
		vm_offset_t channel = queue + 16 + dq * 276;
		uint32_t size = rd(channel);
		uint8_t got[TCHUB_PACKET_MAX];
		uint32_t got_seq = 0, got_reason = 0, payload = 0;

		wr(queue + 4, (dq + 1) % 16);
		if (size > sizeof(got)) {
			say("tchub: %u: a hub packet of %u bytes does not fit; dropped\n", hw->stage, size);
			continue;
		}
		for (uint32_t at = 0; at < size; at += 4) {
			uint32_t word = rd(channel + 4 + at);

			for (uint32_t i = 0; i < 4 && at + i < size; i++) {
				got[at + i] = (uint8_t)(word >> (8 * i));
			}
		}
		{
			/* replies arrive with a leading ff byte before the sync; the CRC decides the framing */
			uint32_t off = 0;
			bool ok = tchub_packet_ok(got, size, &got_seq, &got_reason, &payload);

			if (!ok && size > 1 && got[1] == TCHUB_PACKET_SYNC) {
				if (tchub_packet_ok(got + 1, size - 1, &got_seq, &got_reason, &payload)) {
					off = 1;
					ok = true;
				} else if (size > 2 &&
				    tchub_packet_ok(got + 1, size - 2, &got_seq, &got_reason, &payload)) {
					off = 1;
					ok = true;
				}
			}
			if (!ok) {
				say("tchub: %u: a hub packet of %u bytes failed sync, length or CRC:", hw->stage, size);
				for (uint32_t i = 0; i < size && i < 32; i++) {
					say(" %02x", got[i]);
				}
				say("\n");
				continue;
			}
			if (off) {
				for (uint32_t i = 0; i + off < size; i++) {
					got[i] = got[i + off];
				}
			}
		}
		say("tchub: %u: hub packet seq %u reason %x payload %u bytes\n", hw->stage, got_seq, got_reason, payload);
		if (got_seq != seq) {
			continue;
		}
		if (got_reason == 0) {
			acked = true;
			continue;
		}
		if (got_reason == 1 || got_reason == 2) {
			say("tchub: %u: query reason %x was %s\n", hw->stage, reason, got_reason == 1 ? "NACKed" : "busy");
			return -1;
		}
		uint32_t copy = payload < reply_max ? payload : reply_max;

		for (uint32_t i = 0; i < copy; i++) {
			reply[i] = got[TCHUB_PACKET_HEADER + i];
		}
		if (!acked) {
			say("tchub: %u: the reply came without an ACK first; taken as the reply\n", hw->stage);
		}
		return (int)payload;
	}
	say("tchub: %u: query reason %x seq %u timed out (acked %d, INTSR0 %08x)\n", hw->stage, reason, seq,
	    acked, rd(hw->mailbox + MBOX_INTSR0));
	return -1;
}

/*
 * Stages 5 and 6: sensors through the hub. The command is the contexthub ConfigCmd (see the header
 * file for the format and its source), sent as a WRITE packet; batches arrive as READ packets, either
 * pushed by the firmware or answering a READ poll, and both are taken as they come. One sensor at a
 * time in stage 5, LSM6DSM first (accelerometer, then gyroscope), then the three the direct path
 * already proved, for comparison. Stage 6 enables all five and publishes them on
 * /dev/hakios-sensors for as long as the phone runs.
 */
static int
tchub_ipc_recv(struct tchub_hw *hw, uint32_t timeout_ms, uint8_t *payload, uint32_t payload_max,
    uint32_t *reason_out, uint32_t *seq_out)
{
	for (uint32_t waited = 0; waited < timeout_ms; waited += 10) {
		vm_offset_t queue = hw->sram + IPC_DATA_C2A;
		uint32_t eq = rd(queue), dq = rd(queue + 4);

		tchub_drain_events(hw);
		if (eq >= 16 || dq >= 16) {
			say("tchub: %u: the hub-to-AP data queue is corrupt (eq %u, dq %u)\n", hw->stage, eq, dq);
			return -1;
		}
		if (eq == dq) {
			sleep_ms(10);
			continue;
		}
		vm_offset_t channel = queue + 16 + dq * 276;
		uint32_t size = rd(channel);
		uint8_t got[TCHUB_PACKET_MAX];
		uint32_t got_seq = 0, got_reason = 0, got_payload = 0;

		wr(queue + 4, (dq + 1) % 16);
		if (size > sizeof(got)) {
			say("tchub: %u: a hub packet of %u bytes does not fit; dropped\n", hw->stage, size);
			continue;
		}
		for (uint32_t at = 0; at < size; at += 4) {
			uint32_t word = rd(channel + 4 + at);

			for (uint32_t i = 0; i < 4 && at + i < size; i++) {
				got[at + i] = (uint8_t)(word >> (8 * i));
			}
		}
		/* replies arrive with a leading ff byte before the sync; the CRC decides the framing */
		uint32_t off = 0;
		bool ok = tchub_packet_ok(got, size, &got_seq, &got_reason, &got_payload);

		if (!ok && size > 1 && got[1] == TCHUB_PACKET_SYNC) {
			if (tchub_packet_ok(got + 1, size - 1, &got_seq, &got_reason, &got_payload)) {
				off = 1;
				ok = true;
			} else if (size > 2 && tchub_packet_ok(got + 1, size - 2, &got_seq, &got_reason, &got_payload)) {
				off = 1;
				ok = true;
			}
		}
		if (!ok) {
			say("tchub: %u: a hub packet of %u bytes failed sync, length or CRC:", hw->stage, size);
			for (uint32_t i = 0; i < size && i < 32; i++) {
				say(" %02x", got[i]);
			}
			say("\n");
			continue;
		}
		uint32_t copy = got_payload < payload_max ? got_payload : payload_max;

		for (uint32_t i = 0; i < copy; i++) {
			payload[i] = got[off + TCHUB_PACKET_HEADER + i];
		}
		*reason_out = got_reason;
		*seq_out = got_seq;
		return (int)got_payload;
	}
	return -1;
}

static bool
tchub_sensor_cmd(struct tchub_hw *hw, uint8_t sensor_type, uint8_t cmd, uint32_t rate_hz)
{
	uint8_t config[TCHUB_CONFIG_CMD_LEN];
	uint8_t packet[TCHUB_PACKET_MAX];
	uint32_t seq = ++hw->seq;
	uint32_t len;

	tchub_config_cmd(config, sensor_type, cmd, rate_hz, cmd == 0 ? ~0ULL : 1000000000ULL);
	len = tchub_packet_build(packet, seq, TCHUB_REASON_WRITE, config, sizeof(config));
	if (len == 0 || !tchub_ipc_send(hw, packet, len)) {
		say("tchub: %u: sensor type %u cmd %u could not be sent\n", hw->stage, sensor_type, cmd);
		return false;
	}
	say("tchub: %u: sensor type %u cmd %u at %u Hz sent (WRITE seq %u)\n", hw->stage, sensor_type, cmd,
	    rate_hz, seq);
	return true;
}

struct tchub_batch_stats {
	uint32_t batches, samples, flushes, expected;
	int32_t first[3], last[3];
	bool have;
};

/* one READ payload: parse it as a sensor batch, publish it if asked, and say what it carried */
static void
tchub_batch(struct tchub_hw *hw, const uint8_t *payload, uint32_t len, bool publish,
    struct tchub_batch_stats *stats)
{
	if (len < 16) {
		say("tchub: %u: a READ payload of %u bytes is too short for a batch:", hw->stage, len);
		for (uint32_t i = 0; i < len && i < 32; i++) {
			say(" %02x", payload[i]);
		}
		say("\n");
		return;
	}
	uint32_t evt = tchub_le32(payload);
	uint32_t type = evt - 0x200;
	uint64_t reference = 0;
	uint32_t num = payload[12], flushes = payload[13];
	bool three = (num > 0 && len >= 12 + num * 16);
	uint32_t sample_len = three ? 16 : 8;
	/* accelerometer batches (event 0x220) carry raw int16 counts, 10 bytes a sample */
	if (type == 32) {
		three = true;
		sample_len = 10;
	}

	for (int i = 0; i < 8; i++) {
		reference |= (uint64_t)payload[4 + i] << (8 * i);
	}
	if (stats->expected != 0 && type != stats->expected) {
		say("tchub: %u: leftover batch of type %u while reading type %u; not counted\n", hw->stage,
		    type, stats->expected);
		return;
	}
	if (evt < 0x200 || evt >= 0x300 || len < 12 + num * sample_len) {
		say("tchub: %u: a READ payload is not a sensor batch (event %x, %u bytes, %u samples claimed):",
		    hw->stage, evt, len, num);
		for (uint32_t i = 0; i < len && i < 32; i++) {
			say(" %02x", payload[i]);
		}
		say("\n");
		return;
	}
	if (stats->samples == 0 && num > 0) {
		say("tchub: %u: first batch payload %u bytes:", hw->stage, len);
		for (uint32_t i = 0; i < len && i < 80; i++) {
			say(" %02x", payload[i]);
		}
		say("\n");
	}
	stats->batches++;
	stats->flushes += flushes;
	for (uint32_t i = 0; i < num; i++) {
		const uint8_t *sample = payload + 12 + i * sample_len;
		int32_t v[3] = { 0, 0, 0 };

		if (type == 32) {
			for (int axis = 0; axis < 3; axis++) {
				v[axis] = (int16_t)(sample[4 + axis * 2] | sample[5 + axis * 2] << 8);
			}
		} else {
			for (int axis = 0; axis < (three ? 3 : 1); axis++) {
				v[axis] = tchub_f32_milli(tchub_le32(sample + 4 + axis * 4));
			}
		}
		stats->samples++;
		if (!stats->have) {
			stats->first[0] = v[0];
			stats->first[1] = v[1];
			stats->first[2] = v[2];
			stats->have = true;
			say("tchub: %u: sensor type %u first sample %d %d %d milli-units (reference %llu ns, "
			    "%u in batch, %u flushes)\n", hw->stage, type, v[0], v[1], v[2],
			    (unsigned long long)reference, num, flushes);
		}
		stats->last[0] = v[0];
		stats->last[1] = v[1];
		stats->last[2] = v[2];
		if (publish) {
			switch (type) {
			case 32:
				/* raw counts as the direct path publishes them, 4098 counts a g at +-8 g */
				post(HAKIOS_SENSOR_ACCEL, TSENS_ACCEL_RANGE_G, v[0], v[1], v[2]);
				break;
			case 6:
				post(HAKIOS_SENSOR_GYRO, 0, tchub_gyro_counts(v[0]), tchub_gyro_counts(v[1]),
				    tchub_gyro_counts(v[2]));
				break;
			case 8:
				post(HAKIOS_SENSOR_MAG, 0, tchub_mag_counts(v[0]), tchub_mag_counts(v[1]),
				    tchub_mag_counts(v[2]));
				break;
			case 12:
				post(HAKIOS_SENSOR_LIGHT, 0, v[0] / 1000, 0, 0);
				break;
			case 13:
				/* distance in milli-cm as reported; near is under 5 cm until measured */
				post(HAKIOS_SENSOR_PROXIMITY, 0, v[0] < 5000 ? 1 : 0, v[0], 0);
				break;
			default:
				break;
			}
		}
	}
}

/* collect whatever the hub sends for a while, polling with READ when it is quiet */
static void
tchub_collect(struct tchub_hw *hw, uint32_t seconds, bool publish, struct tchub_batch_stats *stats)
{
	uint32_t quiet_ms = 0;

	for (uint32_t waited = 0; waited < seconds * 1000; waited += 100) {
		uint8_t payload[255];
		uint32_t reason = 0, seq = 0;
		int got = tchub_ipc_recv(hw, 100, payload, sizeof(payload), &reason, &seq);

		if (got < 0) {
			quiet_ms += 100;
			if (quiet_ms >= 500) {
				/* the READ poll carries the AP boot time; an empty payload fails in the firmware */
				uint8_t packet[TCHUB_PACKET_MAX];
				uint8_t boottime[8];
				uint64_t ns = 0;
				uint32_t poll_seq = ++hw->seq;

				absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
				for (int i = 0; i < 8; i++) {
					boottime[i] = (uint8_t)(ns >> (8 * i));
				}
				uint32_t len = tchub_packet_build(packet, poll_seq, TCHUB_REASON_READ, boottime, 8);

				if (len != 0 && tchub_ipc_send(hw, packet, len)) {
					say("tchub: %u: READ poll seq %u sent\n", hw->stage, poll_seq);
				}
				quiet_ms = 0;
			}
			continue;
		}
		quiet_ms = 0;
		if (reason == 0) {
			say("tchub: %u: ACK for seq %u\n", hw->stage, seq);
		} else if (reason == 1 || reason == 2) {
			say("tchub: %u: seq %u was %s\n", hw->stage, seq, reason == 1 ? "NACKed" : "busy");
		} else if (reason == TCHUB_REASON_READ) {
			tchub_batch(hw, payload, (uint32_t)got, publish, stats);
		} else {
			say("tchub: %u: a hub packet seq %u reason %x payload %d bytes:", hw->stage, seq, reason, got);
			for (int i = 0; i < got && i < 32; i++) {
				say(" %02x", payload[i]);
			}
			say("\n");
		}
	}
}

/* the firmware's own log buffer in the IPC area: 80 entries of 84 bytes, text first */
static void
tchub_log_dump(struct tchub_hw *hw, const char *when)
{
	vm_offset_t base = hw->sram + IPC_BASE + 10320;
	uint32_t eq = rd(base + 6720), dq = rd(base + 6724);

	say("tchub: %u: firmware log %s (eq %u, dq %u):\n", hw->stage, when, eq, dq);
	for (uint32_t n = 0; n < 80; n++) {
		uint32_t at = ((dq + n) % 80) * 84;
		char line[75];
		uint32_t len = 0;

		for (uint32_t i = 0; i < 74; i++) {
			uint32_t word = rd(base + at + (i & ~3u));
			uint8_t byte = (uint8_t)(word >> (8 * (i & 3)));

			if (byte == 0) {
				break;
			}
			line[len++] = (byte >= 32 && byte < 127) ? (char)byte : '.';
		}
		line[len] = 0;
		if (len >= 4) {
			say("tchub: %u: log: %s\n", hw->stage, line);
		}
		if ((dq + n + 1) % 80 == eq % 80 && n > 0) {
			break;
		}
	}
}

/* one mailbox event on the AP-to-hub event queue (20 is WAKEUP in the manufacturer's enum) */
static void
tchub_wakeup_event(struct tchub_hw *hw)
{
	vm_offset_t evt = hw->sram + IPC_EVT_A2C;
	uint32_t eq = rd(evt + 600), dq = rd(evt + 604);

	if (eq >= 50 || dq >= 50 || (eq + 1) % 50 == dq) {
		say("tchub: %u: event queue full or corrupt (eq %u, dq %u); no wakeup sent\n", hw->stage, eq, dq);
		return;
	}
	vm_offset_t entry = evt + eq * 12;

	wr(entry, 20);
	wr(entry + 8, 1);
	wr(evt + 600, (eq + 1) % 50);
	for (uint32_t irq = 0; irq < 14; irq++) {
		vm_offset_t pending = evt + 620 + irq;
		uint32_t byte = (rd(pending & ~(vm_offset_t)3) >> (8 * (pending & 3))) & 0xff;

		if (byte == 0 && (rd(hw->mailbox + MBOX_INTSR1) & (1u << irq)) == 0) {
			uint32_t word = rd(pending & ~(vm_offset_t)3);

			wr(pending & ~(vm_offset_t)3, word | (1u << (8 * (pending & 3))));
			wr(entry + 4, irq);
			wr(hw->mailbox + MBOX_INTGR1, 1u << irq);
			say("tchub: %u: WAKEUP event sent on irq %u\n", hw->stage, irq);
			return;
		}
	}
	say("tchub: %u: no free generation bit for WAKEUP\n", hw->stage);
}

static bool
tchub_sensor_cfg_data(struct tchub_hw *hw, uint8_t sensor_type)
{
	uint8_t payload[TCHUB_CONFIG_CMD_LEN + 12] = { 0 };
	uint8_t packet[TCHUB_PACKET_MAX];
	uint32_t seq = ++hw->seq;
	uint32_t len;

	tchub_config_cmd(payload, sensor_type, 3, 0, 0);
	len = tchub_packet_build(packet, seq, TCHUB_REASON_WRITE, payload, sizeof(payload));
	if (len == 0 || !tchub_ipc_send(hw, packet, len)) {
		say("tchub: %u: cfg data for type %u could not be sent\n", hw->stage, sensor_type);
		return false;
	}
	say("tchub: %u: cfg data (12 zero bytes) for type %u sent (WRITE seq %u)\n", hw->stage, sensor_type, seq);
	return true;
}

static bool
tchub_stage5_one(struct tchub_hw *hw, uint8_t sensor_type, const char *name, uint32_t rate_hz)
{
	struct tchub_batch_stats stats = { 0 };

	stats.expected = sensor_type == 1 ? 32 : sensor_type;
	say("tchub: 5: %s (type %u) alone at %u Hz, latency 0\n", name, sensor_type, rate_hz);
	/* the boot that first sampled the accelerometer sent WAKEUP before enabling it */
	tchub_wakeup_event(hw);
	sleep_ms(500);
	if (!tchub_sensor_cmd(hw, sensor_type, 1, rate_hz)) {
		return false;
	}
	tchub_collect(hw, 5, false, &stats);
	tchub_sensor_cmd(hw, sensor_type, 2, rate_hz);
	tchub_collect(hw, 2, false, &stats);
	tchub_sensor_cmd(hw, sensor_type, 0, 0);
	{
		struct tchub_batch_stats drain = { 0 };

		drain.expected = stats.expected;

		tchub_collect(hw, 1, false, &drain);
		stats.batches += drain.batches;
		stats.samples += drain.samples;
	}
	if (!stats.have) {
		say("tchub: 5: %s gave no sample (%u batches); stopping here\n", name, stats.batches);
		return false;
	}
	say("tchub: 5: %s: %u batches, %u samples, %u flushes, first %d %d %d, last %d %d %d milli-units\n",
	    name, stats.batches, stats.samples, stats.flushes, stats.first[0], stats.first[1], stats.first[2],
	    stats.last[0], stats.last[1], stats.last[2]);
	return true;
}

static void
tchub_stage5_read(struct tchub_hw *hw)
{
	/*
	 * One sensor at a time, LSM6DSM first, with the firmware's internal types as observed in
	 * the sweep of 2027-01-02: accelerometer config 1 (event 32), gyroscope 6, magnetometer 8,
	 * light 12 in lux, proximity 13 in cm. Values are float SI milli-units as reported.
	 */
	bool accel = tchub_stage5_one(hw, 1, "accelerometer", 50);
	bool gyro = tchub_stage5_one(hw, 6, "gyroscope", 50);
	bool mag = tchub_stage5_one(hw, 8, "magnetometer", 10);
	bool light = tchub_stage5_one(hw, 12, "light", 5);
	bool prox = tchub_stage5_one(hw, 13, "proximity", 5);

	tchub_log_dump(hw, "at the end");
	say("tchub: 5: summary: accelerometer %s, gyroscope %s, magnetometer %s, light %s, proximity %s\n",
	    accel ? "samples" : "no sample", gyro ? "samples" : "no sample", mag ? "samples" : "no sample",
	    light ? "samples" : "no sample", prox ? "samples" : "no sample");
}

static void
tchub_stage6_publish(struct tchub_hw *hw)
{
	/* proven sensors first: enabling a not-ready LSM6DSM first left even these silent */
	static const struct { uint8_t type; const char *name; uint32_t rate; } sensors[5] = {
		{ 8, "magnetometer", 10 }, { 13, "proximity", 5 }, { 12, "light", 5 },
		{ 6, "gyroscope", 50 }, { 1, "accelerometer", 50 },
	};
	struct tchub_batch_stats stats = { 0 };

	tchub_wakeup_event(hw);
	sleep_ms(500);
	/* one at a time with a collect between: enabling all at once left every sensor silent */
	for (int i = 0; i < 5; i++) {
		if (!tchub_sensor_cmd(hw, sensors[i].type, 1, sensors[i].rate)) {
			say("tchub: 6: %s could not be enabled; publishing what is on\n", sensors[i].name);
		}
		tchub_collect(hw, 3, true, &stats);
		tchub_sensor_cmd(hw, sensors[i].type, 2, sensors[i].rate);
		tchub_collect(hw, 2, true, &stats);
		say("tchub: 6: after %s: %u batches, %u samples\n", sensors[i].name, stats.batches,
		    stats.samples);
	}
	say("tchub: 6: publishing on /dev/%s for as long as the phone runs\n", HAKIOS_SENSORS_NAME);
	for (;;) {
		uint32_t before = stats.samples;

		tchub_collect(hw, 10, true, &stats);
		/* stage 5 samples arrived in the flush window; flush every cycle */
		for (int i = 0; i < 5; i++) {
			tchub_sensor_cmd(hw, sensors[i].type, 2, sensors[i].rate);
		}
		tchub_collect(hw, 2, true, &stats);
		say("tchub: 6: %u batches, %u samples so far (%u in the last 10 s), %u flushes\n",
		    stats.batches, stats.samples, stats.samples - before, stats.flushes);
	}
}


static void
tchub_stage4_read(struct tchub_hw *hw)
{
	uint8_t reply[64];
	int got;

	say("tchub: %u: mailbox version register %08x\n", hw->stage, rd(hw->mailbox + MBOX_VERSION));
	{
		char magic[17] = { 0 };
		uint32_t index = rd(hw->sram + IPC_SENSORMAP + 16);

		for (uint32_t i = 0; i < 16; i++) {
			magic[i] = (char)(rd(hw->sram + IPC_SENSORMAP + (i & ~3u)) >> (8 * (i & 3)));
		}
		say("tchub: %u: SensorMap magic \"%s\", index %u\n", hw->stage, magic, index);
		for (uint32_t type = 0; type < 36; type++) {
			uint32_t at = IPC_SENSORMAP + 20 + type;
			uint32_t id = (rd(hw->sram + (at & ~3u)) >> (8 * (at & 3))) & 0xff;

			if (id != 0) {
				say("tchub: %u: SensorMap type %u has vendor id %u\n", hw->stage, type, id);
			}
		}
	}
	got = tchub_ipc_query(hw, 0x1000, NULL, 0, reply, sizeof(reply));
	if (got >= 12) {
		uint16_t v[6];

		for (int i = 0; i < 6; i++) {
			v[i] = (uint16_t)(reply[2 * i] | reply[2 * i + 1] << 8);
		}
		say("tchub: %u: versions hw type %04x, hw %04x, bootloader %04x, OS %04x, variant %08x\n",
		    hw->stage, v[0], v[1], v[2], v[3], (uint32_t)v[5] << 16 | v[4]);
	} else {
		say("tchub: %u: the versions query gave %d bytes, not the 12 expected\n", hw->stage, got);
	}
	for (uint32_t i = 0; i < 32; i++) {
		uint8_t index[4] = { (uint8_t)i, 0, 0, 0 };

		got = tchub_ipc_query(hw, 0x1002, index, 4, reply, sizeof(reply));
		if (got < 16) {
			say("tchub: %u: the app list ends at index %u (%d bytes)\n", hw->stage, i, got);
			break;
		}
		uint64_t app_id = 0;
		uint32_t app_ver = 0, app_size = 0;

		for (int j = 0; j < 8; j++) {
			app_id |= (uint64_t)reply[j] << (8 * j);
		}
		for (int j = 0; j < 4; j++) {
			app_ver |= (uint32_t)reply[8 + j] << (8 * j);
			app_size |= (uint32_t)reply[12 + j] << (8 * j);
		}
		say("tchub: %u: app %u id %016llx version %08x size %08x\n", hw->stage, i,
		    (unsigned long long)app_id, app_ver, app_size);
	}
	say("tchub: %u: nothing was turned on: no sensor command was sent\n", hw->stage);
}

static void
tchub_release(uint32_t stage)
{
	struct tchub_hw hw = { .stage = stage, .seq = 0 };
	uint32_t rate;
	bool alive = false;

	hw.pmu = ml_io_map(PMU_CHUB_PA, 0x1000);
	hw.qch = ml_io_map(CMU_QCH_PA, 0x1000);
	hw.sram = ml_io_map(CHUB_SRAM_PA, CHUB_SRAM_SIZE);
	hw.mailbox = ml_io_map(CHUB_MAILBOX_PA, 0x1000);
	hw.dump = ml_io_map(CHUB_DUMP_PA, 0x1000);
	hw.baaw = ml_io_map(CHUB_BAAW_PA, 0x1000);
	hw.cmu_apm = ml_io_map(CMU_APM_PA, 0x4000);
	hw.sysreg_apm = ml_io_map(SYSREG_APM_PA, 0x1000);
	hw.dll_apm = ml_io_map(DLL_APM_PA, 0x1000);
	hw.cmu_shub = ml_io_map(CMU_SHUB_PA, 0x1000);
	hw.cmu_cmgp = ml_io_map(CMU_CMGP_PA, 0x4000);
	if (!hw.pmu || !hw.qch || !hw.sram || !hw.mailbox || !hw.dump || !hw.baaw || !hw.cmu_apm ||
	    !hw.sysreg_apm || !hw.dll_apm || !hw.cmu_shub || !hw.cmu_cmgp) {
		say("tchub: %u: a block could not be mapped; nothing written\n", stage);
		return;
	}
	tchub_hw_state(&hw, "before");
	if (rd(hw.pmu + 0xd28) & 0x8000) {
		say("tchub: %u: the hub CPU is not in reset; refusing, nothing written and no second release\n", stage);
		return;
	}
	if (!tchub_fw_ok(stage)) {
		return;
	}
	say("tchub: %u: the direct tsens path is not started in this image; the hub takes its buses\n", stage);
	if (!tchub_dll_enable(&hw)) {
		tchub_hw_state(&hw, "after the DLL failure");
		return;
	}
	rate = tchub_clocks_enable(&hw);
	tchub_baaw_config(&hw);
	if (!tchub_load_sram(stage, hw.sram)) {
		tchub_hw_state(&hw, "after the load failure");
		return;
	}
	tchub_ipc_map_init(&hw);

	/* the power-on writes, in the manufacturer's order */
	wr(hw.mailbox + MBOX_ISSR(0), 1);
	wr(hw.sram + 256 + 68, rate);
	wr(hw.sram + 256 + 72, 0x7733 | (2u << 16));
	say("tchub: %u: ISSR0 os_load 1, bootargs chubclk %u, bootmode 7733, runtimelog 2 read back %u %08x\n",
	    stage, rate, rd(hw.sram + 256 + 68), rd(hw.sram + 256 + 72));
	wr(hw.dump, 1);
	{
		uint32_t qch_cm4 = rd(hw.qch + 0x18);

		wr(hw.qch + 0x18, (qch_cm4 & ~7u) | 4u);
		say("tchub: %u: register dump on (%08x), QCH CM4 %08x -> %08x\n", stage, rd(hw.dump),
		    qch_cm4, rd(hw.qch + 0x18));
	}
	wr(hw.pmu + 0xd28, rd(hw.pmu + 0xd28) | 0x8000);
	say("tchub: %u: option bit 15 set, option now %08x; this release is not repeated\n", stage,
	    rd(hw.pmu + 0xd28));
	{
		bool configured = false;

		for (uint32_t i = 0; i < 4 && !configured; i++) {
			sleep_ms(1000);
			configured = (rd(hw.pmu + 0xd20) & 1) != 0;
			say("tchub: %u: configuration %08x after %u s (bit 0 %s)\n", stage, rd(hw.pmu + 0xd20),
			    i + 1, configured ? "set" : "still clear");
		}
		if (!configured) {
			say("tchub: %u: configuration bit 0 never set; stopping, no second release\n", stage);
			tchub_hw_state(&hw, "after");
			return;
		}
	}
	{
		uint32_t qch_cm4 = rd(hw.qch + 0x18);

		wr(hw.qch + 0x18, (qch_cm4 & ~7u) | 6u);
		qch_cm4 = rd(hw.qch + 0x18);
		wr(hw.qch + 0x18, (qch_cm4 & ~7u) | 2u);
		say("tchub: %u: QCH CM4 readjusted through %08x to %08x\n", stage, qch_cm4, rd(hw.qch + 0x18));
	}

	/*
	 * Multi-OS first: the embedded bootmode is 1, so the first OS asks for its variant with the alive
	 * interrupt and the number in ISSR1/ISSR2. Wait for that request as the driver waits, then either
	 * answer it from what is embedded or name the variant this image does not carry.
	 */
	{
		bool requested = false;

		for (uint32_t waited = 0; waited < 2000 && !requested; waited += 10) {
			if (rd(hw.mailbox + MBOX_INTSR0) & (1u << 31)) {
				requested = true;
			} else {
				sleep_ms(10);
			}
		}
		if (requested) {
			uint32_t want = rd(hw.mailbox + MBOX_ISSR(1));

			wr(hw.mailbox + MBOX_INTCR0, 1u << 31);
			say("tchub: %u: multi-OS request: variant %u (ISSR1 %08x, ISSR2 %08x)\n", stage, want,
			    want, rd(hw.mailbox + MBOX_ISSR(2)));
			if (!tchub_variant_embedded(want)) {
				say("tchub: %u: variant %u is not embedded in this image (os.checked_0 to "
				    "os.checked_8 are); stopping here without a second release\n", stage, want);
				tchub_hw_state(&hw, "after");
				say("tchub: %u: failed at the multi-OS request; the CPU was released once\n", stage);
				return;
			}
			{
				/* the manufacturer's order: download over the code region, ISSR0, ready, alive */
				const unsigned char *variant = NULL;
				uint32_t variant_length = 0;

#ifdef TCHUB_HAVE_FW
				{
					static const unsigned char *variants[9] = {
						tchub_os, tchub_os1, tchub_os2, tchub_os3, tchub_os4,
						tchub_os5, tchub_os6, tchub_os7, tchub_os8
					};
					static const uint32_t variant_lengths[9] = {
						TCHUB_OS_LENGTH, TCHUB_OS1_LENGTH, TCHUB_OS2_LENGTH,
						TCHUB_OS3_LENGTH, TCHUB_OS4_LENGTH, TCHUB_OS5_LENGTH,
						TCHUB_OS6_LENGTH, TCHUB_OS7_LENGTH, TCHUB_OS8_LENGTH
					};
					variant = variants[want];
					variant_length = variant_lengths[want];
				}
				for (uint32_t at = 0; at < variant_length; at += 4) {
					wr(hw.sram + 0x800 + at, tchub_le32(variant + at));
				}
#endif
				(void)variant;
				wr(hw.mailbox + MBOX_ISSR(0), 1);
				wr(hw.mailbox + MBOX_ISSR(1), 99);
				wr(hw.mailbox + MBOX_ISSR(2), 0);
				say("tchub: %u: variant %u downloaded over the code region (%u bytes), ISSR0 1 and "
				    "ready 99 in ISSR1 with ISSR2 0 written\n", stage, want, variant_length);
			}
			alive = tchub_alive(&hw, 11);
		} else {
			say("tchub: %u: no multi-OS request in 2 s; proving alive directly\n", stage);
			alive = tchub_alive(&hw, 4);
		}
	}
	tchub_hw_state(&hw, "after");
	if (!alive) {
		say("tchub: %u: failed: no alive answer; no second release\n", stage);
		return;
	}
	say("tchub: %u: done: the hub CPU is out of reset and alive answered\n", stage);
	if (stage == 4) {
		tchub_stage4_read(&hw);
		tchub_hw_state(&hw, "after stage 4 reads");
		say("tchub: 4: done\n");
	}
	if (stage == 5) {
		tchub_stage5_read(&hw);
		tchub_hw_state(&hw, "after stage 5");
		say("tchub: 5: done\n");
	}
	if (stage == 6) {
		tchub_stage6_publish(&hw);
	}
}

/*
 * Fingerprint stage 2 (docs/troika/IMPRESSAO-DIGITAL.md), read only: ask the Kinibi TEE for its
 * information with the MC_FC_INFO fastcall, ids 0, 1, 16, 17 and 18. No trustlet is loaded, the
 * ET320 reader is not powered, no command goes to it, no finger data exists, RPMB is untouched.
 * Whether the secure monitor routes this before any initialisation is what this proves.
 */
static void
tkinibi_info(void)
{
	static const uint32_t ids[5] = { 0, 1, 16, 17, 18 };

	for (int i = 0; i < 5; i++) {
		register uint64_t x0 __asm__("x0") = 0xBF000002;
		register uint64_t x1 __asm__("x1") = ids[i];
		register uint64_t x2 __asm__("x2") = 0;
		register uint64_t x3 __asm__("x3") = 0;

		__asm__ volatile("smc #0" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3) : :
		    "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16",
		    "x17", "memory");
		say("tkinibi: info id %u: x0 %016llx x1 %016llx x2 %016llx x3 %016llx\n", ids[i],
		    (unsigned long long)x0, (unsigned long long)x1, (unsigned long long)x2,
		    (unsigned long long)x3);
	}
	say("tkinibi: done: no trustlet loaded, reader not powered, nothing written\n");
}


/*
 * Fingerprint stage 3 (docs/troika/IMPRESSAO-DIGITAL.md), design closed off-line 2027-01-02, compiled
 * only: nothing here has run on the phone. tkinibi=3 starts the Kinibi secure OS (MC_FC_INIT, the init
 * values, one empty N-SIQ, then INFO and N_YIELD until the state is 2) and asks it its version over MCP
 * (GET_VERSION); the two fingerprint trustlets are first read from the phone's own vendor partition and
 * their MCLF headers checked, but not loaded. tkinibi=3 tkinibi_ta=1 also opens and closes them, the
 * secure driver first and the fingerprint application second, as Android's order has it: no command is
 * sent to either, the ET320 reader is not powered, no finger data exists, and nothing is written to any
 * partition. Whether the secure OS writes its own protected storage (RPMB) when it starts or when a
 * trustlet loads is not known and is not claimed either way: this kernel asks for no storage and
 * answers no storage request.
 *
 * Facts, each from the Exynos 9610's own GPL MobiCore driver (drivers/gud/gud-exynos9610, read for
 * facts, no code copied) unless said: MC_FC_INIT 0xBF000001 and MC_FC_INFO 0xBF000002 (SMC32 fastcalls,
 * mci/mcifc.h; INFO is the one stage 2 saw answered), N_YIELD 3, N_SIQ 4; the MCI block's order and
 * sizes (nq.c: two 64-element notification queues, the 160-byte MCP buffer, 256 inter-world sessions
 * of 112 bytes, the 32-byte time); the init values' flags TIME|IWP and the S-SIQ's GIC number 486
 * (SPI 454 + 32, the tee node's interrupt in exynos9610.dtsi); MCP command numbers and the open
 * message's layout (mci/mcimcp.h), the login word "GPA1"; a buffer passed as a fake L1 table of plain
 * physical addresses, 512 to a table (mmu.c: WSM_L1 always, entries are page_to_phys and nothing
 * else); a daemon-loaded driver's TCI is one page, and none at all when its header says no control
 * interface (admin.c, mcp.c); the MCLF header's fields and service types (mci/mcloadformat.h: 1
 * driver, 2 SP trustlet, 3 system trustlet). An SP trustlet needs containers the daemon appends, so
 * one is refused here before any load. The stage's shape (one step per boot, a watcher, each call
 * logged, a bound on every wait where Android's driver loops for ever) follows the Galaxy S9
 * reference's architecture; no file of it was copied and its constants are not this phone's (its
 * fastcalls are 0xFF00000x, its S-SIQ is SPI 233, its tables carry PTE flags).
 *
 * The buffers are this file's own and are never freed: once the secure OS knows them, a run that ends
 * in a restart is what takes them back. The thread binds to the core it starts on, so the whole
 * sequence is one core's, and says which (MPIDR affinity); Android's scheduler thread is not pinned.
 */
extern uint64_t kvtophys(vm_offset_t va);
extern int cpu_number(void);
extern void *cpu_to_processor(int cpu);
extern void *thread_bind(void *processor);
extern int thread_block(void *continuation);

#define TK_FC_INIT		0xBF000001ull
#define TK_FC_INFO		0xBF000002ull
#define TK_N_YIELD		3ull
#define TK_N_SIQ		4ull
#define TK_STATE_NOT_INIT	0u
#define TK_STATE_BAD_INIT	1u
#define TK_STATE_INIT		2u
#define TK_STATE_HALT		3u
#define TK_MCI_VERSION		0x10007u	/* what stage 2 saw, and what this SoC's driver requires */
#define TK_SSIQ_GIC		486u		/* SPI 454 + 32 */

#define TK_MCI_BYTES		32768u
#define TK_QUEUE_ELEMS		64u
#define TK_QUEUE_RX		524u		/* 12 + 64 * 8 */
#define TK_QUEUES_LEN		1048u
#define TK_MCP			1048u
#define TK_MCP_LEN		160u		/* 16 of flags, then the 144-byte message */
#define TK_MESSAGE		(TK_MCP + 16)
#define TK_MESSAGE_LEN		(TK_MCP_LEN - 16)
#define TK_SESSIONS		1208u
#define TK_SESSIONS_LEN		(256u * 112)
#define TK_TIME			29880u
#define TK_TIME_LEN		32u
_Static_assert(TK_SESSIONS == TK_MCP + TK_MCP_LEN && TK_TIME == TK_SESSIONS + TK_SESSIONS_LEN &&
    TK_TIME + TK_TIME_LEN <= TK_MCI_BYTES, "the MCI block's layout");

#define TK_MCP_OPEN		1u
#define TK_MCP_CLOSE		3u
#define TK_MCP_GET_VERSION	9u
#define TK_MCP_RESPONSE		(1u << 31)
#define TK_MCP_CLOSE_FAILED	28u		/* close task failed: try again */
#define TK_WSM_INVALID		0u
#define TK_WSM_L1		3u
#define TK_GP_LOGIN		0x47504131u	/* "GPA1" */
#define TK_SERVICE_DRIVER	1u
#define TK_SERVICE_SP		2u
#define TK_SERVICE_SYSTEM	3u
#define TK_FLAG_NO_CONTROL	(1u << 1)	/* MCLF header flags: no control interface */
#define TK_WAIT_MS		30000u		/* one MCP answer, and the state after INIT */
#define TK_HANG_MS		30000u		/* one SMC not back after this: the watcher says so */

static uint8_t tk_mci[TK_MCI_BYTES] __attribute__((aligned(16384)));
static volatile uint64_t tk_call_began;		/* mach_absolute_time of the SMC under way, 0: none */
static const char *volatile tk_call_name;
static volatile uint32_t tk_finished;		/* the watcher stops when this is set */

/* The two trustlets of the fingerprint, as stage 1b listed them on this phone: name, size, service. */
#define TK_TA_MAX_PAGES		196u		/* 799985 bytes */
static uint8_t tk_driver_copy[16384] __attribute__((aligned(4096)));
static uint8_t tk_ta_copy[TK_TA_MAX_PAGES * 4096] __attribute__((aligned(4096)));
static uint64_t tk_tables[2][4][512] __attribute__((aligned(4096)));	/* image pmd/pte, TCI pmd/pte */
static uint8_t tk_tci[2][4096] __attribute__((aligned(4096)));

static struct tk_slot {
	const char *what;
	const char *path;
	uint32_t size;			/* stage 1b's size on this phone: another size stops the stage */
	uint32_t service;		/* the MCLF service type it must say */
	uint8_t uuid[16];
	uint8_t *copy;
	uint32_t copy_max;
	uint32_t session;
	uint32_t flags;			/* its MCLF header flags, once read */
} tk_slots[2] = {
	{ "the fingerprint reader's secure driver", "/app/mcRegistry/ffffffffd0000000000000000000000e.tlbin",
	    12527, TK_SERVICE_DRIVER,
	    { 0xff, 0xff, 0xff, 0xff, 0xd0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x0e },
	    tk_driver_copy, sizeof(tk_driver_copy), 0, 0 },
	{ "the fingerprint application", "/app/mcRegistry/ffffffff00000000000000000000000e.tlbin",
	    799985, TK_SERVICE_SYSTEM,
	    { 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x0e },
	    tk_ta_copy, sizeof(tk_ta_copy), 0, 0 },
};

static uint32_t
tk_get32(uint32_t offset)
{
	return *(volatile uint32_t *)(void *)(tk_mci + offset);
}

static void
tk_put32(uint32_t offset, uint32_t value)
{
	*(volatile uint32_t *)(void *)(tk_mci + offset) = value;
}

static void
tk_put64(uint32_t offset, uint64_t value)
{
	*(volatile uint64_t *)(void *)(tk_mci + offset) = value;
}

static uint32_t
tk_elapsed_ms(uint64_t began)
{
	uint64_t ns;

	absolutetime_to_nanoseconds(mach_absolute_time() - began, &ns);
	return (uint32_t)(ns / NSEC_PER_MSEC);
}

static void
tk_time_now(void)
{
	clock_sec_t seconds;
	clock_usec_t micro;
	uint64_t ns;

	clock_get_calendar_microtime(&seconds, &micro);
	tk_put64(TK_TIME, (uint64_t)seconds);
	tk_put64(TK_TIME + 8, (uint64_t)micro * 1000);
	absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
	tk_put64(TK_TIME + 16, ns / NSEC_PER_SEC);
	tk_put64(TK_TIME + 24, ns % NSEC_PER_SEC);
}

/* One SMC, logged with its four answers; with `last`, only when the answer differs from it. */
static void
tk_call(const char *name, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t answer[4],
    uint64_t last[4])
{
	register uint64_t x0 __asm__("x0") = a0;
	register uint64_t x1 __asm__("x1") = a1;
	register uint64_t x2 __asm__("x2") = a2;
	register uint64_t x3 __asm__("x3") = a3;
	uint64_t began = mach_absolute_time();

	tk_call_name = name;
	__atomic_store_n(&tk_call_began, began, __ATOMIC_RELEASE);
	__asm__ volatile ("dsb sy" ::: "memory");
	__asm__ volatile ("smc #0" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3) : :
	    "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16",
	    "x17", "memory");
	__atomic_store_n(&tk_call_began, 0, __ATOMIC_RELEASE);
	answer[0] = x0;
	answer[1] = x1;
	answer[2] = x2;
	answer[3] = x3;
	if (last == NULL || memcmp(answer + 1, last + 1, 3 * sizeof(uint64_t)) != 0) {
		uint64_t ns;

		absolutetime_to_nanoseconds(mach_absolute_time() - began, &ns);
		say("tkinibi: %s(x1 %#llx x2 %#llx x3 %#llx): %llu us: x0 %#llx x1 %#llx x2 %#llx x3 %#llx\n",
		    name, (unsigned long long)a1, (unsigned long long)a2, (unsigned long long)a3,
		    (unsigned long long)(ns / 1000), (unsigned long long)x0, (unsigned long long)x1,
		    (unsigned long long)x2, (unsigned long long)x3);
	}
	if (last != NULL) {
		memcpy(last, answer, 4 * sizeof(uint64_t));
	}
}

static void
tk_watch_thread(void *arg, __unused wait_result_t result)
{
	bool told = false;

	(void)arg;
	while (__atomic_load_n(&tk_finished, __ATOMIC_ACQUIRE) == 0) {
		uint64_t began = __atomic_load_n(&tk_call_began, __ATOMIC_ACQUIRE);

		if (began != 0 && tk_elapsed_ms(began) > TK_HANG_MS && !told) {
			told = true;
			say("tkinibi: %s has not come back after %u s: that core is inside the secure "
			    "OS; nothing more is asked of it in this boot\n", tk_call_name, TK_HANG_MS / 1000);
		}
		if (began == 0) {
			told = false;
		}
		sleep_ms(200);
	}
}

/* Read both trustlets from the phone's own vendor and check their headers. False: stop, nothing loaded. */
static bool
tk_preflight(void)
{
	uint64_t bytes = 0;
	int error = ENXIO;

	for (unsigned int i = 0; i < 240 && error != 0; i++) {
		error = hakios_ufs_read_partition("vendor", 0, NULL, 0, &bytes);
		if (error != 0) {
			sleep_ms(500);
		}
	}
	if (error != 0) {
		say("tkinibi: the vendor partition is not readable (%d): no INIT, nothing loaded\n", error);
		return false;
	}
	say("tkinibi: vendor readable, %llu bytes (vendor_a first, as the storage driver resolves it)\n",
	    (unsigned long long)bytes);
	for (unsigned int i = 0; i < 2; i++) {
		struct tk_slot *slot = &tk_slots[i];
		const uint8_t *data = NULL;
		uint64_t size = 0;
		uint32_t service;

		error = hakios_partition_file("vendor", "/vendor", slot->path, slot->copy_max, &data, &size);
		if (error != 0 || data == NULL) {
			say("tkinibi: %s could not be read from the vendor partition (%d, %llu bytes): "
			    "no INIT, nothing loaded\n", slot->path, error, (unsigned long long)size);
			return false;
		}
		if (size != slot->size) {
			say("tkinibi: %s is %llu bytes, not stage 1b's %u: no INIT, nothing loaded\n",
			    slot->path, (unsigned long long)size, slot->size);
			return false;
		}
		memcpy(slot->copy, data, (size_t)size);
		service = *(const uint32_t *)(const void *)(slot->copy + 0x10);
		slot->flags = *(const uint32_t *)(const void *)(slot->copy + 8);
		say("tkinibi: %s: %u bytes, MCLF version %#x flags %#x mem_type %#x service %u instances %u "
		    "driver_id %#x threads %u text %#x+%#x data %#x+%#x bss %#x entry %#x service_version %#x\n",
		    slot->path, slot->size,
		    *(const uint32_t *)(const void *)(slot->copy + 4), slot->flags,
		    *(const uint32_t *)(const void *)(slot->copy + 0xc), service,
		    *(const uint32_t *)(const void *)(slot->copy + 0x14),
		    *(const uint32_t *)(const void *)(slot->copy + 0x28),
		    *(const uint32_t *)(const void *)(slot->copy + 0x2c),
		    *(const uint32_t *)(const void *)(slot->copy + 0x30),
		    *(const uint32_t *)(const void *)(slot->copy + 0x34),
		    *(const uint32_t *)(const void *)(slot->copy + 0x38),
		    *(const uint32_t *)(const void *)(slot->copy + 0x3c),
		    *(const uint32_t *)(const void *)(slot->copy + 0x40),
		    *(const uint32_t *)(const void *)(slot->copy + 0x44),
		    *(const uint32_t *)(const void *)(slot->copy + 0x48));
		if (memcmp(slot->copy, "MCLF", 4) != 0 || memcmp(slot->copy + 0x18, slot->uuid, 16) != 0) {
			say("tkinibi: %s: its header's magic or uuid is not the file's name: no INIT\n", slot->path);
			return false;
		}
		if (service == TK_SERVICE_SP) {
			say("tkinibi: %s is an SP trustlet, which needs containers this stage does not "
			    "make: no INIT, nothing loaded\n", slot->path);
			return false;
		}
		if (service != slot->service) {
			say("tkinibi: %s says service %u, not the %u this stage expects for %s: no INIT\n",
			    slot->path, service, slot->service, slot->what);
			return false;
		}
	}
	return true;
}

/* The secure OS halted: its extended info, read only, as Android's driver reads it back. */
static void
tk_halted(void)
{
	static const uint32_t ids[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 19, 20, 21, 22 };
	uint64_t answer[4];

	for (unsigned int i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
		tk_call("INFO, extended", TK_FC_INFO, ids[i], 0, 0, answer, NULL);
	}
}

/* INIT, the init values, an empty N-SIQ, then INFO/N_YIELD until state 2. False: stop this boot. */
static bool
tk_start(void)
{
	uint64_t answer[4], last_info[4] = { 0 }, last_yield[4] = { 0 };
	uint64_t base = kvtophys((vm_offset_t)tk_mci), began;
	uint32_t looks = 0, yields = 0;

	tk_call("INFO", TK_FC_INFO, 0, 0, 0, answer, NULL);
	if (answer[1] != 0 || (uint32_t)answer[2] != TK_STATE_NOT_INIT) {
		say("tkinibi: before INIT: code %#llx state %#llx, not (0, 0): NO INIT\n",
		    (unsigned long long)answer[1], (unsigned long long)answer[2]);
		return false;
	}
	if ((uint32_t)answer[3] != TK_MCI_VERSION) {
		say("tkinibi: MCI %#llx, not stage 2's %#x: NO INIT\n",
		    (unsigned long long)answer[3], TK_MCI_VERSION);
		return false;
	}
	for (uint32_t offset = 0; offset < TK_MCI_BYTES; offset += 4096) {
		if (kvtophys((vm_offset_t)tk_mci + offset) != base + offset) {
			say("tkinibi: the MCI block is not contiguous at +%u: NO INIT\n", offset);
			return false;
		}
	}
	if (base == 0 || (base & 0xfff) != 0 || (base >> 48) != 0) {
		say("tkinibi: the MCI block at %#llx will not do: NO INIT\n", (unsigned long long)base);
		return false;
	}
	bzero(tk_mci, TK_MCI_BYTES);
	tk_put32(8, TK_QUEUE_ELEMS);
	tk_put32(TK_QUEUE_RX + 8, TK_QUEUE_ELEMS);
	tk_time_now();
	__asm__ volatile ("dsb sy" ::: "memory");
	say("tkinibi: the MCI block at %#llx, %u bytes; INIT next, the one state change of this stage\n",
	    (unsigned long long)base, TK_MCI_BYTES);
	tk_call("INIT", TK_FC_INIT, base & 0xffffffffull, ((base >> 32) << 16) | TK_QUEUES_LEN,
	    ((uint64_t)TK_MCP << 16) | TK_MCP_LEN, answer, NULL);
	if (answer[1] != 0) {
		say("tkinibi: INIT returned code %#llx: stopping\n", (unsigned long long)answer[1]);
		return false;
	}
	say("tkinibi: INIT's flags %#llx: %s\n", (unsigned long long)answer[2],
	    (answer[2] & 1) != 0 ? "LPAE tables" : "not LPAE");
	tk_put32(TK_MESSAGE, (1u << 1) | (1u << 2));	/* init values: TIME | IWP */
	tk_put32(TK_MESSAGE + 4, TK_SSIQ_GIC);
	tk_put32(TK_MESSAGE + 8, TK_TIME);
	tk_put32(TK_MESSAGE + 12, TK_TIME_LEN);
	tk_put32(TK_MESSAGE + 16, TK_SESSIONS);
	tk_put32(TK_MESSAGE + 20, TK_SESSIONS_LEN);
	__asm__ volatile ("dsb sy" ::: "memory");
	tk_call("N_SIQ", TK_N_SIQ, 0, 0, 0, answer, NULL);
	if (answer[1] != 0) {
		say("tkinibi: the first N-SIQ returned code %#llx: stopping\n", (unsigned long long)answer[1]);
		return false;
	}
	began = mach_absolute_time();
	for (;;) {
		uint32_t state;

		tk_call("INFO", TK_FC_INFO, 0, 0, 0, answer, last_info);
		looks++;
		state = (uint32_t)answer[2];
		if (answer[1] != 0) {
			say("tkinibi: INFO after INIT returned code %#llx: stopping\n",
			    (unsigned long long)answer[1]);
			return false;
		}
		if (state == TK_STATE_INIT) {
			say("tkinibi: state 2 (initialised) after %u looks and %u yields; MCI %#llx\n",
			    looks, yields, (unsigned long long)answer[3]);
			return true;
		}
		if (state != TK_STATE_NOT_INIT) {
			say("tkinibi: state %u after %u looks and %u yields: stopping\n", state, looks, yields);
			if (state == TK_STATE_HALT) {
				tk_halted();
			}
			return false;
		}
		if (tk_elapsed_ms(began) > TK_WAIT_MS) {
			say("tkinibi: still state 0 after %u s, %u looks and %u yields: stopping\n",
			    TK_WAIT_MS / 1000, looks, yields);
			return false;
		}
		for (int i = 0; i < 10; i++) {
			tk_call("N_YIELD", TK_N_YIELD, 0, 0, 0, answer, last_yield);
			yields++;
			if (answer[1] != 0) {
				say("tkinibi: N_YIELD returned code %#llx: stopping\n",
				    (unsigned long long)answer[1]);
				return false;
			}
		}
		sleep_ms(1);
	}
}

/* Queue a notification to the secure OS: the element, a barrier, the counter. */
static bool
tk_notify(uint32_t session, uint32_t payload)
{
	uint32_t write = tk_get32(0);
	uint32_t at = 12 + (write % TK_QUEUE_ELEMS) * 8;

	if (write - tk_get32(4) >= TK_QUEUE_ELEMS) {
		say("tkinibi: the queue to the secure OS is full\n");
		return false;
	}
	tk_put32(at, session);
	tk_put32(at + 4, payload);
	__asm__ volatile ("dmb sy" ::: "memory");
	tk_put32(0, write + 1);
	__asm__ volatile ("dsb sy" ::: "memory");
	return true;
}

/* Drain the queue from the secure OS; a notification for `session` sets *got and *payload. */
static void
tk_drain(uint32_t session, bool *got, uint32_t *payload)
{
	__asm__ volatile ("dsb sy" ::: "memory");
	while (tk_get32(TK_QUEUE_RX) != tk_get32(TK_QUEUE_RX + 4)) {
		uint32_t read = tk_get32(TK_QUEUE_RX + 4);
		uint32_t at = TK_QUEUE_RX + 12 + (read % TK_QUEUE_ELEMS) * 8;
		uint32_t from = tk_get32(at), value = tk_get32(at + 4);

		__asm__ volatile ("dmb sy" ::: "memory");
		tk_put32(TK_QUEUE_RX + 4, read + 1);
		__asm__ volatile ("dsb sy" ::: "memory");
		say("tkinibi: notification from session %#x, payload %#x%s\n", from, value,
		    (int32_t)value < 0 ? " (an exit code)" : "");
		if (from == session && !*got) {
			*payload = value;
			*got = true;
		}
	}
}

/* Give the secure OS time until a notification for `session` comes back. False: none, or a call failed. */
static bool
tk_wait(uint32_t session, uint32_t *payload)
{
	static uint64_t last_yield[4], last_siq[4];
	uint64_t answer[4], began = mach_absolute_time();
	bool got = false;
	int slice = 5;

	*payload = 0;
	for (;;) {
		bool idle, yield;

		tk_drain(session, &got, payload);
		if (got) {
			return true;
		}
		if (tk_elapsed_ms(began) > TK_WAIT_MS) {
			say("tkinibi: no notification for session %#x after %u s\n", session, TK_WAIT_MS / 1000);
			return false;
		}
		tk_time_now();
		idle = tk_get32(TK_MCP) == 0;		/* MCP flags: schedule */
		tk_put32(TK_MCP + 8, ~0u);		/* timeout_ms, as Android's before each call */
		yield = !idle && slice-- > 0;
		if (idle) {
			sleep_ms(1);
		}
		if (yield) {
			tk_call("N_YIELD", TK_N_YIELD, 0, 0, 0, answer, last_yield);
		} else {
			slice = 5;
			tk_call("N_SIQ", TK_N_SIQ, 0, 0, 0, answer, last_siq);
		}
		if (answer[1] != 0) {
			say("tkinibi: the scheduling call returned code %#llx: stopping\n",
			    (unsigned long long)answer[1]);
			return false;
		}
	}
}

/* The secure OS gets time for `ms` or until idle, draining notifications; an opened trustlet may exit. */
static bool
tk_let_run(uint32_t ms)
{
	static uint64_t last[4];
	uint64_t answer[4], began = mach_absolute_time();
	bool got = false;
	uint32_t payload = 0;
	int slice = 0;

	do {
		bool yield = slice-- > 0;

		if (!yield) {
			slice = 5;
		}
		tk_time_now();
		tk_put32(TK_MCP + 8, ~0u);
		tk_call(yield ? "N_YIELD" : "N_SIQ", yield ? TK_N_YIELD : TK_N_SIQ, 0, 0, 0, answer, last);
		if (answer[1] != 0) {
			say("tkinibi: it could not be given time (code %#llx)\n",
			    (unsigned long long)answer[1]);
			return false;
		}
		tk_drain(0xffffffffu, &got, &payload);
	} while (tk_get32(TK_MCP) != 0 && tk_elapsed_ms(began) < ms);
	return true;
}

static void
tk_message_clear(void)
{
	for (uint32_t i = 0; i < TK_MESSAGE_LEN; i += 4) {
		tk_put32(TK_MESSAGE + i, 0);
	}
}

/* A command is at TK_MESSAGE; its MCP result in *result. False: no usable answer came back. */
static bool
tk_mcp(const char *name, uint32_t id, uint32_t *result)
{
	uint64_t answer[4];
	uint32_t payload = 0;

	tk_put32(TK_MESSAGE, id);
	if (!tk_notify(0, 0)) {
		return false;
	}
	tk_call(name, TK_N_SIQ, 0, 0, 0, answer, NULL);
	if (answer[1] != 0 || !tk_wait(0, &payload)) {
		say("tkinibi: %s: no answer\n", name);
		return false;
	}
	if (tk_get32(TK_MESSAGE) != (id | TK_MCP_RESPONSE)) {
		say("tkinibi: %s: the answer's id is %#x, not %#x\n", name, tk_get32(TK_MESSAGE),
		    id | TK_MCP_RESPONSE);
		return false;
	}
	*result = tk_get32(TK_MESSAGE + 4);
	say("tkinibi: %s: MCP result %u\n", name, *result);
	return true;
}

static bool
tk_get_version(void)
{
	uint32_t result = 0;
	char product[65];

	tk_message_clear();
	if (!tk_mcp("GET_VERSION", TK_MCP_GET_VERSION, &result)) {
		return false;
	}
	for (uint32_t i = 0; i < 64; i++) {
		char c = (char)tk_mci[TK_MESSAGE + 8 + i];

		product[i] = c >= 0x20 && c < 0x7f ? c : '.';
	}
	product[64] = 0;
	say("tkinibi: GET_VERSION: product \"%s\", MCI %#x, SO %#x, MCLF %#x, container %#x, "
	    "mc_config %#x, tl_api %#x, dr_api %#x, nwd %#x\n", product,
	    tk_get32(TK_MESSAGE + 8 + 64), tk_get32(TK_MESSAGE + 8 + 68), tk_get32(TK_MESSAGE + 8 + 72),
	    tk_get32(TK_MESSAGE + 8 + 76), tk_get32(TK_MESSAGE + 8 + 80), tk_get32(TK_MESSAGE + 8 + 84),
	    tk_get32(TK_MESSAGE + 8 + 88), tk_get32(TK_MESSAGE + 8 + 92));
	return result == 0;
}

/* A buffer as a fake L1 table of plain physical addresses; the pmd page's address, 0 if it will not do. */
static uint64_t
tk_table(uint64_t *pmd, uint64_t *pte, const uint8_t *buffer, uint32_t length)
{
	uint32_t pages = (length + 4095) / 4096;

	if (length == 0 || pages > 512) {
		return 0;
	}
	bzero(pmd, 4096);
	bzero(pte, 4096);
	for (uint32_t i = 0; i < pages; i++) {
		uint64_t pa = kvtophys((vm_offset_t)buffer + (vm_offset_t)i * 4096);

		if (pa == 0 || (pa & 0xfff) != 0) {
			return 0;
		}
		pte[i] = pa;
	}
	pmd[0] = kvtophys((vm_offset_t)pte);
	__asm__ volatile ("dsb sy" ::: "memory");
	return kvtophys((vm_offset_t)pmd);
}

/* Open one trustlet, no command to it. False: it did not open; the result above says why. */
static bool
tk_open(unsigned int which)
{
	struct tk_slot *slot = &tk_slots[which];
	uint32_t result = 0;
	uint64_t image = tk_table(tk_tables[which][0], tk_tables[which][1], slot->copy, slot->size);
	uint64_t tci = 0;
	bool control = (slot->flags & TK_FLAG_NO_CONTROL) == 0;

	bzero(tk_tci[which], 4096);
	if (control) {
		tci = tk_table(tk_tables[which][2], tk_tables[which][3], tk_tci[which], 4096);
	}
	if (image == 0 || (control && tci == 0)) {
		say("tkinibi: %s: its buffers' tables will not do: no load\n", slot->path);
		return false;
	}
	say("tkinibi: opening %s (%s, %u bytes, TCI %s): no command will be sent to it\n", slot->what,
	    slot->path, slot->size, control ? "one zeroed page" : "none, its header says no control interface");
	tk_message_clear();
	for (uint32_t i = 0; i < 16; i += 4) {
		tk_put32(TK_MESSAGE + 4 + i, *(const uint32_t *)(const void *)(slot->copy + 0x18 + i));
	}
	tk_put64(TK_MESSAGE + 24, tci);			/* adr_tci_buffer */
	tk_put64(TK_MESSAGE + 32, image);		/* adr_load_data */
	tk_put32(TK_MESSAGE + 44, control ? 4096 : 0);	/* len_tci_buffer */
	tk_put32(TK_MESSAGE + 48, control ? TK_WSM_L1 : TK_WSM_INVALID);
	tk_put32(TK_MESSAGE + 52, TK_WSM_L1);		/* wsm_data_type */
	tk_put32(TK_MESSAGE + 60, slot->size);		/* len_load_data */
	tk_put32(TK_MESSAGE + 64, TK_GP_LOGIN);		/* login, identity all zero */
	if (!tk_mcp("OPEN_SESSION", TK_MCP_OPEN, &result)) {
		return false;
	}
	slot->session = tk_get32(TK_MESSAGE + 8);
	say("tkinibi: OPEN_SESSION %s: result %u, session %#x\n", slot->what, result, slot->session);
	if (result != 0 || slot->session == 0) {
		slot->session = 0;
		return false;
	}
	return true;
}

/* Close one trustlet. A secure driver may refuse to close; that is said, not hidden. */
static bool
tk_close(unsigned int which)
{
	struct tk_slot *slot = &tk_slots[which];
	uint32_t result = 0;

	if (slot->session == 0) {
		return true;
	}
	for (int tries = 0; tries < 10; tries++) {
		tk_message_clear();
		tk_put32(TK_MESSAGE + 4, slot->session);
		if (!tk_mcp("CLOSE_SESSION", TK_MCP_CLOSE, &result)) {
			return false;
		}
		if (result != TK_MCP_CLOSE_FAILED) {
			break;
		}
		sleep_ms(10);
	}
	say("tkinibi: CLOSE_SESSION %s: result %u\n", slot->what, result);
	if (result == 0) {
		slot->session = 0;
	}
	return result == 0;
}

static void
tk_thread(void *arg, __unused wait_result_t result)
{
	bool with_ta = arg != NULL;
	thread_t watcher;
	int cpu = cpu_number();

	(void)thread_bind(cpu_to_processor(cpu));
	(void)thread_block(NULL);
	say("tkinibi: stage 3%s on cpu %d, MPIDR affinity %#llx: the reader is not powered and no "
	    "command goes to it\n", with_ta ? " with trustlets" : " (INIT and version only)", cpu,
	    (unsigned long long)(__builtin_arm_rsr64("MPIDR_EL1") & 0xffffff));
	if (kernel_thread_start(tk_watch_thread, NULL, &watcher) == KERN_SUCCESS) {
		thread_deallocate(watcher);
	}
	if (tk_preflight() && tk_start() && tk_get_version()) {
		if (!with_ta) {
			say("tkinibi: done: the secure OS started and answered its version; no trustlet "
			    "was loaded, the reader was not powered, nothing was written by this kernel\n");
		} else if (tk_open(0) && tk_let_run(500) && tk_open(1) && tk_let_run(500)) {
			bool closed_ta = tk_close(1);
			bool closed_driver = tk_close(0);

			say("tkinibi: done: both trustlets opened with no command sent; the application "
			    "closed: %s, the secure driver closed: %s; the reader was not powered, "
			    "nothing was written by this kernel\n", closed_ta ? "yes" : "NO",
			    closed_driver ? "yes" : "NO (a driver may refuse)");
		} else {
			(void)tk_close(1);
			(void)tk_close(0);
			say("tkinibi: stopped at the step above; what was open was asked to close; the "
			    "reader was not powered\n");
		}
	} else {
		say("tkinibi: stopped at the step above; the reader was not powered\n");
	}
	__atomic_store_n(&tk_finished, 1, __ATOMIC_RELEASE);
	(void)thread_bind(NULL);
}

static void
tchub_thread(void *arg, __unused wait_result_t result)
{
	tchub_release((uint32_t)(uintptr_t)arg);
}

void
hakios_troika_sensors_init(void)
{
	uint32_t step = 0, tchub = 0, tkinibi = 0;
	thread_t thread;

	if (PE_parse_boot_argn("tkinibi", &tkinibi, sizeof(tkinibi)) && tkinibi == 2) {
		tkinibi_info();
		return;
	}
	if (tkinibi == 3) {
		uint32_t tkinibi_ta = 0;

		PE_parse_boot_argn("tkinibi_ta", &tkinibi_ta, sizeof(tkinibi_ta));
		if (kernel_thread_start(tk_thread, (void *)(uintptr_t)(tkinibi_ta == 1), &thread) ==
		    KERN_SUCCESS) {
			thread_deallocate(thread);
		} else {
			say("tkinibi: the stage 3 thread could not be started; nothing was done\n");
		}
		return;
	}
	if (tkinibi != 0) {
		say("tkinibi: %u is not a stage this driver knows (2 or 3); nothing done\n", tkinibi);
		return;
	}

	if (PE_parse_boot_argn("tchub", &tchub, sizeof(tchub)) && tchub == 1) {
		tchub_look();
		return;
	}
	if (tchub == 2) {
		tchub_load();
		return;
	}
	if (tchub >= 3 && tchub <= 6) {
		if (PE_parse_boot_argn("tsens", &step, sizeof(step)) && step != 0) {
			say("tchub: %u: tsens=%u also given: the direct path stays stopped, the hub takes its buses\n",
			    tchub, step);
		}
		if (tchub == 6) {
			/* now, so that backboardd finds it when it starts; the hub comes up in its thread */
			int major = cdevsw_add(-1, &tsens_cdevsw);

			if (major < 0 || devfs_make_node(makedev(major, 0), DEVFS_CHAR, UID_ROOT, GID_WHEEL,
			    0666, HAKIOS_SENSORS_NAME) == NULL) {
				say("tchub: 6: /dev/%s could not be made\n", HAKIOS_SENSORS_NAME);
			}
			if (kernel_thread_start(tchub_thread, (void *)(uintptr_t)tchub, &thread) == KERN_SUCCESS) {
				thread_deallocate(thread);
			}
			return;
		}
		tchub_release(tchub);
		return;
	}
	if (tchub != 0) {
		say("tchub: %u is not a stage this driver knows (1 to 6); nothing written\n", tchub);
		return;
	}
	if (!PE_parse_boot_argn("tsens", &step, sizeof(step)) || step == 0) {
		return;
	}
	parse_axes("tsens_accel", axes_accel);
	parse_axes("tsens_mag", axes_mag);
	PE_parse_boot_argn("tsens_near", &near_counts, sizeof(near_counts));
	if (step == 3) {
		/* now, so that backboardd finds it when it starts */
		int major = cdevsw_add(-1, &tsens_cdevsw);

		if (major < 0 || devfs_make_node(makedev(major, 0), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666,
		    HAKIOS_SENSORS_NAME) == NULL) {
			say("tsens: /dev/%s could not be made\n", HAKIOS_SENSORS_NAME);
		}
	}
	if (kernel_thread_start(tsens_thread, (void *)(uintptr_t)step, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}
