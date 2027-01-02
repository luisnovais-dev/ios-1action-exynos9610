/*
 * The troika sensors' arithmetic, plain C so the host test (tools/troika-sensors-test.sh) checks the same code the
 * kernel driver (hakios.troika_sensors.c) runs: the little-endian pairs, turning the chips' axes into the phone's,
 * and each chip's counts turned into the units /dev/hakios-sensors carries (sys/hakios.sensors.h, read by
 * userland/src/inject.c). Facts from the chips' datasheets; docs/troika/SENSORES.md has the state of proof.
 */
#ifndef HAKIOS_TROIKA_SENSORS_H
#define HAKIOS_TROIKA_SENSORS_H

#include <stdbool.h>
#include <stdint.h>

/* a 16-bit little-endian pair, as the LSM6DSM and the TMD3702 lay their readings out */
static inline int16_t
tsens_le16(const uint8_t *p)
{
	return (int16_t)(p[0] | p[1] << 8);
}

/* axes[i] is +-1..3: which chip axis becomes the phone's axis i, and with which sign */
static inline void
tsens_turn(const int axes[3], const int32_t in[3], int32_t out[3])
{
	for (int i = 0; i < 3; i++) {
		out[i] = axes[i] < 0 ? -in[-axes[i] - 1] : in[axes[i] - 1];
	}
}

/*
 * Accelerometer: the LSM6DSM is set to +-8 g (CTRL1_XL 0x4c), where its datasheet sensitivity is 0.244 mg a count,
 * 4098 counts to 1 g. The sample's scale is the range in g, not a multiplier: sys/hakios.sensors.h says 32768 counts
 * are scale g, and inject.c multiplies by scale / 32768, so 1 g of the chip (4098 counts) reads 4098 * 8 / 32768 =
 * 1.0005 g in iOS. The counts go out as they come; nothing to convert here but the range said alongside them.
 */
#define TSENS_ACCEL_RANGE_G     8
#define TSENS_ACCEL_COUNTS_PER_G 4098   /* 1000 / 0.244, the datasheet's 0.244 mg a count at +-8 g */

/*
 * Gyroscope: the LSM6DSM is set to 2000 dps (CTRL2_G 0x4c), 70 mdps a count. iOS's side takes 1/16400 of a degree a
 * second a count (inject.c's GYRO_DPS_PER_COUNT), so a chip count is 70/1000 * 16400 = 1148 of those, exactly. At
 * full scale, 32767 * 1148 = 37616516, well inside int32.
 */
static inline int32_t
tsens_gyro_counts(int32_t chip_counts)
{
	return chip_counts * 1148;
}

/*
 * Magnetometer: the MMC5603NJ's 16-bit reading is offset by 32768 at 1024 counts a gauss. iOS's side takes
 * 0.015 uT a count (inject.c's MAG_UT_PER_COUNT) and 1 gauss is 100 uT, so a chip count is 100 / 1024 / 0.015 =
 * 6.5104 of those; 6510/1000 is that rounded, an error under a tenth of a percent at full scale.
 */
static inline int32_t
tsens_mag_counts(uint32_t raw16)
{
	return ((int32_t)raw16 - 32768) * 6510 / 1000;
}

/*
 * Proximity: the TMD3702's counts above the threshold are "near", and a quarter below it again to leave "near", so
 * a reading sitting on the threshold does not flap. The threshold itself is not calibrated (tsens_near=, default
 * 100): that is measured on the phone, not here.
 */
static inline bool
tsens_near(bool near, uint32_t counts, uint32_t threshold)
{
	return near ? counts > threshold * 3 / 4 : counts > threshold;
}

/*
 * The CHUB host packet (stage 4, docs/troika/SENSORES.md): sync 0x31, sequence and reason as little-endian
 * 32-bit words, a length byte, the payload, and a CRC word. The CRC is the manufacturer's variant, restated
 * as facts: start from all ones, take the packet a little-endian word at a time (the last word zero-padded),
 * xor each word in and run eight nibble steps of the 0x04c11db7 polynomial. It is not the usual reflected
 * CRC-32, so the host test pins vectors for it.
 */
