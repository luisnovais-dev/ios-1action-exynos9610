#!/bin/bash
# A ramdisk for the first test of Metal's runtime on the phone's Vulkan: an existing ramdisk of the port (its programs
# run from rc.jobs once iOS's launchd is up) plus libhakios.vk.dylib (tools/mk-panvk.sh), libmetal2vulkan.dylib and
# m2v_test (tools/metal/mk-metal2vulkan.sh ios, with the Metal toolchain), and the Metal plug-in over them
# (../metal-wip/frontend/) in place of the ramdisk's HakiosMetal.bundle, which the system volume already links to; rc.jobs
# replaced by m2v_test and metal_test. Boot with metal=1: the device is shown to metal_test alone, never the window server.
#
#   tools/metal/test-ramdisk.sh IN.apfs OUTDIR      writes OUTDIR/root.apfs (the name matters to mkapfs.py)
#
# IN.apfs is a ramdisk made before (root-boot-gl.apfs); keep it and OUTDIR outside git: they are not ours to publish.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
[ $# = 2 ] || { echo "usage: $0 IN.apfs OUTDIR" >&2; exit 1; }
IN=$1; OUT=$2
VK=$ROOT/xnu-deps/build/panvk/out/libhakios.vk.dylib
M=$ROOT/xnu-deps/build/metal2vulkan/out/ios
TOOL=$ROOT/apfs-work/apfs-tool
[ -x "$TOOL" ] || "$ROOT/tools/apfs/build-tool.sh" >/dev/null
for f in "$IN" "$VK" "$M/libmetal2vulkan.dylib" "$M/m2v_test" "$M/m2v_test.metallib"; do
	[ -f "$f" ] || { echo "$0: no $f" >&2; exit 1; }
done
mkdir -p "$OUT"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# the plug-in Metal loads (what userland/build.sh METAL=vk builds, here with Xcode's compiler and the newer frontend)
SDK=${SDK:-$(/usr/bin/xcrun --sdk iphoneos --show-sdk-path)}
F=$ROOT/../metal-wip/frontend
ios() { /usr/bin/xcrun -sdk iphoneos "$@" -target arm64-apple-ios16.0 -isysroot "$SDK" -O1; }
ios clang -c -o "$T/shown.o" "$ROOT/userland/src/hakios_metal_shown.c"
for f in air_bitcode air_module air_layout; do
	ios clang -I"$ROOT/tools/mesa/air" -I"$ROOT/tools/metal/bridge/air-compat" -c -o "$T/$f.o" "$ROOT/tools/mesa/air/$f.c"
done
ios clang -I"$ROOT/tools/metal/bridge/air-compat" -c -o "$T/air_ralloc.o" "$ROOT/tools/metal/bridge/air-compat/ralloc.c"
ios clang++ -std=c++17 -fobjc-arc -Wno-deprecated-declarations -I"$ROOT/tools/metal" -I"$ROOT/tools/mesa/air" -I"$ROOT/tools/metal/bridge/air-compat" -I"$ROOT/userland/src/metalvk" -I"$F" \
	-bundle -framework Foundation -framework Metal -framework IOSurface -framework IOKit -framework CoreFoundation -lobjc \
	-o "$T/HakiosMetal" "$F/HakiosMetalVK.mm" "$F/NativeBridgeMetalFrontend.mm" "$T/air_bitcode.o" \
	"$T/air_module.o" "$T/air_layout.o" "$T/air_ralloc.o" \
	"$T/shown.o" "$M/libmetal2vulkan.dylib"
python3 "$ROOT/tools/metal/apfs-extract.py" "$TOOL" "$IN" "$T/tree" >/dev/null
install -m 0755 "$VK" "$M/libmetal2vulkan.dylib" "$T/tree/lib/"
install -m 0755 "$M/m2v_test" "$T/tree/bin/"
install -m 0644 "$M/m2v_test.metallib" "$T/tree/share/"
[ -d "$T/tree/lib/HakiosMetal.bundle" ] || { echo "$0: $IN has no HakiosMetal.bundle for the system to load" >&2; exit 1; }
install -m 0755 "$T/HakiosMetal" "$T/tree/lib/HakiosMetal.bundle/HakiosMetal"
: > "$T/tree/lib/HakiosMetal.bundle/HakiosMetal.clients"
cat > "$T/tree/etc/rc.jobs" <<'JOBS'
# Metal's runtime on PanVk (tools/metal/test-ramdisk.sh; docs/troika/METAL.md)
/redwood/bin/m2v_test /redwood/lib/libhakios.vk.dylib /tmp/m2v /redwood/share/m2v_test.metallib
/redwood/bin/rwtouch wait 25
/redwood/bin/metal_test
JOBS
python3 "$ROOT/tools/apfs/mkapfs.py" -z --plain fw -o "$OUT/root.apfs" redwood="$T/tree" | tail -1
ls -l "$OUT/root.apfs"
