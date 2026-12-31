#!/bin/sh
# Host diagnostic (not part of the test suite): compiles gsa-probe-adi.cpp against the vendored
# apple-auth ADI module and runs gsa-srp-probe.py, which does a GrandSlam SRP o=init for the made-up
# account test@example.com with a fresh host-provisioned anisette. Prints the GSA Status.
# Usage: sh core/tools/gsa-srp-probe.sh [email] [old|new]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
vendor="$root/userland/vendor/apple-auth"
dir=$(mktemp -d)
state=$(mktemp -d)
trap 'rm -rf "$dir" "$state"' EXIT
xcrun clang++ -std=c++20 -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$root/userland/src" \
	$(find "$vendor/src/adi" -name '*.cpp' | sort) \
	"$root/userland/src/inject_anisette_crypto.cpp" "$here/gsa-probe-adi.cpp" \
	-framework Security -lcurl -o "$dir/gsa-probe-adi"
GSA_PROBE_HELPER="$dir/gsa-probe-adi" GSA_PROBE_STATE="$state" \
	python3 "$here/gsa-srp-probe.py" "${2:-old}" "${1:-test@example.com}" "${3:-}"
