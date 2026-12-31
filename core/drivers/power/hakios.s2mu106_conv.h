/*
 * The values of the S2MU106's fuel gauge and of the battery's thermistor: raw numbers to struct hakios_battery_state
 * (sys/hakios.input.h, included by whoever includes this). Arithmetic only, so that the computer can test it
 * (tools/s2mu106-conv-test.sh).
 *
 * Facts of the chip, each register 16 bits, low byte at the address, high byte at the next one:
 *   0x04 RVBAT   unsigned, mV = r * 1000 / 8192
 *   0x06 RCUR    two's complement, mA = r * 1000 / 4096; negative while the battery takes charge
 *   0x08 RSOC    two's complement, percent = r * 100 / 16384
 *   0x0A MONOUT  what 0x0C selects; with 0x18 there, the chip's own temperature, two's complement, degrees = r / 256
 *   0x3E CAPCC   two's complement; Motorola's driver divides it by two and compares it with the learned full
 *                capacity in mAh, so one count is 0.5 mAh. Whether it accumulates charge or estimates the full
 *                capacity is not documented: read only, and only logged (s2mu106_capcc=1)
 *
 * The pack's thermistor (Murata NCP15XH103, 10 kOhm at 25 C) is on the SoC's ADC, channel 1: a 100 kOhm pull-up to
 * 1.8 V and the thermistor to ground. Its 12-bit code becomes microvolts, the thermistor's resistance, and then
 * degrees Celsius between the points of the part's resistance table, as Android's ntc_thermistor.c does
 * (docs/troika/BATERIA.md). The chip's own temperature is not the pack's: it is kept for the log only.
 */
#ifndef HAKIOS_S2MU106_CONV_H
#define HAKIOS_S2MU106_CONV_H

/* "not known": rounds to the -273 that hakios_battery_temperature() gives before any reading */
#define S2MU106_TEMP_UNKNOWN    (-27350)
/* below this either way the current says nothing about a cable */
#define S2MU106_CHARGING_UA     10000

/*
 * NCP15XH103 resistance at each temperature (Murata datasheet; the same points as Linux's ntc_thermistor.c).
 * Between two points the resistance is linearly interpolated, which is what Android does with this part.
 */
static const struct s2mu106_ntc_point {
	int16_t  temp_c;
	uint32_t ohm;
} s2mu106_ntc[] = {
	{ -40, 195652 }, { -35, 148171 }, { -30, 113347 }, { -25, 87559 }, { -20, 68237 },
	{ -15, 53650 },  { -10, 42506 },  { -5, 33892 },   { 0, 27219 },   { 5, 22021 },
	{ 10, 17926 },   { 15, 14674 },   { 20, 12081 },   { 25, 10000 },  { 30, 8315 },
	{ 35, 6948 },    { 40, 5834 },    { 45, 4917 },    { 50, 4161 },   { 55, 3535 },
	{ 60, 3014 },    { 65, 2586 },    { 70, 2228 },    { 75, 1925 },   { 80, 1669 },
	{ 85, 1452 },    { 90, 1268 },    { 95, 1110 },    { 100, 974 },   { 105, 858 },
	{ 110, 758 },    { 115, 672 },    { 120, 596 },    { 125, 531 },
};
#define S2MU106_NTC_POINTS      (sizeof(s2mu106_ntc) / sizeof(s2mu106_ntc[0]))

/*
 * The pack's temperature, in hundredths of a degree, from the ADC's 12-bit code on channel 1:
 *   uv = 1800000 * code >> 12;  ohm = 100000 * uv / (1800000 - uv)
 * and the table interpolated. A code on either rail is not a temperature: at the low rail (code 21 or below,
 * 125 C and beyond) a short, a dead pull-up or a grounded channel look exactly like a hot pack, and at the high
 * rail (code 2710 or above, -40 C and beyond) an open thermistor looks exactly like a frozen one. Both give
 * S2MU106_TEMP_UNKNOWN, so that a validation run can tell a hot pack from a broken sensor. (Android replaces a
 * 125.0 C reading with 25.0 C as "sensor missing"; that hides the fault, so it is not done either.)
 */
