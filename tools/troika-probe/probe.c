/*
 * Boot probe for the Motorola One Action (troika, Exynos 9610). Started with `fastboot boot`; writes nothing to storage.
 * It reports on the screen how the boot loader handed over (exception level, device tree, load address, ramdisk,
 * command line, watchdogs, display DMA), keeps a copy in the pstore RAM region, and restarts after 60 seconds.
 * The idea of a probe before XNU comes from wardevsa/ios-a5xelte (herolte) and orhunnx/ios-a5xelte; the code is new.
 *
 * -DMIN: no display register reads, and both watchdog counters are reloaded while waiting (to isolate an early reset).
 * -DQEMU: for QEMU's virt machine; prints to its PL011 and touches no Exynos register.
 */
#include <stdint.h>
#include "font8x8.h"

#define FB_BASE     0xED000000ULL   /* where the boot loader draws (docs/troika/DISPLAY.md) */
#define FB_REGION   0xEC000000ULL   /* start of the reserved region: marked too, in case the above is wrong */
#define FB_W        1080
#define FB_H        2520
#define SCALE       3
#define LOG_BASE    0xF94AF800ULL   /* console zone of the phone's ramoops (docs/troika/RAMOOPS.md) */
#define LOG_MAX     0x4000
#define WDT_CL0     0x10050000ULL
#define WDT_CL1     0x10060000ULL
#define PMU_BASE    0x11860000ULL
#define WAIT_S      60
#define TIMER_HZ    26000000ULL     /* the device tree's timer; the Motorola leaves CNTFRQ_EL0 at 0 */

#define SYSREG(r) ({ uint64_t v; __asm__ volatile("mrs %0, " #r : "=r"(v)); v; })

