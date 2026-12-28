#!/bin/sh
# Test drivers/power/hakios.s2mu106_conv.h on the computer.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir "$T/sys"
cp "$ROOT/xnu/files/bsd/sys/hakios.input.h" "$T/sys/"
${CC:-cc} -Wall -Wextra -Werror -fsanitize=address,undefined -DKERNEL -Wno-unused-parameter '-D__printflike(a,b)=' -include stdbool.h -include sys/types.h -I "$T" "$ROOT/tools/s2mu106-conv-test.c" -o "$T/test"
"$T/test"
