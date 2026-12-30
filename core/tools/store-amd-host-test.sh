#!/bin/sh
# Opt-in online host check of Store AMD (X-Apple-AMD*) provisioning: bag -> GSA -> ProfileKind::store
# -> amd-finish-provisioning -> finish -> otp/machine headers. Synthetic Mac identity, no account,
# no credential. Not a phone test.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
vendor="$root/userland/vendor/apple-auth"
userland="$root/userland"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
xcrun clang++ -std=c++20 -O1 -fobjc-arc -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$userland/src" \
	"$vendor/src/adi/core.cpp" $(find "$vendor/src/adi" -name '*.cpp' ! -name 'core.cpp' | sort) \
	"$userland/src/inject_anisette_crypto.cpp" "$here/store-amd-host-test.mm" \
	-framework Foundation -framework Security -o "$T/store-amd-host-test"
"$T/store-amd-host-test"
