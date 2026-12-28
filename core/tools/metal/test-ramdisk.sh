#!/bin/bash
# A ramdisk for the first test of Metal's runtime on the phone's Vulkan: an existing ramdisk of the port (its programs
# run from rc.jobs once iOS's launchd is up) plus libhakios.vk.dylib (tools/mk-panvk.sh), libmetal2vulkan.dylib and
# m2v_test (tools/metal/mk-metal2vulkan.sh ios, with the Metal toolchain), with rc.jobs replaced by that test.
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
python3 "$ROOT/tools/metal/apfs-extract.py" "$TOOL" "$IN" "$T/tree" >/dev/null
install -m 0755 "$VK" "$M/libmetal2vulkan.dylib" "$T/tree/lib/"
install -m 0755 "$M/m2v_test" "$T/tree/bin/"
install -m 0644 "$M/m2v_test.metallib" "$T/tree/share/"
cat > "$T/tree/etc/rc.jobs" <<'JOBS'
# Metal's runtime on PanVk (tools/metal/test-ramdisk.sh; docs/troika/METAL.md)
/redwood/bin/m2v_test /redwood/lib/libhakios.vk.dylib /tmp/m2v /redwood/share/m2v_test.metallib
JOBS
python3 "$ROOT/tools/apfs/mkapfs.py" -z --plain fw -o "$OUT/root.apfs" redwood="$T/tree" | tail -1
ls -l "$OUT/root.apfs"
