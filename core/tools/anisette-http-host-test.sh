#!/bin/sh
# Regression test for the ARC lifetime bug in core/userland/src/inject_anisette.mm's
# request_plist() (see anisette-http-host-test.mm for what happened on the troika). Not a phone
# test and no network: an NSURLProtocol fails every request locally, and the test includes the
# real translation unit. Checks:
#   1. the same code under -fno-objc-arc crashes (AddressSanitizer report, non-zero exit);
#   2. under -fobjc-arc it throws the offline HttpError and exits 0;
#   3. build.sh's ANISETTE=1 block passes -fobjc-arc and the file still cross-compiles for
#      arm64-apple-ios16.5.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
vendor="$root/userland/vendor/apple-auth"
userland="$root/userland"
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
srcs=$(find "$vendor/src/adi" -name '*.cpp' | sort)   # only ADI: src/sap and src/store are not part of this test
build() {
	# $1 = -fno-objc-arc | -fobjc-arc, $2 = output
	xcrun clang++ "$1" -std=c++20 -g -fsanitize=address -Wno-deprecated-declarations \
		-I "$vendor/include" -I "$vendor/src" -I "$userland/src" \
		-framework Foundation -framework Security \
		$srcs "$userland/src/inject_anisette_crypto.cpp" "$here/anisette-http-host-test.mm" \
		-o "$2"
}
build -fno-objc-arc "$dir/mrc"
build -fobjc-arc "$dir/arc"

if ( "$dir/mrc" >"$dir/mrc.out" 2>&1 ) 2>/dev/null; then
	echo "FAIL: the MRC build was expected to crash reading the freed NSError; it did not"
	exit 1
fi
grep -q 'AddressSanitizer' "$dir/mrc.out" || {
	echo "FAIL: the MRC build failed without an AddressSanitizer report"
	sed -n '1,8p' "$dir/mrc.out"
	exit 1
}
"$dir/arc" >"$dir/arc.out" 2>&1 || {
	echo "FAIL: the ARC build exited non-zero"
	cat "$dir/arc.out"
	exit 1
}
grep -q '^HttpError: offline probe$' "$dir/arc.out" || {
	echo "FAIL: the ARC build did not throw the offline HttpError"
	cat "$dir/arc.out"
	exit 1
}

# build.sh's ANISETTE branch must keep -fobjc-arc on the dylib compile line.
if ! awk '/if \[ -n "\$ANISETTE" \]; then/{inblock=1} inblock{gsub(/\\$/,""); buf=buf $0 " "; if (/^[[:space:]]*fi[[:space:]]*$/) {print buf; exit}}' \
	"$userland/build.sh" | grep -qE '\$DYN [^;]*-fobjc-arc[^;]*-o obj/libhakios\.anisette\.dylib'; then
	echo "FAIL: core/userland/build.sh ANISETTE=1 does not compile libhakios.anisette.dylib with -fobjc-arc"
	exit 1
fi

# And the Objective-C++ source still compiles for the phone SDK with that flag.
sdk=$(xcrun --sdk iphoneos --show-sdk-path)
xcrun --sdk iphoneos clang++ -target arm64-apple-ios16.5 -isysroot "$sdk" -fobjc-arc -std=c++20 -O1 \
	-I "$vendor/include" -I "$vendor/src" -I "$userland/src" \
	-c "$userland/src/inject_anisette.mm" -o "$dir/inject_anisette.o"
echo "anisette-http-host-test: ok (MRC crashes on the freed NSError, ARC answers, build.sh has -fobjc-arc, arm64 compiles)"
