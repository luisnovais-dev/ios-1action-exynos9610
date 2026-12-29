#!/bin/sh
# Test of core/userland/src/inject_store.c with stand-in classes, on a Mac (Xcode's clang). Not a phone test.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
xcrun clang -Wall -Wextra -Werror -dynamiclib -framework CoreFoundation -lobjc \
	-o "$dir/store.dylib" "$here/../userland/src/inject_store.c"
xcrun clang -fobjc-arc -framework Foundation -o "$dir/appstored" "$here/inject-store-test.m"
cp "$dir/appstored" "$dir/AppStore"
cp "$dir/appstored" "$dir/other"
for p in appstored AppStore other; do
	DYLD_INSERT_LIBRARIES="$dir/store.dylib" "$dir/$p"
done
