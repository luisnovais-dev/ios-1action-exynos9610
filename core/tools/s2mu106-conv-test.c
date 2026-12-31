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
	assert(b.design_uah == 0 && b.full_uah == 0 && b.charge_uah == 0 && b.cycles == 0);
	/* health: RBATCAP shifted by two is the learnt full, BATCAP as it stands is the design;
	   3500 mAh is the troika table's number and the TWRP's charge_full of 2026-12-31 */
	r.has_health = 1, r.rbatcap = 3500 << 2, r.batcap = 3500;
	assert(s2mu106_convert(&r, &b) == 0);
	assert(b.full_uah == 3500000 && b.design_uah == 3500000 && b.charge_uah == 1750000);
	r.rbatcap = 2800 << 2;                  /* a worn battery: 80% of the design */
	assert(s2mu106_convert(&r, &b) == 0);
	assert(b.full_uah == 2800000 && b.charge_uah == 1400000);
	r.rbatcap = 0xFFFF, r.batcap = 0xFFFF;  /* a bus reading all ones publishes nothing */
	assert(s2mu106_convert(&r, &b) == 0);
	assert(b.full_uah == 0 && b.design_uah == 0 && b.charge_uah == 0);
	r.rbatcap = 1000 << 2, r.batcap = 3500; /* far below any learning Motorola accepts */
	assert(s2mu106_convert(&r, &b) == 0 && b.full_uah == 0);
	r.has_health = 0, r.rbatcap = 3500 << 2, r.batcap = 3500;
	assert(s2mu106_convert(&r, &b) == 0 && b.full_uah == 0 && b.design_uah == 0);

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
		struct s2mu106_cable_raw c = { .status0 = 0, .status1 = 0x80, .apple = 0 };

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
	/* what is on the other end of the cable (MUIC DEVICE_TYP1/2, CHG_TYP, DEVICE_APPLE) */
	{
		struct s2mu106_cable_raw c = { .status0 = 0x05, .status1 = 0, .apple = 0x03, .has_type = 1 };

		b.current_ua = 500000;
		c.typ1 = 0x04;                          /* USB alone: a computer's port */
		s2mu106_cable(&c, &b);
		assert(b.external && b.usb_type == 1 && b.usb_voltage_uv == 0 && b.usb_current_ua == 0);
		c.typ1 = 0x20;                          /* CDP alone */
		s2mu106_cable(&c, &b);
		assert(b.usb_type == 3);
		c.typ1 = 0x40;                          /* DCP alone, and with USB, and with CDP */
		s2mu106_cable(&c, &b);
		assert(b.usb_type == 2 && b.usb_voltage_uv == 0);
		c.typ1 = 0x44;
		s2mu106_cable(&c, &b);
		assert(b.usb_type == 2);
		c.typ1 = 0x60;
		s2mu106_cable(&c, &b);
		assert(b.usb_type == 2);
		c.typ1 = 0x24;                          /* a combination Motorola's routine does not name */
		s2mu106_cable(&c, &b);
		assert(b.external && b.usb_type == 0);
		c.typ1 = 0, c.typ2 = 0x80;              /* SDP the slow way */
		s2mu106_cable(&c, &b);
		assert(b.usb_type == 1);
		c.typ2 = 0, c.apple = 0x13;             /* an Apple 2.4 A charger, VBUS there */
		s2mu106_cable(&c, &b);
		assert(b.usb_type == 2 && b.usb_voltage_uv == 5000000 && b.usb_current_ua == 2400000);
		c.apple = 0x83;                         /* Apple 0.5 A */
		s2mu106_cable(&c, &b);
		assert(b.usb_current_ua == 500000);
		c.apple = 0x03, c.chg_typ = 0x08;       /* the fall-back bits: a charger */
		s2mu106_cable(&c, &b);
		assert(b.usb_type == 2 && b.usb_current_ua == 0);
		c.chg_typ = 0, c.has_type = 0, c.typ1 = 0x40;   /* type not read: unknown, cable still seen */
		s2mu106_cable(&c, &b);
		assert(b.external && b.usb_type == 0);
		c.has_type = 1, c.apple = 0, c.status0 = 0;     /* no cable: no type, whatever the bits say */
		s2mu106_cable(&c, &b);
		assert(!b.external && b.usb_type == 0 && b.status == 2);
		/* the input limit as set: 0x2E was the 1200 mA read on the phone on 2026-12-28 */
		c.has_input_limit = 1, c.input_limit = 0x2E;
		assert(s2mu106_input_limit_ma(&c) == 1200);
		c.has_input_limit = 0;
		assert(s2mu106_input_limit_ma(&c) == -1);
	}
	printf("s2mu106-conv-test: all passed\n");
	return 0;
}
