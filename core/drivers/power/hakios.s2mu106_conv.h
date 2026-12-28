/*
 * The values of the S2MU106's fuel gauge: raw registers to struct hakios_battery_state (sys/hakios.input.h, included
 * by whoever includes this). Arithmetic only, so that the computer can test it (tools/s2mu106-conv-test.sh).
 *
 * Facts of the chip, each register 16 bits, low byte at the address, high byte at the next one:
 *   0x04 RVBAT   unsigned, mV = r * 1000 / 8192
 *   0x06 RCUR    two's complement, mA = r * 1000 / 4096; negative while the battery takes charge
 *   0x08 RSOC    two's complement, percent = r * 100 / 16384
 *   0x0A MONOUT  what 0x0C selects; with 0x18 there, the chip's own temperature, two's complement, degrees = r / 256
 */
#ifndef HAKIOS_S2MU106_CONV_H
#define HAKIOS_S2MU106_CONV_H

/* "not known": rounds to the -273 that hakios_battery_temperature() gives before any reading */
#define S2MU106_TEMP_UNKNOWN    (-27350)
/* below this either way the current says nothing about a cable */
#define S2MU106_CHARGING_UA     10000

struct s2mu106_raw {
	uint16_t vbat, current, soc, temperature;
	int has_temperature;            /* temperature was read with MONOUT on the sensor */
};

/* 0, or -1 when the numbers cannot be a phone's battery (a bus that reads all ones or all zeros) */
static inline int
s2mu106_convert(const struct s2mu106_raw *r, struct hakios_battery_state *b)
{
	int64_t mv = (int64_t)r->vbat * 1000 / 8192;
	int64_t soc = (int64_t)(int16_t)r->soc * 10000 / 16384;

	__builtin_memset(b, 0, sizeof(*b));
	b->size = sizeof(*b);
	if (mv < 2000 || mv > 5000 || soc > 11000 || soc < -1000) {
		return -1;
	}
	b->percent_hundredths = (int32_t)(soc < 0 ? 0 : soc > 10000 ? 10000 : soc);
	b->voltage_uv = (int32_t)((int64_t)r->vbat * 1000000 / 8192);
	/* (the sign turned round: here more than 0 is charge going in) */
	b->current_ua = (int32_t)(-(int64_t)(int16_t)r->current * 1000000 / 4096);
	b->temperature_hundredths = r->has_temperature ?
	    (int32_t)((int64_t)(int16_t)r->temperature * 100 / 256) : S2MU106_TEMP_UNKNOWN;
	b->present = 1;
	/* the cable detector is another part of the chip, not read: only a charging current shows a cable */
	b->external = b->current_ua > S2MU106_CHARGING_UA;
	b->status = b->external ? 1 : 2;        /* POWER_SUPPLY_STATUS_CHARGING, _DISCHARGING */
	return 0;
}

#endif
