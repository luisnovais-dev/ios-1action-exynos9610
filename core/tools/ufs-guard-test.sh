#!/bin/sh
# Test xnu/files/bsd/sys/hakios.ufs_guard.h (which partitions may be written) on the computer.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir "$T/sys"
cp "$ROOT/xnu/files/bsd/sys/hakios.ufs_guard.h" "$T/sys/"
${CC:-cc} -Wall -Wextra -Werror -fsanitize=address,undefined -I "$T" "$ROOT/tools/ufs-guard-test.c" -o "$T/test"
"$T/test"
