/* The S2MU106 gauge's conversions (drivers/power/hakios.s2mu106_conv.h), on the computer: tools/s2mu106-conv-test.sh */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/hakios.input.h>
#include "../drivers/power/hakios.s2mu106_conv.h"

int
main(void)
{
	struct hakios_battery_state b;
	/* 4.000 V, 500 mA leaving the battery, 50 %, 25 C */
	struct s2mu106_raw r = { .vbat = 32768, .current = 2048, .soc = 8192, .temperature = 25 * 256, .has_temperature = 1 };

	assert(s2mu106_convert(&r, &b) == 0);
	assert(b.size == sizeof(b) && b.present == 1);
	assert(b.voltage_uv == 4000000 && b.current_ua == -500000);
	assert(b.percent_hundredths == 5000 && b.temperature_hundredths == 2500);
	assert(b.external == 0 && b.status == 2);
	assert(b.design_uah == 0 && b.full_uah == 0 && b.cycles == 0);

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
	assert(s2mu106_convert(&r, &b) == 0 && b.temperature_hundredths == -550);
	r.has_temperature = 0;                  /* -273, as hakios.battery.c rounds it */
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
	printf("s2mu106-conv-test: all passed\n");
	return 0;
}
