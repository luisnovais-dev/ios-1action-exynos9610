/*
 * The extra RAM banks of boot-arg ram_banks=1: which parts of the free blocks outside XNU's window the loader claims
 * and lists in /chosen "hakios-ram-banks" (xnu/files/osfmk/arm64/hakios_ram_banks.inc reads it). No firmware calls here,
 * so that core/tests/ram_banks_test.c runs the same code on the host. docs/troika/RAM.md.
 */
#ifndef XNULOADER_RAMBANKS_H
#define XNULOADER_RAMBANKS_H

#include <stdint.h>

#define RAM_EXTRA_MAX   15              /* besides the window; the kernel's table holds 64 */
#define RAM_EXTRA_ALIGN 0x200000ULL     /* the shim's mapping blocks, and a multiple of the kernel's page */
#define RAM_EXTRA_MIN   0x2000000ULL    /* a smaller piece is not worth a bank */

struct ram_range { uint64_t base, size; };

/*
 * Appends to out[*n] the parts of [lo, hi) that meet none of skip[] (size 0 entries ignored), rounded inwards to
 * RAM_EXTRA_ALIGN and at least RAM_EXTRA_MIN long, lowest first. Returns the bytes left out because out[] was full.
 */
static inline uint64_t
ram_extra_add(struct ram_range *out, int *n, uint64_t lo, uint64_t hi, const struct ram_range *skip, int nskip)
{
	uint64_t dropped = 0;

	while (lo < hi) {
		uint64_t end = hi, next = hi;

		/* the first skipped range that reaches into [lo, hi) */
		for (int i = 0; i < nskip; i++) {
			uint64_t a = skip[i].base, b = a + skip[i].size;

			if (skip[i].size != 0 && b > lo && a < end) {
				end = a > lo ? a : lo;
				next = b;
			}
		}
		uint64_t from = (lo + RAM_EXTRA_ALIGN - 1) & ~(RAM_EXTRA_ALIGN - 1), to = end & ~(RAM_EXTRA_ALIGN - 1);

		if (to > from && to - from >= RAM_EXTRA_MIN) {
			if (*n < RAM_EXTRA_MAX) {
				out[*n].base = from;
				out[*n].size = to - from;
				++*n;
			} else {
				dropped += to - from;
			}
		}
		lo = next;
	}
	return dropped;
}

#endif
