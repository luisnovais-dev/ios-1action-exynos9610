/* The S2MU106 gauge's conversions (drivers/power/hakios.s2mu106_conv.h), on the computer: tools/s2mu106-conv-test.sh */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/hakios.input.h>
#include "../drivers/power/hakios.s2mu106_conv.h"
#include "../drivers/power/hakios.thermal_provider.h"

int
main(void)
{
	struct hakios_battery_state b;
	/* 4.000 V, 500 mA leaving the battery, 50 %, the pack at 25 C; the chip's 25 C is only a diagnostic */
	struct s2mu106_raw r = { .vbat = 32768, .current = 2048, .soc = 8192, .temperature = 25 * 256, .has_temperature = 1 };

	assert(s2mu106_convert(&r, &b) == 0);
	assert(b.size == sizeof(b) && b.present == 1);
	assert(b.voltage_uv == 4000000 && b.current_ua == -500000);
	/* the gauge's own temperature must not be published as the pack's */
	assert(b.percent_hundredths == 5000 && b.temperature_hundredths == -27350);
	assert(b.external == 0 && b.status == 2);
	assert(b.design_uah == 0 && b.full_uah == 0 && b.cycles == 0);
	r.has_cell_temperature = 1, r.cell_temperature_hundredths = 2500;
	assert(s2mu106_convert(&r, &b) == 0 && b.temperature_hundredths == 2500);

	r.current = (uint16_t)-4096;            /* 1 A going in */
	assert(s2mu106_convert(&r, &b) == 0);
	assert(b.current_ua == 1000000 && b.external == 1 && b.status == 1);
	r.current = 0x8000;                     /* the most negative: no overflow */
	assert(s2mu106_convert(&r, &b) == 0 && b.current_ua == 8000000);
	r.current = (uint16_t)-20;              /* 4.9 mA: too little to say there is a cable */
	assert(s2mu106_convert(&r, &b) == 0 && b.external == 0);

	r.soc = 16384 + 100;                    /* a little above full is full */
	assert(s2mu106_convert(&r, &b) == 0 && b.percent_hundredths == 10000);
	r.soc = 0xFFFF;                         /* a little below empty is empty */
	assert(s2mu106_convert(&r, &b) == 0 && b.percent_hundredths == 0);

	r.temperature = (uint16_t)(-5 * 256 - 128);
	r.has_temperature = 0;                  /* the chip unread does not matter: the cell's follows has_cell_temperature */
	assert(s2mu106_convert(&r, &b) == 0 && b.temperature_hundredths == 2500);
	r.has_cell_temperature = 0;             /* -273, as hakios.battery.c rounds it */
	assert(s2mu106_convert(&r, &b) == 0);
	assert((int)(((int64_t)b.temperature_hundredths + 50) / 100) == -273);

	r.vbat = 0;
	assert(s2mu106_convert(&r, &b) == -1);
	r.vbat = 0xFFFF;                        /* 7999 mV */
	assert(s2mu106_convert(&r, &b) == -1);
	r.vbat = 32768, r.soc = 0x7FFF;
	assert(s2mu106_convert(&r, &b) == -1);

	/* the cable */
	{
		struct s2mu106_cable_raw c = { 0, 0x80, 0 };

		b.current_ua = -169000;
		s2mu106_cable(&c, &b);
		assert(!b.external && b.status == 2);
		c.apple = 0x02;                 /* VBUS, and the system drawing more than comes in */
		s2mu106_cable(&c, &b);
		assert(b.external && b.status == 3);
		c.apple = 0, c.status0 = 0x03, c.status1 = 0x01;
		s2mu106_cable(&c, &b);
		assert(b.external && b.status == 4);
		c.status0 = 0xA5, c.status1 = 0;
		s2mu106_cable(&c, &b);
		assert(b.external && b.status == 1);
		c.status1 = 0x80;
		s2mu106_cable(&c, &b);
		assert(b.status == 3);
		b.current_ua = 500000;
		s2mu106_cable(&c, &b);
		assert(b.status == 1);
	}
	/* the pack thermistor: 12-bit ADC code, 100 kOhm pull-up at 1.8 V, Murata NCP15XH103 */
	{
		struct { uint16_t raw; int32_t hundredths; } cases[] = {
			{ 0, 12500 }, { 21, 12500 }, { 22, 12438 }, { 58, 8543 }, { 119, 6025 }, { 120, 5996 },
			{ 190, 4535 }, { 191, 4517 }, { 192, 4499 }, { 225, 4011 }, { 266, 3501 }, { 314, 3004 },
			{ 372, 2503 }, { 373, 2495 }, { 441, 2003 }, { 622, 1003 }, { 739, 500 }, { 876, 1 },
			{ 1036, -498 }, { 1430, -1500 }, { 1661, -2000 }, { 1662, -2002 }, { 2709, -3997 },
			{ 4095, -4000 },
		};

		for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
			assert(s2mu106_thermistor_hundredths(cases[i].raw) == cases[i].hundredths);
		}
		/* the safety limits: >= 45 C and >= 60 C, as the watcher acts on them (hundredths) */
		assert(s2mu106_thermistor_hundredths(191) >= 4500 && s2mu106_thermistor_hundredths(192) < 4500);
		assert(s2mu106_thermistor_hundredths(119) >= 6000 && s2mu106_thermistor_hundredths(120) < 6000);
		/* monotonic: a hotter pack reads a lower code */
		for (unsigned raw = 22; raw < 2710; raw++) {
			assert(s2mu106_thermistor_hundredths(raw) > s2mu106_thermistor_hundredths(raw + 1));
		}
	}
	/* what the thermal guard trusts as a real battery reading: the NTC table's range plus the A50 gauge's */
	assert(hakios_battery_temperature_known(-40) && hakios_battery_temperature_known(-1));
	assert(hakios_battery_temperature_known(0) && hakios_battery_temperature_known(45));
	assert(hakios_battery_temperature_known(60) && hakios_battery_temperature_known(100));
	assert(hakios_battery_temperature_known(125) && hakios_battery_temperature_known(130));
	assert(!hakios_battery_temperature_known(-41) && !hakios_battery_temperature_known(-273));
	assert(!hakios_battery_temperature_known(131) && !hakios_battery_temperature_known(2147483647));
	printf("s2mu106-conv-test: all passed\n");
	return 0;
}
