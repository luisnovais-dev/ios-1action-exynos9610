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

/*
 * The cable, from two other parts of the same chip (read only):
 *   charger, 0x3D  0x0E bits 2:0  the USB input: 3 or 5 is a good supply; bits 7:5 = 0xA0 or 0x60 while it charges
 *                  0x0F           bit 7 not charging; bit 1 top-off, bit 0 done
 *                  0x19           the input current limit the charger is set to: mA = n * 25 + 50 (logged only:
 *                                 it is a setting somebody left, not what the adapter can give, and this
 *                                 driver never writes it; docs/troika/CARGA.md)
 *   MUIC,    0x3E  0x47           DEVICE_TYP1: bit 6 a dedicated charger (DCP), bit 5 a charging downstream
 *                                 port (CDP), bit 2 a computer's USB port (SDP)
 *                  0x48           DEVICE_TYP2: bit 7 SDP seen the slow way (SDP_1P8S)
 *                  0x4D           CHG_TYP: bits 7, 5, 3 and 4 together are Motorola's "a charger" fall-back
 *                  0x4E           DEVICE_APPLE: bit 1 there is voltage on VBUS; bits 7:4 an Apple charger's
 *                                 class, 0.5, 1, 2 and 2.4 A
 * The type cases and their order are Motorola's detect routine (drivers/muic/s2mu106-muic.c of
 * vizPilot/kernel_motorola_exynos9610, branch twelve, GPL-2.0 or later; read, not copied), which only
 * believes a type while VBUS is there. Whether the MUIC's detection has run at all by the time this
 * kernel reads it, coming from the boot loader rather than Android, is not known yet: the raw bytes go
 * to the log so a session can tell "no type" from "the wrong type".
 */
struct s2mu106_cable_raw {
	uint8_t status0, status1, apple;
	uint8_t typ1, typ2, chg_typ, input_limit;
	int has_type;                   /* typ1, typ2 and chg_typ were read */
	int has_input_limit;            /* input_limit was read */
};

/* the charger's input current limit as set, in milliamps; -1 when it was not read */
static inline int
s2mu106_input_limit_ma(const struct s2mu106_cable_raw *c)
{
	return c->has_input_limit ? (int)c->input_limit * 25 + 50 : -1;
}

/* over what s2mu106_convert() made: the cable as the chip sees it, not as the current suggests */
static inline void
s2mu106_cable(const struct s2mu106_cable_raw *c, struct hakios_battery_state *b)
{
	unsigned input = c->status0 & 0x07, charge = c->status0 & 0xE0;

	b->external = (c->apple & 0x02) != 0 || input == 3 || input == 5;
	/*
	 * What is on the other end, as Linux's POWER_SUPPLY_USB_TYPE_* (1 a computer's port, 2 a charger,
	 * 3 a charging downstream port), which hakios.battery.cpp turns into the adapter family iOS
	 * shows. Unknown stays 0 rather than guessed: a dedicated charger may also be a fast charger at
	 * more than 5 V, so no voltage or current is published for it, and the input limit above is a
	 * setting, not the adapter. An Apple charger's class is the one current the chip itself names,
	 * at the 5 V those classes are defined at.
	 */
	b->usb_type = 0;
	b->usb_voltage_uv = 0;
	b->usb_current_ua = 0;
	if (b->external && c->has_type) {
		if (c->typ1 == 0x20) {                          /* CDP alone */
			b->usb_type = 3;
		} else if (c->typ1 == 0x04) {                   /* USB alone */
			b->usb_type = 1;
		} else if (c->typ1 == 0x40 || c->typ1 == 0x44 || c->typ1 == 0x60) {
			b->usb_type = 2;                        /* DCP, alone or with USB or CDP */
		} else if (c->typ2 == 0x80) {                   /* SDP_1P8S alone */
			b->usb_type = 1;
		} else if (c->apple & 0xF0) {                   /* an Apple charger */
			b->usb_type = 2;
			b->usb_voltage_uv = 5000000;
			b->usb_current_ua = (c->apple & 0x10) ? 2400000 :
			    (c->apple & 0x20) ? 2000000 : (c->apple & 0x40) ? 1000000 : 500000;
		} else if (c->chg_typ & 0xB8) {                 /* Motorola's fall-back: a charger */
			b->usb_type = 2;
		}
	}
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