static inline uint32_t
tchub_crc32(const uint8_t *buf, uint32_t len)
{
	static const uint32_t table[16] = {
		0x00000000, 0x04c11db7, 0x09823b6e, 0x0d4326d9, 0x130476dc, 0x17c56b6b, 0x1a864db2, 0x1e475005,
		0x2608edb8, 0x22c9f00f, 0x2f8ad6d6, 0x2b4bcb61, 0x350c9b64, 0x31cd86d3, 0x3c8ea00a, 0x384fbdbd
	};
	uint32_t crc = 0xffffffffu;

	for (uint32_t at = 0; at < len; at += 4) {
		uint32_t word = 0;

		for (uint32_t i = 0; i < 4 && at + i < len; i++) {
			word |= (uint32_t)buf[at + i] << (8 * i);
		}
		crc ^= word;
		for (int i = 0; i < 8; i++) {
			crc = (crc << 4) ^ table[crc >> 28];
		}
	}
	return crc;
}

#define TCHUB_PACKET_SYNC 0x31
#define TCHUB_PACKET_HEADER 10	/* sync, sequence, reason, length */
#define TCHUB_PACKET_MAX (TCHUB_PACKET_HEADER + 255 + 4)

/* build one packet into out (TCHUB_PACKET_MAX bytes); returns its length, or 0 if the payload cannot fit */
static inline uint32_t
tchub_packet_build(uint8_t *out, uint32_t seq, uint32_t reason, const uint8_t *data, uint32_t len)
{
	uint32_t crc;

	if (len > 255) {
		return 0;
	}
	out[0] = TCHUB_PACKET_SYNC;
	for (int i = 0; i < 4; i++) {
		out[1 + i] = (uint8_t)(seq >> (8 * i));
		out[5 + i] = (uint8_t)(reason >> (8 * i));
	}
	out[9] = (uint8_t)len;
	for (uint32_t i = 0; i < len; i++) {
		out[TCHUB_PACKET_HEADER + i] = data[i];
	}
	crc = tchub_crc32(out, TCHUB_PACKET_HEADER + len);
	for (int i = 0; i < 4; i++) {
		out[TCHUB_PACKET_HEADER + len + i] = (uint8_t)(crc >> (8 * i));
	}
	return TCHUB_PACKET_HEADER + len + 4;
}

/* check one received packet whole: sync, exact length for its length byte, and CRC */
static inline bool
tchub_packet_ok(const uint8_t *buf, uint32_t len, uint32_t *seq, uint32_t *reason, uint32_t *payload_len)
{
	uint32_t crc = 0;

	if (len < TCHUB_PACKET_HEADER + 4 || buf[0] != TCHUB_PACKET_SYNC ||
	    len != TCHUB_PACKET_HEADER + (uint32_t)buf[9] + 4) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		crc |= (uint32_t)buf[TCHUB_PACKET_HEADER + buf[9] + i] << (8 * i);
	}
	if (crc != tchub_crc32(buf, TCHUB_PACKET_HEADER + buf[9])) {
		return false;
	}
	*seq = *reason = 0;
	for (int i = 0; i < 4; i++) {
		*seq |= (uint32_t)buf[1 + i] << (8 * i);
		*reason |= (uint32_t)buf[5 + i] << (8 * i);
	}
	*payload_len = buf[9];
	return true;
}

/*
 * The hub bus rate the firmware is told (the bootargs chubclk field), from the registers as found after the
 * APM DLL is enabled: the user mux in the SHUB CMU selects either the 26 MHz RCO or the divided DLL branch,
 * and the DLL rate is (n_dco + 1) * 65536 Hz, divided by divratio + 1. With the manufacturer's n_dco of
 * 0x1574 the DLL is 359989248 Hz, so divratio 0 tells the firmware that, not a rounded 360 MHz.
 */
static inline uint32_t
tchub_clock_hz(bool user_mux_takes_divided, uint32_t divratio, uint32_t n_dco)
{
	if (!user_mux_takes_divided) {
		return 26000000u;
	}
	return ((n_dco & 0x3fffu) + 1) * 65536u / ((divratio & 7u) + 1);
}

/*
 * The multi-OS variants this image embeds (stages 3 and 4): the first OS asks for the variant it wants, and
 * only os.checked_0 and os.checked_1 are carried, so a request for any other number is named and the stage
 * stops without a second release. Whichever variant is downloaded goes over the bootargs code region,
 * SRAM+0x800..0x2a800, so its length must fit those 172032 bytes; os.checked_1 is 144476 bytes and fits.
 */
static inline bool
tchub_variant_embedded(uint32_t variant)
{
	return variant <= 8;
}

static inline bool
tchub_variant_fits(uint32_t length)
{
	return length <= 0x2a800u - 0x800u;
}

