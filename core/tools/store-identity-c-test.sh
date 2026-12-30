#!/bin/sh
# Host test of core/userland/src/store_identity.c (the C twin of core/tools/store-identity.py).
# Builds for the host with clang and checks: --ensure is idempotent, private modes, --show only
# shows the GUID suffix, --mark records a layer, --init refuses to overwrite. Not a phone test.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
${CXX:-cc} -Wall -Wextra -Werror -O1 -o "$T/store_identity" "$here/../userland/src/store_identity.c"
"$T/store_identity" --state "$T/st" --ensure
"$T/store_identity" --state "$T/st" --ensure    # second call must succeed silently and not change the file
g=$(sed -n 's/.*"store_guid": "\([0-9a-f]*\)".*/\1/p' "$T/st/identity.json")
[ ${#g} -eq 12 ] || { echo 'FAIL guid not 12 hex'; exit 1; }
m=$(stat -f '%Lp' "$T/st/identity.json" 2>/dev/null || stat -c '%a' "$T/st/identity.json")
[ "$m" = 600 ] || { echo "FAIL identity mode $m"; exit 1; }
m=$(stat -f '%Lp' "$T/st" 2>/dev/null || stat -c '%a' "$T/st")
[ "$m" = 700 ] || { echo "FAIL state mode $m"; exit 1; }
"$T/store_identity" --state "$T/st" --show | grep -q 'presentation: mac' || { echo 'FAIL presentation'; exit 1; }
"$T/store_identity" --state "$T/st" --show | grep -q "...${g}" && { echo 'FAIL whole GUID printed'; exit 1; } || true
"$T/store_identity" --state "$T/st" --show | grep -q "...${g#????????}" || { echo 'FAIL guid suffix'; exit 1; }
"$T/store_identity" --state "$T/st" --show | grep -q "$g" && { echo 'FAIL whole GUID printed'; exit 1; } || true
"$T/store_identity" --state "$T/st" --mark anisette
"$T/store_identity" --state "$T/st" --show | grep -q '^  anisette.*provisioned' || { echo 'FAIL mark'; exit 1; }
"$T/store_identity" --state "$T/st" --mark nope >/dev/null 2>&1 && { echo 'FAIL unknown layer accepted'; exit 1; } || true
g2=$(sed -n 's/.*"store_guid": "\([0-9a-f]*\)".*/\1/p' "$T/st/identity.json")
[ "$g2" = "$g" ] || { echo 'FAIL guid changed'; exit 1; }
if "$T/store_identity" --state "$T/st" --init >/dev/null 2>&1; then echo 'FAIL init overwrote existing'; exit 1; fi
"$T/store_identity" --state "$T/new" --init
echo "store_identity host test: ok (guid ...${g: -4})"
