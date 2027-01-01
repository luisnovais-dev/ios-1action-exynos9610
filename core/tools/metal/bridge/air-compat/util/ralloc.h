/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* A minimal ralloc with the semantics the AIR reader
 * (tools/mesa/air/air_bitcode.c, air_module.c) relies on, so the Metal
 * frontend can link that reader without a Mesa tree: allocations form a
 * tree under a parent context, ralloc_free(parent) frees the whole tree,
 * reralloc grows one allocation keeping its place in the tree, and the
 * string helpers copy under a parent. Implemented in ../ralloc.c from
 * those call sites; this is not Mesa's ralloc. */
#ifndef NB_AIR_COMPAT_RALLOC_H
#define NB_AIR_COMPAT_RALLOC_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void *ralloc_size(const void *ctx, size_t size);
void *rzalloc_size(const void *ctx, size_t size);
void *reralloc_size(const void *ctx, void *ptr, size_t size);
void *rerzalloc_size(const void *ctx, void *ptr, size_t old_size, size_t new_size);
void ralloc_free(void *ptr);
char *ralloc_strdup(const void *ctx, const char *str);
char *ralloc_strndup(const void *ctx, const char *str, size_t n);
char *ralloc_asprintf(const void *ctx, const char *fmt, ...);

#ifdef __cplusplus
}
#endif

#define ralloc(ctx, type) ((type *)ralloc_size(ctx, sizeof(type)))
#define rzalloc(ctx, type) ((type *)rzalloc_size(ctx, sizeof(type)))
#define ralloc_array(ctx, type, count) \
   ((type *)ralloc_size(ctx, sizeof(type) * (count)))
#define rzalloc_array(ctx, type, count) \
   ((type *)rzalloc_size(ctx, sizeof(type) * (count)))
#define reralloc(ctx, ptr, type, count) \
   ((type *)reralloc_size(ctx, ptr, sizeof(type) * (count)))
#define rerzalloc(ctx, ptr, type, old_count, new_count) \
   ((type *)rerzalloc_size(ctx, ptr, sizeof(type) * (old_count), \
                           sizeof(type) * (new_count)))

#endif
