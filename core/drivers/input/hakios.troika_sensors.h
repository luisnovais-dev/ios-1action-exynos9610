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

#endif /* HAKIOS_TROIKA_SENSORS_H */
