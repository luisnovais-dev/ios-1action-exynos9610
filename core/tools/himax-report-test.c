/* cc -Wall -Wextra -Werror -I <dir with sys/hakios.input.h> tools/himax-report-test.c (tools/himax-report-test.sh) */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "../drivers/input/hakios.himax_report.h"

static struct { uint32_t type, finger, x, y; } got[32];
static unsigned n;

static void
post(void *context, uint32_t type, uint32_t finger, uint32_t x, uint32_t y)
{
	(void)context;
	assert(n < 32);
	got[n].type = type, got[n].finger = finger, got[n].x = x, got[n].y = y, n++;
}

static void
seal(uint8_t *r)
{
	uint32_t sum = 0;

	for (int i = 0; i < 55; i++) {
		sum += r[i];
	}
	r[55] = (uint8_t)(0x100 - (sum & 0xff));
}

/* no finger, as the phone sends it: 55 bytes of 0xFF and the checksum */
static void
empty(uint8_t *r)
{
	memset(r, 0xff, HIMAX_REPORT);
	seal(r);
}

static void
finger(uint8_t *r, int i, unsigned x, unsigned y)
{
	r[4 * i] = x >> 8, r[4 * i + 1] = x & 0xff, r[4 * i + 2] = y >> 8, r[4 * i + 3] = y & 0xff;
	r[52] = 1;
	seal(r);
}

static void
feed(struct himax_fingers *was, const uint8_t *r)
{
	struct himax_fingers now;

	n = 0;
	assert(himax_report_parse(r, &now) == HIMAX_REPORT_OK);
	himax_report_track(was, &now, post, NULL);
}

