#!/bin/sh
# Test drivers/core/hakios.troika_pm.c (what may be sent to the APM, what each troika_pm level reads) on the computer.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/pexpert" "$T/kern" "$T/libkern" "$T/mach" "$T/sys"
cat > "$T/pexpert/pexpert.h" <<'H'
#include <stdbool.h>
#include <stdint.h>
typedef uintptr_t vm_offset_t, vm_size_t;
#include <sys/cdefs.h>
#ifndef __printflike
#define __printflike(a, b) __attribute__((format(printf, a, b)))
#endif
#ifndef __unused
#define __unused __attribute__((unused))
#endif
bool PE_parse_boot_argn(const char *, void *, int);
#define NSEC_PER_SEC 1000000000u
#define NSEC_PER_MSEC 1000000u
#define THREAD_NULL 0
#define KERN_SUCCESS 0
typedef int kern_return_t, wait_result_t;
typedef void *thread_t;
typedef void (*thread_continue_t)(void *, wait_result_t);
void delay_for_interval(uint32_t, uint32_t);
uint64_t mach_absolute_time(void);
H
: > "$T/kern/clock.h"
: > "$T/kern/thread.h"
: > "$T/libkern/libkern.h"
: > "$T/mach/mach_types.h"
cp "$ROOT/xnu/files/bsd/sys/hakios.exynos_acpm.h" "$T/sys/"
${CC:-cc} -Wall -Werror -Wno-format -fsanitize=address,undefined -I "$T" -I "$ROOT/drivers/power" "$ROOT/tools/troika-pm-test.c" -o "$T/test"
"$T/test"
