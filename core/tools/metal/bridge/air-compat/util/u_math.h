/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* The Mesa util/u_math.h helpers tools/mesa/air/air_layout.c uses, so the
 * Metal frontend can link that file without a Mesa tree. Written from the
 * call sites: DIV_ROUND_UP divides rounding up, ALIGN_NPOT rounds up to a
 * not-necessarily-power-of-two alignment, util_next_power_of_two{,64}
 * round up to a power of two (0 and 1 give 1). */
#ifndef NB_AIR_COMPAT_U_MATH_H
#define NB_AIR_COMPAT_U_MATH_H

#include <stdint.h>

#define DIV_ROUND_UP(a, b) (((a) + (b) - 1) / (b))
#define ALIGN_NPOT(x, align) \
   ((align) <= 1 ? (x) : (((x) + (align) - 1) / (align)) * (align))

static inline unsigned
util_next_power_of_two(unsigned x)
{
   if (x <= 1)
      return 1;
   x--;
   x |= x >> 1;
   x |= x >> 2;
   x |= x >> 4;
   x |= x >> 8;
   x |= x >> 16;
   return x + 1;
}

static inline uint64_t
util_next_power_of_two64(uint64_t x)
{
   if (x <= 1)
      return 1;
   x--;
   x |= x >> 1;
   x |= x >> 2;
   x |= x >> 4;
   x |= x >> 8;
   x |= x >> 16;
   x |= x >> 32;
   return x + 1;
}

#endif