/*
 * Stage 5: turning a sensor on through the hub. The payload the vendor HAL sends is the contexthub
 * ConfigCmd (AOSP device/google/contexthub, Apache-2.0, sensorhal/hubconnection.h and firmware
 * eventnums.h; facts restated, no code copied): a packed 20-byte command whose first word is the
 * sensor-config event 0x300, then the report latency in ns (u64), the rate in Hz in q10 (u32, ten
 * fraction bits), the Android sensor type (u8: 1 accelerometer, 2 magnetometer, 4 gyroscope, 5 light,
 * 8 proximity, as the SensorMap read in stage 4 lists them), the command (u8: 0 disable, 1 enable,
 * 2 flush) and flags (u16, left zero as the AOSP HAL leaves them). It travels as the payload of a
 * host packet with reason WRITE (0x1091); sensor batches come back with reason READ (0x1090).
 */
#define TCHUB_REASON_READ       0x1090u
#define TCHUB_REASON_WRITE      0x1091u
#define TCHUB_EVT_SENSOR_CONFIG 0x300u
#define TCHUB_CONFIG_CMD_LEN    20u

static inline void
tchub_config_cmd(uint8_t out[TCHUB_CONFIG_CMD_LEN], uint8_t sensor_type, uint8_t cmd, uint32_t rate_hz,
    uint64_t latency_ns)
{
	uint32_t rate_q10 = rate_hz * 1024u;

	for (int i = 0; i < 4; i++) {
		out[i] = (uint8_t)(TCHUB_EVT_SENSOR_CONFIG >> (8 * i));
		out[12 + i] = (uint8_t)(rate_q10 >> (8 * i));
	}
	for (int i = 0; i < 8; i++) {
		out[4 + i] = (uint8_t)(latency_ns >> (8 * i));
	}
	out[16] = sensor_type;
	out[17] = cmd;
	out[18] = 0;
	out[19] = 0;
}

/*
 * A sensor batch in a READ payload (the AOSP nAxisEvent): the event word 0x200 + sensor type, the
 * reference time in ns (u64), then numSamples samples. A three-axis sample is 16 bytes (delta time
 * u32, then x, y, z as float32 in SI units: m/s2, rad/s, uT); a one-axis sample is 8 bytes (delta,
 * then a float32: lux, or proximity distance). The first sample's delta slot carries the batch
 * header instead (numSamples, numFlushes, accuracy and bias bits), so sample i's values start at
 * 12 + i * sample_len + 4. Later deltas are encoded: an even delta is ns >> 9, an odd one raw ns.
 * The kernel does no floating point here, so floats are read by their bits into milli-units.
 */
static inline int32_t
tchub_f32_milli(uint32_t bits)
{
	uint32_t sign = bits >> 31, exp = (bits >> 23) & 0xff, frac = bits & 0x7fffffu;
	int64_t mant;
	int shift;

	if (exp == 0xff) {
		return 0;	/* inf/nan: not a sample */
	}
	if (exp == 0) {
		return 0;	/* zero or denormal: under a milli-unit either way at these scales */
	}
	mant = (int64_t)(frac | 0x800000u) * 1000;
	shift = (int)exp - 127 - 23;
	if (shift >= 0) {
		mant <<= shift;
	} else {
		mant = (mant + ((int64_t)1 << (-shift - 1))) >> -shift;
	}
	if (mant > 0x7fffffffLL) {
		mant = 0x7fffffffLL;
	}
	return sign ? -(int32_t)mant : (int32_t)mant;
}

/* hub accelerometer milli-m/s2 to /dev/hakios-sensors counts at scale 8 (4096 counts a g, g = 9.807) */
static inline int32_t
tchub_accel_counts(int32_t milli_ms2)
{
	return (int32_t)((int64_t)milli_ms2 * 4096 / 9807);
}

/* hub gyroscope milli-rad/s to iOS's 1/16400 degree-a-second counts (rad/s * 180/pi * 16400) */
static inline int32_t
tchub_gyro_counts(int32_t milli_rad_s)
{
	return (int32_t)((int64_t)milli_rad_s * 16400 * 57296 / 1000000LL);
}

/* hub magnetometer milli-uT to iOS's 0.015 uT counts */
static inline int32_t
tchub_mag_counts(int32_t milli_ut)
{
	return milli_ut / 15;
}

#endif /* HAKIOS_TROIKA_SENSORS_H */