static __attribute__((unused)) uint32_t rd32(uint64_t a) { return *(volatile uint32_t *)a; }
static void wr32(uint64_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

static int row, col;
static uint32_t log_len;

static void fill(uint64_t base, int x, int y, int w, int h, uint32_t color)
{
	for (int j = y; j < y + h; j++)
		for (int i = x; i < x + w; i++)
			wr32(base + (uint64_t)j * FB_W * 4 + (uint64_t)i * 4, color);
}

static void glyph(int x, int y, char c)
{
	for (int j = 0; j < 8; j++)
		for (int i = 0; i < 8; i++)
			fill(FB_BASE, x + i * SCALE, y + j * SCALE, SCALE, SCALE,
			     (font8x8[c - 32][j] >> i) & 1 ? 0xffffffff : 0xff000000);
}

/* persistent_ram's layout: "DBGC", start, size, data. Whether TWRP's ramoops reads this spot is not confirmed. */
static void log_char(char c)
{
	if (log_len >= LOG_MAX)
		return;
	*(volatile uint8_t *)(LOG_BASE + 12 + log_len++) = (uint8_t)c;
	wr32(LOG_BASE + 4, log_len);
	wr32(LOG_BASE + 8, log_len);
}

static void putc_(char c)
{
#ifdef QEMU
	wr32(0x09000000, (uint8_t)c);
#endif
	log_char(c);
	if (c == '\n' || col >= FB_W / (8 * SCALE) - 1) {
		row++;
		col = 0;
		if (c == '\n')
			return;
	}
	if (c >= 32 && c < 127)
		glyph(8 + col++ * 8 * SCALE, 160 + row * 10 * SCALE, c);
}

static void puts_(const char *s) { while (*s) putc_(*s++); }

static void hex(uint64_t v)
{
	int s = 60;
	puts_("0x");
	while (s > 0 && !(v >> s))
		s -= 4;
	for (; s >= 0; s -= 4)
		putc_("0123456789abcdef"[(v >> s) & 15]);
}

static void line(const char *name, uint64_t v) { puts_(name); hex(v); putc_('\n'); }

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static int same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

static int contains(const char *s, uint32_t n, const char *w)
{
	for (uint32_t i = 0; i < n; i++) {
		uint32_t k = 0;
		while (w[k] && i + k < n && s[i + k] == w[k])
			k++;
		if (!w[k])
			return 1;
	}
	return 0;
}

/* /chosen only. The command line is never printed: the loader puts the serial number and MAC addresses in it. */
static void chosen(const uint8_t *fdt)
{
	if (((uint64_t)fdt & 7) || !fdt || be32(fdt) != 0xd00dfeed) {
		puts_("DT: no valid tree at x0\n");
		return;
	}
	line("DT size: ", be32(fdt + 4));
	const uint8_t *p = fdt + be32(fdt + 8);
	const char *strings = (const char *)fdt + be32(fdt + 12);
	int depth = 0, in = 0, found = 0;
	for (;;) {
		uint32_t tok = be32(p);
		p += 4;
		if (tok == 1) {
			const char *name = (const char *)p;
			uint32_t n = 0;
			while (name[n])
				n++;
			if (++depth == 2 && same(name, "chosen"))
				in = found = 1;
			p += (n + 4) & ~3u;
		} else if (tok == 2) {
			if (depth-- == 2)
				in = 0;
		} else if (tok == 3) {
			uint32_t len = be32(p);
			const char *name = strings + be32(p + 4);
			const uint8_t *v = p + 8;
			if (in && depth == 2) {
				if (same(name, "bootargs")) {
					line("bootargs bytes: ", len);
					puts_(contains((const char *)v, len, "troika.probe=1") ? "our cmdline: PASSED ON\n"
					                                                     : "our cmdline: NOT FOUND\n");
				} else if (same(name, "linux,initrd-start") || same(name, "linux,initrd-end")) {
					puts_(name);
					line(": ", len == 8 ? (uint64_t)be32(v) << 32 | be32(v + 4) : be32(v));
				}
			}
			p += 8 + ((len + 3) & ~3u);
		} else if (tok != 4) {
			break;
		}
	}
	if (!found)
		puts_("DT: no /chosen\n");
}

static void wait_and_restart(void)
{
	uint64_t f = SYSREG(cntfrq_el0), t = SYSREG(cntpct_el0);
	if (!f)
		f = TIMER_HZ;
	for (int s = WAIT_S; s > 0; s--) {
		fill(FB_BASE, 8, 100, 400, 8 * SCALE, 0xff000000);
		fill(FB_BASE, 8, 100, s * 6, 8 * SCALE, 0xff00ff00);
		while (SYSREG(cntpct_el0) - t < (uint64_t)(WAIT_S - s + 1) * f) {
#if defined(MIN) && !defined(QEMU)
			wr32(WDT_CL0 + 8, 0xffff);     /* WTCNT */
			wr32(WDT_CL1 + 8, 0xffff);
#endif
		}
	}
	puts_("restarting\n");
#ifndef QEMU
	wr32(PMU_BASE + 0x400, 1);     /* SWRESET */
#endif
	for (;;)
		__asm__ volatile("wfe");
}

void probe_fault(uint64_t esr, uint64_t elr, uint64_t far)
{
	static int again;
	if (!again++) {
		puts_("\nEXCEPTION\n");
		line("ESR ", esr);
		line("ELR ", elr);
		line("FAR ", far);
	}
	wait_and_restart();
}

void probe_main(const uint8_t *fdt, uint64_t load)
{
	uint64_t el = SYSREG(CurrentEL) >> 2;

#ifndef QEMU
	/* A watchdog left counting by the boot loader would cut the report short. */
	uint32_t w0 = rd32(WDT_CL0), w1 = rd32(WDT_CL1);
	wr32(WDT_CL0, w0 & ~0x21u);
	wr32(WDT_CL1, w1 & ~0x21u);
#endif
	wr32(LOG_BASE, 0x43474244);
	wr32(LOG_BASE + 4, 0);
	wr32(LOG_BASE + 8, 0);

	fill(FB_REGION, 0, 0, FB_W, 80, 0xffff00ff);      /* magenta: seen only if FB_REGION is what is scanned out */
	fill(FB_BASE, 0, 0, FB_W, FB_H, 0xff000000);
	fill(FB_BASE, 0, 0, FB_W / 3, 80, 0xffff0000);    /* red, green, blue, left to right */
	fill(FB_BASE, FB_W / 3, 0, FB_W / 3, 80, 0xff00ff00);
	fill(FB_BASE, 2 * FB_W / 3, 0, FB_W / 3, 80, 0xff0000ff);

	puts_("TROIKA BOOT PROBE\n\n");
	line("exception level: ", el);
	line("load address: ", load);
	line("device tree: ", (uint64_t)fdt);
	line("MIDR: ", SYSREG(midr_el1));
	line("MPIDR: ", SYSREG(mpidr_el1));
	line("CNTFRQ: ", SYSREG(cntfrq_el0));
	line("SCTLR: ", el == 2 ? SYSREG(sctlr_el2) : SYSREG(sctlr_el1));
#ifndef QEMU
	line("WTCON cluster0: ", w0);
	line("WTCON cluster1: ", w1);
#endif
	chosen(fdt);
	puts_("\n");
#if !defined(QEMU) && !defined(MIN)
	/* last: if a display block is not clocked, the read faults and everything above is already on screen */
	/* time to photograph the report before the reads that could reset the SoC */
	for (uint64_t t = SYSREG(cntpct_el0); SYSREG(cntpct_el0) - t < 15 * TIMER_HZ;)
		;
	puts_("display DMA (read only):\n");
	for (uint64_t a = 0x14881040; a <= 0x14884040; a += 0x1000)
		line("  IDMA_BASE_Y: ", rd32(a));
	line("  DPU SysMMU CTRL: ", rd32(0x14820000));
#endif
	puts_("\ntake a photo; restarting in 60 s\n");
	wait_and_restart();
}
