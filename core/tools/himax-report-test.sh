#!/bin/sh
# Test drivers/input/hakios.himax_report.h on the computer.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir "$T/sys"
cp "$ROOT/xnu/files/bsd/sys/hakios.input.h" "$T/sys/"
${CC:-cc} -Wall -Wextra -Werror -fsanitize=address,undefined -I "$T" "$ROOT/tools/himax-report-test.c" -o "$T/test"
"$T/test"
