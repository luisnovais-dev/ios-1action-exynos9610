#!/bin/sh
# Opt-in online host test of core/userland/src/sapd.mm: builds the daemon for the host, starts it on
# 127.0.0.1:18099, and drives its HTTP contract with core/tools/fpdec-probe.c. The POST /sign goes
# through a real SAP-200 setup against Apple's public endpoints (no account/credential/device
# identity; random SapEntropy per run). Not a phone test; offline engine proof is
# core/tools/sap-engine-host-test.sh and core/tools/inject-mescal-test.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
vendor="$root/userland/vendor/apple-auth"
userland="$root/userland"
T=$(mktemp -d)
SP=
cleanup() { if [ -n "$SP" ]; then kill "$SP" 2>/dev/null || true; fi; rm -rf "$T"; }
trap cleanup EXIT
xcrun clang++ -std=c++20 -O1 -fobjc-arc -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$userland/src" \
	"$vendor/src/sap/session.cpp" "$vendor/src/store/core.cpp" "$userland/src/sap_certificate.cpp" \
	"$userland/src/sap_store_crypto.cpp" "$userland/src/inject_anisette_crypto.cpp" "$userland/src/sapd.mm" \
	$(find "$vendor/src/adi" -name '*.cpp' | sort) \
	-framework Foundation -framework Security -o "$T/sapd"
xcrun clang -O1 -Wall -Wextra -o "$T/fpdec-probe" "$here/fpdec-probe.c"
"$T/sapd" --port 18099 > "$T/sapd.log" 2>&1 &
SP=$!
sleep 0.8
P="$T/fpdec-probe"
get() { "$P" GET "$1" --port 18099; }
get /health > "$T/health1.txt"
grep -q '"sap_ready":false,"hits":0' "$T/health1.txt" || { echo 'FAIL: initial health'; cat "$T/health1.txt"; exit 1; }
if get /readyz > "$T/readyz1.txt"; then echo 'FAIL: readyz before sign should be 503'; exit 1; fi
grep -q '^warming$' "$T/readyz1.txt" || { echo 'FAIL: readyz body'; cat "$T/readyz1.txt"; exit 1; }
get /sign > "$T/sign405.txt"
grep -q '405 Method Not Allowed' "$T/sign405.txt" || { echo 'FAIL: GET /sign status'; cat "$T/sign405.txt"; exit 1; }
get /nope > "$T/nope.txt"
grep -q '404 Not Found' "$T/nope.txt" || { echo 'FAIL: /nope status'; cat "$T/nope.txt"; exit 1; }
get /identity > "$T/id.txt"
grep -q '404 Not Found' "$T/id.txt" || { echo 'FAIL: /identity status'; cat "$T/id.txt"; exit 1; }
printf 'hello sapd body\n' > "$T/body.bin"
"$P" POST /sign "$T/body.bin" --port 18099 --out "$T/sig.bin" > "$T/sign.txt"
grep -q 'POST /sign -> ' "$T/sign.txt" || { echo 'FAIL: POST /sign output'; cat "$T/sign.txt"; exit 1; }
[ "$(wc -c < "$T/sig.bin" | tr -d ' ')" = 501 ] || { echo 'FAIL: signature is not 501 bytes'; wc -c "$T/sig.bin"; exit 1; }
python3 - "$T/sig.bin" <<'PY'
import sys
s = open(sys.argv[1], 'rb').read()
blob = int.from_bytes(s[33:37], 'big')
ok = len(s) == 37 + blob and s[0] == 2 and blob in (448, 464)
print('sig', len(s), 'blob', blob, 'framing_ok', ok)
raise SystemExit(0 if ok else 1)
PY
get /health > "$T/health2.txt"
grep -q '"sap_ready":true,"hits":1' "$T/health2.txt" || { echo 'FAIL: health after sign'; cat "$T/health2.txt"; exit 1; }
get /readyz > "$T/readyz2.txt"
grep -q '^ok$' "$T/readyz2.txt" || { echo 'FAIL: readyz after sign'; cat "$T/readyz2.txt"; exit 1; }
# KBSYNC: 212 bytes, deterministic JSON + raw form; synthetic dsid/hardware only
"$P" GET '/kbsync?dsid=12345&guid=001122334455' --port 18099 > "$T/kbsync.txt"
grep -q '"ok":true,"bytes":212' "$T/kbsync.txt" || { echo 'FAIL: /kbsync JSON'; cat "$T/kbsync.txt"; exit 1; }
python3 - "$T/kbsync.txt" "$T/kbsync2.txt" "$T/kbsync.bin" <<'PY'
import base64, json, sys
def load(path):
    return json.loads([l for l in open(path) if l.startswith('{')][0])
d = load(sys.argv[1])
k = base64.b64decode(d['kbsync'])
assert d['bytes'] == 212 and len(k) == 212 and d['dsid'] == '12345' and d['guid'] == '001122334455', d
PY
"$P" GET '/kbsync.bin?dsid=12345&guid=001122334455' --port 18099 --out "$T/kbsync.bin" > "$T/kbsync-bin.txt"
[ "$(wc -c < "$T/kbsync.bin" | tr -d ' ')" = 212 ] || { echo 'FAIL: /kbsync.bin is not 212 bytes'; exit 1; }
"$P" GET '/kbsync?dsid=12345&guid=001122334455' --port 18099 > "$T/kbsync2.txt"
python3 - "$T/kbsync.txt" "$T/kbsync2.txt" "$T/kbsync.bin" <<'PY'
import base64, json, sys
def load(path):
    return json.loads([l for l in open(path) if l.startswith('{')][0])
j1 = load(sys.argv[1]); j2 = load(sys.argv[2]); b = open(sys.argv[3], 'rb').read()
# Every call has fresh CSPRNG entropy (apple-auth's entropy default), so two calls differ;
# each response must still be a well-formed 212-byte packet.
assert len(base64.b64decode(j1['kbsync'])) == 212 and len(base64.b64decode(j2['kbsync'])) == 212
assert len(b) == 212 and j1['kbsync'] != j2['kbsync']
PY
"$P" GET '/kbsync?dsid=0&guid=001122334455' --port 18099 > "$T/kbsync-bad.txt"
grep -q '400 Bad Request' "$T/kbsync-bad.txt" || { echo 'FAIL: dsid=0 status'; cat "$T/kbsync-bad.txt"; exit 1; }
"$P" POST /sap-reset --port 18099 > "$T/reset.txt"
grep -q '{"ok":true}' "$T/reset.txt" || { echo 'FAIL: sap-reset'; cat "$T/reset.txt"; exit 1; }
if get /readyz > "$T/readyz3.txt"; then echo 'FAIL: readyz after reset should be 503'; exit 1; fi
cat "$T/sapd.log"
echo "sapd-host-test: ok (health/readyz/sign 501 B/kbsync 212 B/reset/404/405; online SAP setup)"