static inline int32_t
s2mu106_thermistor_hundredths(uint16_t code)
{
	int64_t uv = (1800000LL * (code & 0x0fffu)) >> 12;
	uint64_t ohm;
	unsigned i;

	if ((code & 0x0fffu) <= 21 || (code & 0x0fffu) >= 2710) {
		return S2MU106_TEMP_UNKNOWN;
	}
	ohm = (uint64_t)100000 * (uint64_t)uv / (uint64_t)(1800000 - uv);
	if (ohm >= s2mu106_ntc[0].ohm) {
		return s2mu106_ntc[0].temp_c * 100;
	}
	for (i = 1; i < S2MU106_NTC_POINTS; i++) {
		if (ohm >= s2mu106_ntc[i].ohm) {
			int64_t t0 = s2mu106_ntc[i - 1].temp_c, t1 = s2mu106_ntc[i].temp_c;
			uint64_t r0 = s2mu106_ntc[i - 1].ohm, r1 = s2mu106_ntc[i].ohm;

			return (int32_t)(t0 * 100 + (t1 - t0) * 100 * (int64_t)(r0 - ohm) / (int64_t)(r0 - r1));
		}
	}
	return s2mu106_ntc[S2MU106_NTC_POINTS - 1].temp_c * 100;
}

/*
 * The cable, from two other parts of the same chip (read only):
 *   charger, 0x3D  0x0E bits 2:0  the USB input: 3 or 5 is a good supply; bits 7:5 = 0xA0 or 0x60 while it charges
 *                  0x0F           bit 7 not charging; bit 1 top-off, bit 0 done
 *   MUIC,    0x3E  0x4E bit 1     there is voltage on VBUS
 */
struct s2mu106_cable_raw {
	uint8_t status0, status1, apple;
};

/* over what s2mu106_convert() made: the cable as the chip sees it, not as the current suggests */
static inline void
s2mu106_cable(const struct s2mu106_cable_raw *c, struct hakios_battery_state *b)
{
	unsigned input = c->status0 & 0x07, charge = c->status0 & 0xE0;

	b->external = (c->apple & 0x02) != 0 || input == 3 || input == 5;
	if (!b->external) {
		b->status = 2;          /* POWER_SUPPLY_STATUS_DISCHARGING */
	} else if (b->current_ua > S2MU106_CHARGING_UA) {
		b->status = 1;          /* CHARGING: the gauge sees it going in */
	} else if ((c->status1 & 0x80) == 0 && (c->status1 & 0x03) != 0) {
		b->status = 4;          /* FULL */
	} else if ((c->status1 & 0x80) == 0 && (charge == 0xA0 || charge == 0x60)) {
		b->status = 1;
	} else {
		b->status = 3;          /* NOT_CHARGING: on the cable, the battery not taking charge */
	}
}

/* CAPCC in microamp-hours: the raw count at 0.5 mAh each, as Motorola's driver uses it (docs/troika/BATERIA.md) */
static inline int32_t
s2mu106_capcc_uah(uint16_t raw)
{
	return (int32_t)(int16_t)raw * 500;
}

struct s2mu106_raw {
	uint16_t vbat, current, soc;
	uint16_t temperature;           /* the gauge's own temperature (0x0A), for the log only */
	int has_temperature;            /* ... was read with MONOUT on the sensor */
	uint16_t thermistor_raw;        /* the pack thermistor's median ADC code, channel 1 */
	int32_t cell_temperature_hundredths;   /* the pack's temperature from the thermistor */
	int has_cell_temperature;       /* cell_temperature_hundredths is valid; otherwise the pack's is unknown */
	int cell_asked;                 /* the thermistor was asked for (s2mu106_adc=1): no falling back to the chip */
	uint16_t capcc;                 /* CAPCC (0x3E), logged only, never published */
	int has_capcc;                  /* capcc was read (s2mu106_capcc=1) */
	int capcc_asked;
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
	/*
	 * The chip's own temperature is not the pack's. When the thermistor was asked for, only its reading is
	 * published, and a failed or railed reading stays unknown; without it, the behaviour is the one the
	 * gauge alone always had, so that a normal image changes in nothing.
	 */
	b->temperature_hundredths = r->has_cell_temperature ? r->cell_temperature_hundredths :
	    r->cell_asked ? S2MU106_TEMP_UNKNOWN :
	    r->has_temperature ? (int32_t)((int64_t)(int16_t)r->temperature * 100 / 256) : S2MU106_TEMP_UNKNOWN;
	b->present = 1;
	/* the cable detector is another part of the chip, not read: only a charging current shows a cable */
	b->external = b->current_ua > S2MU106_CHARGING_UA;
	b->status = b->external ? 1 : 2;        /* POWER_SUPPLY_STATUS_CHARGING, _DISCHARGING */
	return 0;
}

#endif
