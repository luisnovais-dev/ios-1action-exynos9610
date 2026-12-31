#!/bin/sh
# Host test of fpdec (core/userland/src/fpdec.cpp) and the vendored FairPlay engine
# (core/userland/vendor/iosstore-fairplay, MIT, iOSStore pin 9883225cbacb7af257477d009eaa2ef1dda2abba).
# Compiles fpdec + the engine with the host clang++ (no Unicorn, no CURL, no device) and runs the
# test with synthetic public vectors only. Nothing here touches a real credential or a phone.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
V=$(cd "$root/userland/vendor/iosstore-fairplay/app/src/main/cpp" && pwd)
CXX=${CXX:-clang++}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
echo "fairplay-fpdec-host-test: compilando fpdec + motor em $T" >&2
"$CXX" -std=c++20 -O1 -I"$V" -I"$root/userland/src" \
	-DIPA_TEST_DATA_DIR="\"$V/tests/data\"" -DIPA_REPO_ROOT='""' \
	-o "$T/fpdec" "$root/userland/src/fpdec.cpp" \
	"$V"/fairplay/*.cpp "$V"/fairplay/current/*.cpp "$V"/core/*.cpp -lz -lpthread
"$CXX" -std=c++20 -O1 -I"$V" \
	-DIPA_TEST_DATA_DIR="\"$V/tests/data\"" -DIPA_REPO_ROOT='""' \
	-o "$T/fpdec_test" "$here/fairplay-fpdec-host-test.cpp" "$V/tests/test_main.cpp" \
	"$V"/fairplay/*.cpp "$V"/fairplay/current/*.cpp "$V"/core/*.cpp -lz -lpthread
FPDEC_BIN="$T/fpdec" "$T/fpdec_test" fpdec_host | tee "$T/out" | tail -6
grep -q '0 failed' "$T/out"
