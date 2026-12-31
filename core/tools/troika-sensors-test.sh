#!/bin/sh
# The troika sensors' conversions (drivers/input/hakios.troika_sensors.h, what hakios.troika_sensors.c publishes on
# /dev/hakios-sensors) on this machine: tools/troika_sensors_test.c built against it under the address and
# undefined-behaviour sanitizers, and run. The header is plain C.
# usage: tools/troika-sensors-test.sh
set -e
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all tools/troika_sensors_test.c -o "$tmp/troika_sensors_test" -lm
"$tmp/troika_sensors_test"
