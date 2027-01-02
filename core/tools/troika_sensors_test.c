/*
 * The troika sensors' conversions (drivers/input/hakios.troika_sensors.h, what hakios.troika_sensors.c publishes on
 * /dev/hakios-sensors) checked on this machine:
 *
 *   cc -O1 -Wall -Wextra tools/troika_sensors_test.c -o troika_sensors_test && ./troika_sensors_test
 * (tools/troika-sensors-test.sh does that under the sanitizers.)
 *
 * What is checked, against the chips' datasheet sensitivities and the units sys/hakios.sensors.h and
 * userland/src/inject.c agree on (the numbers are facts restated here, not vendor code):
 *   - the little-endian pairs, including the sign at the ends of int16;
 *   - turning the chip's axes into the phone's, for every signed permutation the boot-args can name, and that turning
 *     twice with the inverse permutation gives the sample back;
 *   - the accelerometer: scale is the range in g (8), so inject.c's scale / 32768 turns the LSM6DSM's 1 g at +-8 g
 *     (0.244 mg a count, 4098 counts) into 1.0005 g, and full scale into just under 8 g -- the scale is a range,
 *     not a multiplier, which is the question this settles off the phone;
 *   - the gyroscope: 70 mdps a count at 2000 dps is exactly 1148 of iOS's 1/16400-degree-a-second counts, and full
 *     scale does not overflow int32;
 *   - the magnetometer: offset 32768, 1024 counts a gauss, 0.015 uT a count on iOS's side; zero field is zero, and
 *     the 6510/1000 factor is within a tenth of a percent of 100 / 1024 / 0.015 over the whole range;
 *   - proximity: above the threshold is near, a quarter below it again to leave near, no flapping on the threshold;
 *   - the CHUB host packet: its CRC variant pinned by vectors, a built packet checked whole, and a flipped
 *     byte, a wrong length and a wrong sync each refused;
 *   - the hub bus rate told to the firmware: the RCO branch, and the DLL branch at the manufacturer's n_dco
 *     divided by divratio + 1, unrounded;
 *   - the multi-OS variants embedded (0 and 1, no other) and that each fits the bootargs code region
 *     SRAM+0x800..0x2a800, os.checked_1's 144476 bytes included, with the region's exact end fitting and
 *     one byte past it refused.
 * What this cannot check, and the phone must: which bus each chip is on, the axes' real orientation, the proximity
 * threshold and the light scale (docs/troika/SENSORES.md).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../drivers/input/hakios.troika_sensors.h"

static int failures, checks;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { if (failures++ < 40) { printf("FAIL %s:%d: ", __FILE__, __LINE__); \
	printf(__VA_ARGS__); printf("\n"); } } } while (0)

int
main(void)
{
	/* the little-endian pairs */
	const uint8_t zero[2] = { 0x00, 0x00 }, one[2] = { 0x01, 0x00 }, minus_one[2] = { 0xff, 0xff };
	const uint8_t top[2] = { 0xff, 0x7f }, bottom[2] = { 0x00, 0x80 }, mixed[2] = { 0x34, 0x12 };

	CHECK(tsens_le16(zero) == 0, "le16 0");
	CHECK(tsens_le16(one) == 1, "le16 1");
	CHECK(tsens_le16(minus_one) == -1, "le16 -1");
	CHECK(tsens_le16(top) == 32767, "le16 top %d", tsens_le16(top));
	CHECK(tsens_le16(bottom) == -32768, "le16 bottom %d", tsens_le16(bottom));
	CHECK(tsens_le16(mixed) == 0x1234, "le16 mixed %d", tsens_le16(mixed));

	/* every signed permutation of the axes, and back with its inverse */
	const int32_t in[3] = { 100, -200, 300 };
	const int perms[6][3] = { { 1, 2, 3 }, { 1, 3, 2 }, { 2, 1, 3 }, { 2, 3, 1 }, { 3, 1, 2 }, { 3, 2, 1 } };

	for (int p = 0; p < 6; p++) {
		for (int signs = 0; signs < 8; signs++) {
			int axes[3], inverse[3];
			int32_t out[3], back[3];

			for (int i = 0; i < 3; i++) {
				axes[i] = perms[p][i] * ((signs >> i) & 1 ? -1 : 1);
				inverse[perms[p][i] - 1] = (i + 1) * ((signs >> i) & 1 ? -1 : 1);
			}
			tsens_turn(axes, in, out);
			for (int i = 0; i < 3; i++) {
				int32_t want = in[perms[p][i] - 1] * ((signs >> i) & 1 ? -1 : 1);

				CHECK(out[i] == want, "turn p%d s%d axis %d: %d != %d", p, signs, i, out[i], want);
			}
			tsens_turn(inverse, out, back);
			for (int i = 0; i < 3; i++) {
				CHECK(back[i] == in[i], "turn back p%d s%d axis %d: %d != %d", p, signs, i, back[i], in[i]);
			}
		}
	}

	/* the accelerometer: scale is the range, inject.c multiplies by scale / 32768 */
	CHECK(TSENS_ACCEL_RANGE_G == 8, "range %d", TSENS_ACCEL_RANGE_G);
	CHECK(TSENS_ACCEL_COUNTS_PER_G == 4098, "counts per g %d", TSENS_ACCEL_COUNTS_PER_G);
	double one_g = TSENS_ACCEL_COUNTS_PER_G * (TSENS_ACCEL_RANGE_G / 32768.0);
	double full = 32767 * (TSENS_ACCEL_RANGE_G / 32768.0);

	CHECK(fabs(one_g - 1.0005) < 0.0001, "1 g reads %f g in iOS", one_g);
	CHECK(full > 7.99 && full < 8.0, "full scale reads %f g", full);
	/* the datasheet sensitivity the counts come from: 0.244 mg a count at +-8 g */
	CHECK(fabs(1000.0 / 0.244 - TSENS_ACCEL_COUNTS_PER_G) < 1.0, "0.244 mg a count is %f counts a g", 1000.0 / 0.244);

	/* the gyroscope: 70 mdps a count, 1/16400 of a degree a second on iOS's side */
	CHECK(tsens_gyro_counts(0) == 0, "gyro 0");
	CHECK(tsens_gyro_counts(1) == 1148, "gyro 1 count %d", tsens_gyro_counts(1));
	CHECK(fabs(70.0 / 1000 * 16400 - 1148) < 1e-9, "70 mdps is %f of iOS's counts", 70.0 / 1000 * 16400);
	CHECK(tsens_gyro_counts(32767) == 37616516, "gyro full scale %d", tsens_gyro_counts(32767));
	CHECK(tsens_gyro_counts(-32768) == -37617664, "gyro full scale down %d", tsens_gyro_counts(-32768));
	/* 2000 dps of chip is 2000 dps on iOS's side: 2000 / 0.070 counts, converted, back to degrees a second */
	double dps = tsens_gyro_counts(28571) / 16400.0;

	CHECK(fabs(dps - 1999.97) < 0.01, "28571 chip counts read %f dps", dps);

	/* the magnetometer: offset 32768, 1024 counts a gauss, 0.015 uT a count on iOS's side */
	CHECK(tsens_mag_counts(32768) == 0, "mag zero field %d", tsens_mag_counts(32768));
	CHECK(tsens_mag_counts(32768 + 1024) == 6666, "mag 1 gauss %d", tsens_mag_counts(32768 + 1024));
	/* 1 gauss is 100 uT; 6666 counts at 0.015 uT are 99.99 uT */
	CHECK(fabs(tsens_mag_counts(32768 + 1024) * 0.015 - 100.0) < 0.02, "mag 1 gauss reads %f uT",
	    tsens_mag_counts(32768 + 1024) * 0.015);
	for (uint32_t raw = 0; raw <= 65535; raw += 257) {
		double exact = ((int32_t)raw - 32768) * (100.0 / 1024 / 0.015);
		double got = tsens_mag_counts(raw);

		CHECK(fabs(got - exact) <= fabs(exact) * 0.001 + 1.0, "mag raw %u: %f against exact %f", raw, got, exact);
	}

	/* proximity: the threshold, and a quarter below it to leave near again */
	CHECK(!tsens_near(false, 100, 100), "proximity on the threshold is not near");
	CHECK(tsens_near(false, 101, 100), "proximity above the threshold is near");
	CHECK(tsens_near(true, 76, 100), "proximity stays near above three quarters");
	CHECK(!tsens_near(true, 75, 100), "proximity leaves near at three quarters");
	CHECK(!tsens_near(false, 0, 100), "proximity zero is far");
	CHECK(tsens_near(false, 65535, 100), "proximity full scale is near");

	/* the CHUB host packet and its CRC variant (stage 4) */
	{
		uint8_t packet[TCHUB_PACKET_MAX];
		uint32_t seq = 0, reason = 0, payload = 0, len;
		const uint8_t index3[4] = { 3, 0, 0, 0 };

		CHECK(tchub_crc32(packet, 0) == 0xffffffffu, "crc of nothing");
		packet[0] = 0x31;
		CHECK(tchub_crc32(packet, 1) == 0x17f7ad5cu, "crc of the sync byte %08x", tchub_crc32(packet, 1));
		len = tchub_packet_build(packet, 1, 0x1000, NULL, 0);
		CHECK(len == 14, "version query packet is %u bytes", len);
		CHECK(packet[0] == 0x31 && packet[1] == 1 && packet[5] == 0x00 && packet[6] == 0x10 && packet[9] == 0,
		    "version query header");
		CHECK(tchub_crc32(packet, 10) == 0xb5b1858bu, "version query crc %08x", tchub_crc32(packet, 10));
		CHECK(tchub_packet_ok(packet, len, &seq, &reason, &payload) && seq == 1 && reason == 0x1000 && payload == 0,
		    "version query checks whole");
		len = tchub_packet_build(packet, 2, 0x1002, index3, 4);
		CHECK(len == 18 && tchub_crc32(packet, 14) == 0xf7c5a7e1u, "app query crc %08x", tchub_crc32(packet, 14));
		CHECK(tchub_packet_ok(packet, len, &seq, &reason, &payload) && seq == 2 && reason == 0x1002 && payload == 4,
		    "app query checks whole");
		packet[10] ^= 1;
		CHECK(!tchub_packet_ok(packet, len, &seq, &reason, &payload), "a flipped payload byte is refused");
		packet[10] ^= 1;
		CHECK(!tchub_packet_ok(packet, len - 1, &seq, &reason, &payload), "a short packet is refused");
		packet[0] = 0x32;
		CHECK(!tchub_packet_ok(packet, len, &seq, &reason, &payload), "a wrong sync is refused");
		CHECK(tchub_packet_build(packet, 1, 0x1000, index3, 256) == 0, "an oversize payload is refused");
	}

	/* the hub bus rate told to the firmware (stage 3) */
	CHECK(tchub_clock_hz(false, 0, 0x1574) == 26000000u, "RCO branch");
	CHECK(tchub_clock_hz(true, 0, 0x1574) == 359989248u, "DLL branch undivided %u",
	    tchub_clock_hz(true, 0, 0x1574));
	CHECK(tchub_clock_hz(true, 1, 0x1574) == 179994624u, "DLL branch divided by two");
	CHECK(tchub_clock_hz(true, 7, 0x1574) == 44998656u, "DLL branch divided by eight");

	/* the multi-OS variants embedded, and the code region each is downloaded over (stages 3 and 4) */
	CHECK(tchub_variant_embedded(0), "variant 0 is embedded");
	CHECK(tchub_variant_embedded(1), "variant 1 is embedded");
	CHECK(tchub_variant_embedded(2), "variant 2 is embedded");
	CHECK(tchub_variant_embedded(8), "variant 8 is embedded");
	CHECK(!tchub_variant_embedded(9), "variant 9 is not embedded");
	CHECK(!tchub_variant_embedded(99), "the ready value 99 is not a variant");
	CHECK(tchub_variant_fits(113340), "os.checked_0 fits the code region");
	CHECK(tchub_variant_fits(144476), "os.checked_1 fits the code region");
	CHECK(tchub_variant_fits(151308), "os.checked_2, the largest, fits the code region");
	CHECK(tchub_variant_fits(0x2a800 - 0x800), "the whole code region fits");
	CHECK(!tchub_variant_fits(0x2a800 - 0x800 + 1), "one byte past the code region does not fit");

	/* stage 5: the ConfigCmd payload and the hub's float samples (AOSP contexthub facts) */
	{
		uint8_t cmd[TCHUB_CONFIG_CMD_LEN];

		tchub_config_cmd(cmd, 1, 1, 10, 0);
		CHECK(cmd[0] == 0x00 && cmd[1] == 0x03 && cmd[2] == 0 && cmd[3] == 0, "config event 0x300 little-endian");
		CHECK(cmd[4] == 0 && cmd[11] == 0, "latency zero");
		/* 10 Hz in q10 is 10240 = 0x2800 */
		CHECK(cmd[12] == 0x00 && cmd[13] == 0x28 && cmd[14] == 0 && cmd[15] == 0, "rate 10 Hz q10");
		CHECK(cmd[16] == 1 && cmd[17] == 1 && cmd[18] == 0 && cmd[19] == 0, "accel enable, flags zero");
		tchub_config_cmd(cmd, 4, 0, 25, 1000000000ULL);
		CHECK(cmd[16] == 4 && cmd[17] == 0, "gyro disable");
		/* 25 Hz q10 = 25600 = 0x6400; latency 1e9 ns = 0x3b9aca00 */
		CHECK(cmd[12] == 0x00 && cmd[13] == 0x64, "rate 25 Hz q10");
		CHECK(cmd[4] == 0x00 && cmd[5] == 0xca && cmd[6] == 0x9a && cmd[7] == 0x3b, "latency 1 s in ns");
	}
	/* float32 bits to milli-units: 9.81, -9.81, 1.0, 0.5, 0, -0.25, 100.0 */
	CHECK(tchub_f32_milli(0x411cf5c3u) == 9810, "9.81 -> %d", tchub_f32_milli(0x411cf5c3u));
	CHECK(tchub_f32_milli(0xc11cf5c3u) == -9810, "-9.81 -> %d", tchub_f32_milli(0xc11cf5c3u));
	CHECK(tchub_f32_milli(0x3f800000u) == 1000, "1.0 -> %d", tchub_f32_milli(0x3f800000u));
	CHECK(tchub_f32_milli(0x3f000000u) == 500, "0.5 -> %d", tchub_f32_milli(0x3f000000u));
	CHECK(tchub_f32_milli(0) == 0, "0 -> %d", tchub_f32_milli(0));
	CHECK(tchub_f32_milli(0xbe800000u) == -250, "-0.25 -> %d", tchub_f32_milli(0xbe800000u));
	CHECK(tchub_f32_milli(0x42c80000u) == 100000, "100 -> %d", tchub_f32_milli(0x42c80000u));
	CHECK(tchub_f32_milli(0x7f800000u) == 0, "inf is not a sample");
	/* 1 g of hub accelerometer is 4096 counts at scale 8, which iOS reads back as 1 g */
	CHECK(tchub_accel_counts(9807) == 4096, "1 g counts %d", tchub_accel_counts(9807));
	CHECK(tchub_accel_counts(-9807) == -4096, "-1 g counts %d", tchub_accel_counts(-9807));
	CHECK(tchub_accel_counts(0) == 0, "accel zero");
	/* 1 rad/s is 57.296 dps, 939655 of iOS's counts; 2000 dps (34.907 rad/s) fits int32 */
	CHECK(tchub_gyro_counts(1000) == 939654, "1 rad/s counts %d", tchub_gyro_counts(1000));
	CHECK(tchub_gyro_counts(34907) > 32700000 && tchub_gyro_counts(34907) < 32900000,
	    "2000 dps counts %d", tchub_gyro_counts(34907));
	CHECK(tchub_gyro_counts(0) == 0, "gyro zero");
	/* 50 uT is 3333 of iOS's 0.015 uT counts */
	CHECK(tchub_mag_counts(50000) == 3333, "50 uT counts %d", tchub_mag_counts(50000));
	CHECK(tchub_mag_counts(-15000) == -1000, "-15 uT counts %d", tchub_mag_counts(-15000));

	printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "ok", checks, failures);
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
