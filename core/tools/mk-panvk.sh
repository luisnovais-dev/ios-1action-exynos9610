#!/bin/bash
# libhakios.vk.dylib for the Mali-G72: Mesa's PanVk over HakiosMali, the Vulkan driver userland/build.sh METAL=vk opens
# (docs/troika/METAL.md). macOS with Xcode's iOS SDK; brew install meson ninja bison llvm glslang pkg-config; python3 (mako and pyyaml go into a private
# environment). Mesa is the one tools/mk-mesa.sh pins, fetched into xnu-deps/build/panvk, with tools/mesa/*.patch
# (the libdrm stand-in and the Darwin mappings) and tools/mesa/panvk/*.patch on top. Only compiled so far.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VERSION=$(sed -n 's/^VERSION=//p' "$ROOT/tools/mk-mesa.sh")
SHA256=$(sed -n 's/^SHA256=//p' "$ROOT/tools/mk-mesa.sh")
B=$ROOT/xnu-deps/build/panvk
export PATH=/opt/homebrew/opt/bison/bin:/opt/homebrew/opt/llvm/bin:$(echo "$PATH" | tr ':' '\n' | grep -v '/xnu-deps/host/bin$' | paste -sd: -)
SDK=${SDK:-$(/usr/bin/xcrun --sdk iphoneos --show-sdk-path)}
mkdir -p "$B/out"
cd "$B"
if [ ! -x venv/bin/python3 ]; then
	python3 -m venv venv
	venv/bin/pip -q install mako pyyaml packaging
fi
export PATH=$B/venv/bin:$PATH
PATCHES=$(cat "$ROOT"/tools/mesa/*.patch "$ROOT"/tools/mesa/panvk/*.patch | shasum -a 256 | cut -d' ' -f1)
if [ "$(cat mesa-$VERSION/.hakios-patches 2>/dev/null)" != "$PATCHES" ]; then
	TAR=$ROOT/xnu-deps/build/mesa/mesa-$VERSION.tar.xz
	[ -f "$TAR" ] || { mkdir -p "$(dirname "$TAR")"; curl -sL --fail -o "$TAR" https://archive.mesa3d.org/mesa-$VERSION.tar.xz; }
	echo "$SHA256  $TAR" | shasum -a 256 -c - >/dev/null
	rm -rf mesa-$VERSION build
	tar xJf "$TAR"
	for p in "$ROOT"/tools/mesa/*.patch "$ROOT"/tools/mesa/panvk/*.patch; do patch -s --no-backup-if-mismatch -d mesa-$VERSION -p1 < "$p"; done
	echo "$PATCHES" > mesa-$VERSION/.hakios-patches
fi
rm -rf mesa-$VERSION/src/hakios-drm mesa-$VERSION/src/compiler/air
cp -r "$ROOT/tools/mesa/hakios-drm" mesa-$VERSION/src/hakios-drm
cp -r "$ROOT/tools/mesa/air" mesa-$VERSION/src/compiler/air
cp "$ROOT"/tools/mesa/panvk/*.[ch] "$ROOT"/tools/mesa/panvk/*.inc mesa-$VERSION/src/hakios-drm/
echo '#include "hakios-native-map.inc"' >> mesa-$VERSION/src/hakios-drm/hakios.drm.c

clang="'/usr/bin/xcrun', '-sdk', 'iphoneos', 'clang'"
cat > cross.ini <<INI
[binaries]
c = [$clang, '-target', 'arm64-apple-ios16.0', '-isysroot', '$SDK']
cpp = ['/usr/bin/xcrun', '-sdk', 'iphoneos', 'clang++', '-target', 'arm64-apple-ios16.0', '-isysroot', '$SDK']
objc = [$clang, '-target', 'arm64-apple-ios16.0', '-isysroot', '$SDK']
ar = 'llvm-ar'
ranlib = 'llvm-ranlib'
strip = 'llvm-strip'
pkg-config = 'false'

[built-in options]
c_args = ['-include', '$B/mesa-$VERSION/src/hakios-drm/hakios-native-posix.h', '-DHAKIOS_NATIVE_SYNC']

[host_machine]
system = 'darwin'
subsystem = 'ios'
cpu_family = 'aarch64'
cpu = 'arm64'
endian = 'little'

[properties]
needs_exe_wrapper = true
INI
[ -f build/build.ninja ] || meson setup build mesa-$VERSION --cross-file cross.ini --wrap-mode=nofallback \
	--buildtype=release -Db_ndebug=true -Dplatforms= -Dgallium-drivers= -Dvulkan-drivers=panfrost -Dglx=disabled \
	-Degl=disabled -Dgbm=disabled -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dllvm=disabled -Dzstd=disabled \
	-Dxmlconfig=disabled -Dexpat=disabled -Dshader-cache=disabled -Dvalgrind=disabled -Dlibunwind=disabled \
	-Dglvnd=disabled -Dvideo-codecs= -Dtools= -Dbuild-tests=false > meson-setup.log
ninja -C build ${JOBS:+-j$JOBS} > ninja.log || { grep -m20 -B2 -A6 'error:\|FAILED' ninja.log; exit 1; }
# only the weak entry points may be left undefined: anything else of the driver's would be a hole
HOLES=$(/usr/bin/xcrun nm -m build/src/panfrost/vulkan/libvulkan_panfrost.dylib |
	grep '(undefined).*dynamically looked up' | grep -v ' weak .*_\(panvk\|vk\|wsi\)_' || true)
[ -z "$HOLES" ] || { echo "mk-panvk.sh: undefined symbols that are not weak entry points:" >&2; echo "$HOLES" >&2; exit 1; }
llvm-strip -x -o out/libhakios.vk.dylib build/src/panfrost/vulkan/libvulkan_panfrost.dylib
/usr/bin/xcrun install_name_tool -id /redwood/lib/libhakios.vk.dylib out/libhakios.vk.dylib
/usr/bin/codesign --force --sign - --timestamp=none out/libhakios.vk.dylib
echo "mk-panvk.sh: $B/out/libhakios.vk.dylib ($(stat -f %z out/libhakios.vk.dylib) bytes)"
