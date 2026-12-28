/*
 * The Motorola One Action's panel switched off and on (troika: an LCD on a Himax HX83112A, MIPI video mode on DSIM0 of the
 * Exynos 9610, 0x148E0000). iOS says "screen off / on" itself: IOMobileFramebuffer's selector 12 (backboardd, on the power
 * key), which reaches the panel driver registered with hakios_panel_register_power() (hakios.backlight.cpp). The DECON
 * and the DSIM keep running as the boot loader set them; no rail, GPIO or clock is touched. Only with boot-arg hx83112a=:
 *   1  off: the backlight chip disabled (hakios_lm36923_power()); on: enabled again. Needs lcd_bl=3
 *   2  also the panel: DCS 28 and 10 (display off, sleep in) after the light goes, 11 and 29 (sleep out, display on) before
 *      it comes back. The delays are those of the phone's GPL kernel (dpu20/panels/hix83112a_lcd_ctrl.c, read for facts).
 * Android also cuts the panel's rails and resends an initialisation table afterwards; whether the panel comes back from
 * sleep in without that is what level 2 is there to find out. The touch screen is the same chip: at level 2 it may stop
 * until the panel is back. The power key, read by another driver, always wakes.
 */
#include <kern/clock.h>
#include <kern/locks.h>
#include <libkern/libkern.h>
#include <mach/mach_time.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <sys/systm.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
extern int hakios_panel_register_power(int (*power)(int on));  /* hakios.backlight.cpp */
extern int hakios_lm36923_power(int on);                       /* hakios.lm36923.c */
void hakios_hx83112a_init(void);

#define DSIM_PA         0x148E0000UL
#define DSIM_INTSRC     0x50
#define  SFR_PH_EMPTY   (1u << 28)
#define DSIM_PKTHDR     0x58
#define DSIM_FIFOCTRL   0x68
#define  FULL_PH        (1u << 11)
#define  EMPTY_PH       (1u << 10)
#define DCS_SHORT       0x05

static vm_offset_t dsim;
static lck_mtx_t *lock;
static uint32_t step;
static bool off;

static int say(const char *format, ...) __printflike(1, 2);

static int
say(const char *format, ...)
{
	char line[200];
	va_list list;

	va_start(list, format);
	vsnprintf(line, sizeof(line), format, list);
	va_end(list);
	loader_log_line(line);
	return printf("%s", line);
}

static inline uint32_t rd(uint32_t at) { return *(volatile uint32_t *)(dsim + at); }
static inline void wr(uint32_t at, uint32_t v) { *(volatile uint32_t *)(dsim + at) = v; }

static uint64_t
deadline_ms(uint32_t ms)
{
	uint64_t interval;

	nanoseconds_to_absolutetime((uint64_t)ms * NSEC_PER_MSEC, &interval);
	return mach_absolute_time() + interval;
}

/* one DCS command with no parameter, through the command FIFO: true once the DSIM says it has gone out */
static bool
dcs(uint8_t command)
{
	uint64_t deadline = deadline_ms(50);
	bool sent;

	while ((rd(DSIM_FIFOCTRL) & FULL_PH) && mach_absolute_time() < deadline) {
	}
	if (rd(DSIM_FIFOCTRL) & FULL_PH) {
		return false;
	}
	wr(DSIM_INTSRC, SFR_PH_EMPTY);
	wr(DSIM_PKTHDR, DCS_SHORT | (uint32_t)command << 8);
	for (deadline = deadline_ms(50); !(rd(DSIM_INTSRC) & SFR_PH_EMPTY) && !(rd(DSIM_FIFOCTRL) & EMPTY_PH) &&
	    mach_absolute_time() < deadline;) {
	}
	sent = (rd(DSIM_INTSRC) & SFR_PH_EMPTY) || (rd(DSIM_FIFOCTRL) & EMPTY_PH);
	wr(DSIM_INTSRC, SFR_PH_EMPTY);
	return sent;
}

static int
panel_power(int on)
{
	bool ok = true;
	int light = 0;

	lck_mtx_lock(lock);
	if (!on && !off) {
		light = hakios_lm36923_power(0);
		if (step >= 2) {
			ok = dcs(0x28);
			delay_for_interval(20, NSEC_PER_MSEC);
			ok = dcs(0x10) && ok;
			delay_for_interval(125, NSEC_PER_MSEC);
		}
		off = true;
		say("hx83112a: screen off: backlight %s%s\n", light ? "NOT OFF" : "off",
		    step < 2 ? "" : ok ? ", panel asleep (28, 10)" : ", panel commands NOT SENT");
	} else if (on && off) {
		if (step >= 2) {
			ok = dcs(0x11);
			delay_for_interval(120, NSEC_PER_MSEC);
			ok = dcs(0x29) && ok;
			delay_for_interval(20, NSEC_PER_MSEC);
		}
		light = hakios_lm36923_power(1);
		off = false;
		say("hx83112a: screen on: backlight %s%s\n", light ? "NOT ON" : "on",
		    step < 2 ? "" : ok ? ", panel awake (11, 29)" : ", panel commands NOT SENT");
	}
	lck_mtx_unlock(lock);
	return ok && light == 0 ? 0 : EIO;
}

void
hakios_hx83112a_init(void)
{
	if (!PE_parse_boot_argn("hx83112a", &step, sizeof(step)) || step == 0) {
		return;
	}
	lock = lck_mtx_alloc_init(lck_grp_alloc_init("hx83112a", LCK_GRP_ATTR_NULL), LCK_ATTR_NULL);
	if (step >= 2) {
		dsim = ml_io_map(DSIM_PA, 0x1000);
		if (dsim == 0) {
			say("hx83112a: cannot map DSIM0 at 0x%lx: the backlight alone\n", DSIM_PA);
			step = 1;
		}
	}
	(void)hakios_panel_register_power(panel_power);
	say("hx83112a: step %u: iOS's screen off and on reach the %s\n", step, step < 2 ? "backlight" : "backlight and the panel");
}
