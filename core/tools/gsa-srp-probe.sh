#!/bin/sh
# Host diagnostic (not part of the test suite): compiles gsa-probe-adi.cpp against the vendored
# apple-auth ADI module and runs gsa-srp-probe.py, which does a GrandSlam SRP o=init for the made-up
# account test@example.com with a fresh host-provisioned anisette. Prints the GSA Status.
# Usage: sh core/tools/gsa-srp-probe.sh [email] [old|new|remote] [server]
#   GSA_PROBE_PASSWORD=<pw>   continue into o=complete on this host (the password is read from the
#                             environment, never printed or stored; the session prints as names only)
#   GSA_PROBE_POSTDATA=1      after a complete session: exercise gsas.../postData and lookup/v2
#   GSA_PROBE_MME=1           MobileMe delegate login on the host (v1 loginDelegates without NAC,
#                             v2 signin/v2/login reading the400 reason-code, get_account_settings)
#   GSA_PROBE_2FA=1           trusted-device code from stdin (or GSA_PROBE_2FA_CODE) + relogin
#   GSA_PROBE_BENC=raw        hash B exactly as the server sent it instead of minimal (fallback)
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
# fairplay-89: real SAP-200 X-Apple-ActionSignature for the auth/v1/native host probe (GSA_PROBE_NATIVE=1).
xcrun clang++ -std=c++20 -O1 -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$root/userland/src" \
	$(find "$vendor/src/adi" -name '*.cpp' | sort) \
	"$vendor/src/sap/session.cpp" "$root/userland/src/sap_certificate.cpp" \
	"$root/userland/src/inject_anisette_crypto.cpp" "$here/sap-sign-probe.cpp" \
	-framework Security -o "$dir/sap-sign-probe"
# fairplay-93: real Store AMD (X-Apple-AMD/-AMD-M) provisioning for the native-auth host probe.
xcrun clang++ -std=c++20 -O1 -fobjc-arc -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$root/userland/src" \
	"$vendor/src/adi/core.cpp" $(find "$vendor/src/adi" -name '*.cpp' ! -name 'core.cpp' | sort) \
	"$root/userland/src/inject_anisette_crypto.cpp" "$here/store-amd-probe.mm" \
	-framework Foundation -framework Security -o "$dir/store-amd-probe"
# fairplay-111: completes the SM/SP provisioning action from auth/v1/native (ADI store profile).
xcrun clang++ -std=c++20 -O1 -fobjc-arc -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$root/userland/src" \
	"$vendor/src/adi/core.cpp" $(find "$vendor/src/adi" -name '*.cpp' ! -name 'core.cpp' | sort) \
	"$vendor/src/store/core.cpp" \
	"$root/userland/src/inject_anisette_crypto.cpp" "$root/userland/src/sap_store_crypto.cpp" "$here/native-provision-probe.mm" \
	-framework Foundation -framework Security -o "$dir/native-provision-probe"
GSA_PROBE_HELPER="$dir/gsa-probe-adi" GSA_PROBE_SAP_SIGNER="$dir/sap-sign-probe" \
	GSA_PROBE_STORE_AMD_HELPER="$dir/store-amd-probe" GSA_PROBE_NATIVE_PROVISION_HELPER="$dir/native-provision-probe" GSA_PROBE_NATIVE_STATE_DIR="$state/native" GSA_PROBE_STATE="$state" \
	python3 "$here/gsa-srp-probe.py" "${2:-old}" "${1:-test@example.com}" "${3:-}"