int
main(void)
{
	struct himax_fingers was = { 0 }, f;
	uint8_t r[HIMAX_REPORT];

	memset(r, 0, sizeof(r));
	assert(himax_report_parse(r, &f) == HIMAX_REPORT_ZERO);
	for (int b = 0xeb; b <= 0xed; b++) {
		memset(r, b, sizeof(r));
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_ESD);
	}
	empty(r);
	r[55]++;
	assert(himax_report_parse(r, &f) == HIMAX_REPORT_BAD_SUM);
	empty(r);
	assert(r[55] == HIMAX_EMPTY_SUM);
	feed(&was, r);
	assert(n == 0 && was.down == 0);

	/* the wrong read kept from the phone (docs/troika/logs/2026-12-27-toque-1-console.log, 14.9 s) */
	r[0] = 0x00, r[1] = 0x7e, r[2] = 0x00, r[3] = 0xef;
	assert(himax_report_parse(r, &f) == HIMAX_REPORT_EMPTY_TAIL);
	r[52] = 1;                              /* a count: not an empty tail */
	assert(himax_report_parse(r, &f) == HIMAX_REPORT_BAD_SUM);
	r[52] = 0xff, r[55] = 0x38;
	assert(himax_report_parse(r, &f) == HIMAX_REPORT_BAD_SUM);

	/* down (big-endian: 0x0102 = 258, 0x0304 = 772), still, move, up */
	finger(r, 0, 258, 772);
	feed(&was, r);
	assert(n == 1 && got[0].type == HAKIOS_TOUCH_DOWN && got[0].finger == 0);
	assert(got[0].x == 258u * 65535 / 1080 && got[0].y == 772u * 65535 / 2520);
	feed(&was, r);
	assert(n == 0);
	finger(r, 0, 259, 772);
	feed(&was, r);
	assert(n == 1 && got[0].type == HAKIOS_TOUCH_MOVE);
	empty(r);
	feed(&was, r);
	assert(n == 1 && got[0].type == HAKIOS_TOUCH_UP && got[0].x == 259u * 65535 / 1080 && was.down == 0);

	/* the corners, the slot as the finger's number, two at once, one lifting */
	finger(r, 3, 0, 0);
	finger(r, 9, 1080, 2520);
	feed(&was, r);
	assert(n == 2 && got[0].finger == 3 && got[0].x == 0 && got[0].y == 0);
	assert(got[1].finger == 9 && got[1].x == 65535 && got[1].y == 65535);
	empty(r);
	finger(r, 9, 1080, 2520);
	feed(&was, r);
	assert(n == 1 && got[0].finger == 3 && got[0].type == HAKIOS_TOUCH_UP);

	/* outside the panel: not a point (and so finger 9 lifts) */
	empty(r);
	finger(r, 9, 1081, 100);
	finger(r, 1, 100, 2521);
	feed(&was, r);
	assert(n == 1 && got[0].finger == 9 && got[0].type == HAKIOS_TOUCH_UP);

	/* the count 0xFF: none, whatever the points say */
	empty(r);
	finger(r, 0, 10, 10);
	r[52] = 0xff;
	seal(r);
	feed(&was, r);
	assert(n == 0 && was.down == 0);
	/* fb_aspect=2: the picture from row 182, 2338 rows; the band above is not the display */
	{
		struct himax_fingers vwas = { 0 };
		/* the corners of the picture: 182 is its first row, 2519 its last, 2520 the chip's largest */
		empty(r);
		finger(r, 0, 0, 182);
		finger(r, 1, 1080, 2519);
		finger(r, 2, 540, 2520);
		n = 0;
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_OK);
		himax_report_track_viewport(&vwas, &f, 182, 2338, post, NULL);
		assert(n == 3);
		assert(got[0].type == HAKIOS_TOUCH_DOWN && got[0].x == 0 && got[0].y == 0);
		assert(got[1].x == 65535 && got[1].y == 65535);
		assert(got[2].x == 540u * 65535 / 1080 && got[2].y == 65535);
		/* one row into the band: that finger lifts where it was, the others say nothing */
		finger(r, 0, 0, 181);
		n = 0;
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_OK);
		himax_report_track_viewport(&vwas, &f, 182, 2338, post, NULL);
		assert(n == 1 && got[0].finger == 0 && got[0].type == HAKIOS_TOUCH_UP && got[0].y == 0);
		/* sliding back into the picture is still the same gesture: nothing until it lifts */
		finger(r, 0, 0, 400);
		n = 0;
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_OK);
		himax_report_track_viewport(&vwas, &f, 182, 2338, post, NULL);
		assert(n == 0);
		empty(r);
		finger(r, 1, 1080, 2519);
		finger(r, 2, 540, 2520);
		n = 0;
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_OK);
		himax_report_track_viewport(&vwas, &f, 182, 2338, post, NULL);
		assert(n == 0 && vwas.suppressed == 0);
		/* landing in the band and sliding in: no touch at all, and no UP for it either */
		finger(r, 3, 100, 0);
		n = 0;
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_OK);
		himax_report_track_viewport(&vwas, &f, 182, 2338, post, NULL);
		assert(n == 0);
		finger(r, 3, 100, 1000);
		n = 0;
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_OK);
		himax_report_track_viewport(&vwas, &f, 182, 2338, post, NULL);
		assert(n == 0);
		empty(r);
		n = 0;
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_OK);
		himax_report_track_viewport(&vwas, &f, 182, 2338, post, NULL);
		assert(n == 2 && got[0].finger == 1 && got[0].type == HAKIOS_TOUCH_UP);
		assert(got[1].finger == 2 && got[1].type == HAKIOS_TOUCH_UP && got[1].y == 65535);
		assert(vwas.down == 0 && vwas.suppressed == 0);
		/* a fresh touch after that is a touch again, displaced by the band */
		finger(r, 3, 100, 1000);
		n = 0;
		assert(himax_report_parse(r, &f) == HIMAX_REPORT_OK);
		himax_report_track_viewport(&vwas, &f, 182, 2338, post, NULL);
		assert(n == 1 && got[0].type == HAKIOS_TOUCH_DOWN);
		assert(got[0].y == (1000u - 182) * 65535 / 2337);
	}
	puts("Himax report: checksum, zeros, ESD, 0xFFFF, DOWN/MOVE/UP, ten slots, range and scale passed");
	return 0;
}
