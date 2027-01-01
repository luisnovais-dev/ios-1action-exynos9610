#!/bin/bash
# A boot image for one run on the Motorola One Action from RAM (fastboot boot; nothing is written): the 9610's boot shim
# (devices/a50/soc/shim) plus the payload, as an Android boot image of header v1, page 2048, with the DTB of YOUR stock
# boot.img in "second" and the command line the shim reads (mkxnuimg.py, UEFI_TARGET=troika). docs/troika/BOOT.md says
# what to run on the phone and what to expect.
#
#   devices/troika/mkimage.sh -b boot_stock.img [-o xnu-troika.img] [-k kernel] [-r ramdisk] [-s SECS] [boot-args...]
#
# The kernel is this phone's configuration (make troika_defconfig && make kernel). The image holds the stock ramdisk
# and device tree: it is yours, never to be published.
set -e
START=$PWD
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
OUT=$ROOT/xnu-troika.img K=$ROOT/hakios-kernel RD=$ROOT/userland/hello SECS=120 STOCK=
while getopts b:o:k:r:s: opt; do
	case $opt in
	b) STOCK=$OPTARG ;; o) OUT=$OPTARG ;; k) K=$OPTARG ;; r) RD=$OPTARG ;; s) SECS=$OPTARG ;;
	*) sed -n 2,11p "$0"; exit 2 ;;
	esac
done
shift $((OPTIND - 1))
abs() { case "$1" in /*) echo "$1" ;; *) echo "$START/$1" ;; esac; }
[ -n "$STOCK" ] || { echo "mkimage.sh: -b boot_stock.img (the phone's stock boot image) is needed" >&2; exit 2; }
STOCK=$(abs "$STOCK") OUT=$(abs "$OUT") K=$(abs "$K") RD=$(abs "$RD")
L=xnuloader/loader.efi
for f in "$STOCK" "$L" "$K" "$RD"; do
	[ -f "$f" ] || { echo "mkimage.sh: $f is missing (make kernel, make loader-open hello)" >&2; exit 1; }
done
make -s -C devices/a50/soc/shim
# the defconfig's boot-arguments (the temperatures and the 95 degree stop among them), with the ones given here over
# them by name: giving arguments never drops the defaults
grep -q '^CONFIG_DEVICE="troika"' .config 2>/dev/null || {
	echo "mkimage.sh: .config is not the troika's: make troika_defconfig first" >&2; exit 1; }
RUN="$*"
# one core asked for and no core named: the kernel stays on the loader's own core, as every one-core run so far did
# (the defconfig's bootcpu=4 would move it to an A73 under watch, which has not been tried with one core)
case " $RUN " in *" bootcpu="*) ;; *" cpus=1 "*) RUN="$RUN bootcpu=0" ;; esac
ARGS=$(python3 tools/hakios-config.py args --with "$RUN")
# every run: ARMv8.0 cores, the storage read only, the watchdog not armed unless the boot-arguments say
# wdt=expireSECONDS (the shim stopped the boot loader's; docs/troika/WATCHDOG.md), the panel's 55 Hz;
# PID 1 (userland/hello) stays 90 s so that the screen can be photographed
# ufs_native_ro=1 unless the boot-arguments given say otherwise (the kernel takes the first of a name, so it is not
# added beside them): docs/troika/UFS.md
case " $ARGS " in *" ufs_native_ro="*) ;; *) ARGS="ufs_native_ro=1 $ARGS" ;; esac
# the temperature guard in every run, also with boot-arguments given by hand (they replace the defconfig's): nothing here
# slows the clocks (docs/troika/TEMPERATURA.md). A tmu9610= or tmu_stop= given is kept.
for a in tmu9610=3 tmu_stop=85; do
	case " $ARGS " in *" ${a%%=*}="*) ;; *) ARGS="$a $ARGS" ;; esac
done
case " $ARGS " in *" hello_wait="*) ;; *) ARGS="hello_wait=90 $ARGS" ;; esac
# every test image returns to fastboot (AGENTS.md): added when absent, and another destination is refused
# here rather than discovered after a restart into the wrong slot
case " $ARGS " in
*" restart_to=fastboot "*) ;;
*" restart_to="*) echo "mkimage.sh: restart_to= must be fastboot in a test image" >&2; exit 1 ;;
*) ARGS="restart_to=fastboot $ARGS" ;;
esac
# the watchdog stays off unless asked for by name: a wdt= given here is kept, and no wdt=0 is put beside it
case " $ARGS " in *" wdt="*) ;; *) ARGS="wdt=0 $ARGS" ;; esac
ARGS="usb_gadget_soc=exynos9610 -v isa_floor=1 fb_hz=55 $ARGS"
# XNU keeps 1024 characters of command line (BOOT_LINE_LENGTH), after the loader's own (debug, rd, hakios_kver: about 90):
# what does not fit is cut off without a word, and the last arguments are the ones given here
CMDLINE="loader_return_after=$SECS epoch=$(date +%s) $ARGS"
[ ${#CMDLINE} -le 920 ] || { echo "mkimage.sh: the command line has ${#CMDLINE} characters, over 920: XNU would cut its end" >&2; exit 1; }
P=$(mktemp "${TMPDIR:-/tmp}/troika-payload.XXXXXX")
trap 'rm -f "$P"' EXIT
python3 xnuloader/mkpayload.py -o "$P" loader.efi="$L" kernel="$K" ramdisk="$RD" \
	--cmdline "$CMDLINE" >/dev/null
UEFI_TARGET=troika STOCK_BOOT="$STOCK" python3 mkxnuimg.py -p "$P" -o "$OUT"
echo "mkimage.sh: boot-args: $ARGS; the run returns after $SECS s"
echo "mkimage.sh: fastboot boot $OUT   (from RAM; do not flash it)"
