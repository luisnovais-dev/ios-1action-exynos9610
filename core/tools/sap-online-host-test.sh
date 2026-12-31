#!/bin/sh
# Opt-in online host test of the SAP-200 engine (apple-auth src/sap/session.cpp + this fork's
# sap_certificate.cpp): real public certificate from s.mzstatic.com, real setup POST to
# fpinit.itunes.apple.com/v1/signSapSetup/legacy with random entropy, then sign a synthetic body.
# It sends only public protocol traffic with no account/credential/device identity. Not a phone test.
# The offline synthetic test is core/tools/sap-engine-host-test.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
vendor="$root/userland/vendor/apple-auth"
userland="$root/userland"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
xcrun clang++ -std=c++20 -O1 -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$userland/src" \
	"$vendor/src/sap/session.cpp" "$userland/src/sap_certificate.cpp" \
	"$userland/src/inject_anisette_crypto.cpp" "$here/sap-online-host-test.cpp" \
	$(find "$vendor/src/adi" -name '*.cpp' | sort) \
	-framework Security -o "$T/sap-online-host-test"
"$T/sap-online-host-test"
