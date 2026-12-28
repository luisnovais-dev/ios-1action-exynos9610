/*
 * The 56-byte report of a Himax HX83112A's event stack (register 0x30), read into fingers: checksum, the ten points,
 * and what changed since the report before (DOWN, MOVE, UP). No bus and no kernel here, so that the computer can
 * test it (tools/himax-report-test.c). hakios.himax_tp.c is the driver; it names the sources of these facts.
 *
 *   0-39   ten points of 4 bytes: X then Y, 16 bits each, big-endian; 0xFFFF where there is none
 *   40-49  each point's width
 *   50-51  filler
 *   52     the number of fingers in the low nibble; 0xFF none
 *   53-54  the firmware's state
 *   55     makes the 56 bytes add up to 0 modulo 256
 * On the phone some reads do not add up: the one kept was an empty report (bytes 4-54 0xFF, byte 55 0x37, the empty
 * report's checksum) with the last finger's X and Y still in bytes 0-3. Such an "empty tail" is told apart here; what
 * to do with it is the driver's choice.
 * A report of zeros adds up too, and is not one. 56 bytes of 0xEB, 0xEC or 0xED: the chip asks to be recovered (ESD).
 */
#ifndef HAKIOS_HIMAX_REPORT_H
#define HAKIOS_HIMAX_REPORT_H
#include <sys/hakios.input.h>

#define HIMAX_REPORT            56
#define HIMAX_FINGERS           10
#define HIMAX_X_MAX             1080            /* the device tree's himax,panel-coords */
#define HIMAX_Y_MAX             2520

enum himax_result {
	HIMAX_REPORT_OK,
	HIMAX_REPORT_ZERO,
	HIMAX_REPORT_BAD_SUM,
	HIMAX_REPORT_ESD,
	HIMAX_REPORT_EMPTY_TAIL,                /* a wrong checksum, bytes 40-55 an empty report's */
};

#define HIMAX_EMPTY_SUM         0x37            /* byte 55 of a report of 55 bytes 0xFF */

struct himax_fingers {
	uint32_t down;                          /* one bit a finger */
	uint16_t x[HIMAX_FINGERS], y[HIMAX_FINGERS];    /* the chip's coordinates */
};

/* what the report says; `f` is written only for HIMAX_REPORT_OK */
static inline enum himax_result
himax_report_parse(const uint8_t *r, struct himax_fingers *f)
{
	uint32_t sum = 0, any = 0, same = 1;

	for (uint32_t i = 0; i < HIMAX_REPORT; i++) {
		sum += r[i];
		any |= r[i];
		same &= r[i] == r[0];
	}
	if (same && r[0] >= 0xeb && r[0] <= 0xed) {
		return HIMAX_REPORT_ESD;
	}
	if (any == 0) {
		return HIMAX_REPORT_ZERO;
	}
	if ((sum & 0xff) != 0) {
		for (uint32_t i = 40; i < 55; i++) {
			if (r[i] != 0xff) {
				return HIMAX_REPORT_BAD_SUM;
			}
		}
		return r[55] == HIMAX_EMPTY_SUM ? HIMAX_REPORT_EMPTY_TAIL : HIMAX_REPORT_BAD_SUM;
	}
	f->down = 0;
	for (uint32_t i = 0; i < HIMAX_FINGERS; i++) {
		uint32_t x = (uint32_t)r[4 * i] << 8 | r[4 * i + 1], y = (uint32_t)r[4 * i + 2] << 8 | r[4 * i + 3];

		f->x[i] = f->y[i] = 0;
		if (r[52] != 0xff && x <= HIMAX_X_MAX && y <= HIMAX_Y_MAX) {
			f->down |= 1u << i;
			f->x[i] = (uint16_t)x;
			f->y[i] = (uint16_t)y;
		}
	}
	return HIMAX_REPORT_OK;
}

typedef void (*himax_post)(void *context, uint32_t type, uint32_t finger, uint32_t x, uint32_t y);

/*
 * `now` against `was`, which becomes it: a sample for every finger that landed, moved or lifted (a lifted one where it
 * was last), x and y scaled to the queue's 0-65535. A finger that has not moved says nothing: the same report may be
 * read more than once.
 */
static inline void
himax_report_track(struct himax_fingers *was, const struct himax_fingers *now, himax_post post, void *context)
{
	for (uint32_t i = 0; i < HIMAX_FINGERS; i++) {
		bool before = (was->down >> i) & 1, after = (now->down >> i) & 1;
		uint32_t type, x, y;

		if (!before && !after) {
			continue;
		}
		if (before && after && was->x[i] == now->x[i] && was->y[i] == now->y[i]) {
			continue;
		}
		type = !after ? HAKIOS_TOUCH_UP : (before ? HAKIOS_TOUCH_MOVE : HAKIOS_TOUCH_DOWN);
		x = after ? now->x[i] : was->x[i];
		y = after ? now->y[i] : was->y[i];
		post(context, type, i, x * 65535 / HIMAX_X_MAX, y * 65535 / HIMAX_Y_MAX);
	}
	*was = *now;
}
#endif
