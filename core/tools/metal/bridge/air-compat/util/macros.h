/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* The few Mesa util macros the AIR reader (tools/mesa/air/air_bitcode.c,
 * air_module.c, air_layout.c) uses, so the Metal frontend can link that
 * reader without a Mesa tree. Written from the call sites, not copied:
 * MAX2/MIN2 pick the larger/smaller, ARRAY_SIZE counts, ALIGN_POT rounds
 * up to a power-of-two alignment. */
#ifndef NB_AIR_COMPAT_MACROS_H
#define NB_AIR_COMPAT_MACROS_H

#define MAX2(a, b) ((a) > (b) ? (a) : (b))
#define MIN2(a, b) ((a) < (b) ? (a) : (b))
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define ALIGN_POT(x, align) (((x) + (align) - 1) & ~((align) - 1))

#endif
