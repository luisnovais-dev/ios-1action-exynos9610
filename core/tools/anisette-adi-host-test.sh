#!/bin/sh
# Compiles and runs anisette-adi-host-test.cpp against the vendored ADI module
# (core/userland/vendor/apple-auth) and this fork's own CommonCrypto crypto shim
# (core/userland/src/inject_anisette_crypto.cpp), on the build machine (Xcode's clang; Darwin only,
# for CommonCrypto/Security). Not a phone test: see the .cpp's own comment for what "passing" means.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
vendor="$root/userland/vendor/apple-auth"
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
xcrun clang++ -std=c++20 -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$root/userland/src" \
	$(find "$vendor/src/adi" -name '*.cpp' | sort) \
	"$root/userland/src/inject_anisette_crypto.cpp" "$here/anisette-adi-host-test.cpp" \
	-framework Security -o "$dir/anisette-adi-host-test"
"$dir/anisette-adi-host-test"
