#!/bin/sh
# Decrypts a FairPlay-protected IPA on the build machine, with the maintainer's own enrollment
# (docs/troika/FAIRPLAY-APPSTORE.md, "Exceção de escopo: autorização do M1 do mantenedor"), so the
# ad-hoc installer never has to: inject_app.c's own check already refuses what reaches it still
# encrypted ("N binaries are still encrypted (App Store): decrypt the IPA first", src/ipainstall.m).
# This is the "decrypt the IPA first" step, done once per IPA, before unpack-ipa.py.
#
# Needs DrWhax/unfairplay (Apache-2.0/MIT, not vendored here: this script only calls the binary,
# the way this fork calls `ldid` or `7z`) built and on PATH, or UNFAIRPLAY= pointing at it, and an
# enrollment.snapshot already exported on the owner's own Mac
# (tools/ios-hyper/appleid/export_appleid_creds_mac.sh, from
# https://github.com/melvincarroz/ios-hyper -- read for this fact, not copied; see the same section
# of FAIRPLAY-APPSTORE.md). The snapshot is private material bound to one Apple ID: never pass one
# that is not the installing account's own, and never commit it -- this script does not copy it
# anywhere outside its one `unfairplay` call.
#
# usage: fairplay-decrypt.sh --enrollment enrollment.snapshot IN.ipa OUT.ipa
set -eu
UNFAIRPLAY=${UNFAIRPLAY:-unfairplay}
ENROLLMENT=""

while [ $# -gt 0 ]; do
	case "$1" in
	--enrollment) ENROLLMENT=$2; shift 2 ;;
	--) shift; break ;;
	-*) echo "fairplay-decrypt.sh: unknown option: $1" >&2; exit 2 ;;
	*) break ;;
	esac
done
IN=${1:?"usage: fairplay-decrypt.sh --enrollment FILE IN.ipa OUT.ipa"}
OUT=${2:?"usage: fairplay-decrypt.sh --enrollment FILE IN.ipa OUT.ipa"}
[ -n "$ENROLLMENT" ] || { echo "fairplay-decrypt.sh: --enrollment is required" >&2; exit 2; }
[ -f "$ENROLLMENT" ] || { echo "fairplay-decrypt.sh: $ENROLLMENT: not found" >&2; exit 1; }
command -v "$UNFAIRPLAY" >/dev/null 2>&1 || {
	echo "fairplay-decrypt.sh: $UNFAIRPLAY not found; build it from https://github.com/DrWhax/unfairplay" \
	    "(go build -o unfairplay ./cmd/unfairplay) and set UNFAIRPLAY=/path/to/it" >&2
	exit 1
}

echo "fairplay-decrypt.sh: setting up a reusable model from the snapshot and this IPA" >&2
"$UNFAIRPLAY" setup --enrollment "$ENROLLMENT" --ipa "$IN"
echo "fairplay-decrypt.sh: decrypting" >&2
"$UNFAIRPLAY" decrypt --input "$IN" --output "$OUT"
echo "fairplay-decrypt.sh: $OUT ready for userland/unpack-ipa.py (or the on-device installer)" >&2
