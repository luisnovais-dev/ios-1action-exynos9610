#!/bin/sh
# Host test of the SAP-200 engine on the troika branch (offline; synthetic certificates generated
# here with openssl). Builds the vendored apple-auth src/sap/session.cpp + this fork's
# sap_certificate.cpp (no MbedTLS) and checks:
#   1. container parse, chain verification and Apple marker extension (negative cases too);
#   2. rsa_public() equals Python's pow(input, 65537, modulus);
#   3. SapSession(cert, macos, fixed entropy).request() is the 354-byte SAP-200 setup request.
# Not a phone test. The online handshake against Apple's public setup endpoint is a separate,
# opt-in script: core/tools/sap-online-host-test.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
vendor="$root/userland/vendor/apple-auth"
userland="$root/userland"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

cat > "$T/cfg.cnf" <<'EOF'
[ req ]
distinguished_name = dn
prompt = no
[ dn ]
CN = Hakios Synthetic SAP Test
[ v3_root ]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
[ v3_leaf ]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
1.2.840.113635.100.6.12.2 = DER:05:00
EOF
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$T/root.key" -out "$T/root.pem" \
	-subj "/CN=Hakios Synthetic SAP Root" -days 3650 -sha256 -config "$T/cfg.cnf" -extensions v3_root >/dev/null 2>&1
openssl req -new -newkey rsa:2048 -nodes -keyout "$T/leaf.key" -out "$T/leaf.csr" \
	-subj "/CN=Hakios Synthetic SAP Leaf" -config "$T/cfg.cnf" >/dev/null 2>&1
openssl x509 -req -in "$T/leaf.csr" -CA "$T/root.pem" -CAkey "$T/root.key" -set_serial 0x1122334455667788 \
	-out "$T/leaf.pem" -days 3650 -sha1 -extfile "$T/cfg.cnf" -extensions v3_leaf >/dev/null 2>&1
# A second leaf without Apple's marker, for the negative test.
cat > "$T/cfg_nomarker.cnf" <<'EOF'
[ req ]
distinguished_name = dn
prompt = no
[ dn ]
CN = Hakios Synthetic SAP No Marker
[ v3_leaf ]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
EOF
openssl req -new -newkey rsa:2048 -nodes -keyout "$T/nomarker.key" -out "$T/nomarker.csr" \
	-subj "/CN=Hakios Synthetic SAP No Marker" -config "$T/cfg_nomarker.cnf" >/dev/null 2>&1
openssl x509 -req -in "$T/nomarker.csr" -CA "$T/root.pem" -CAkey "$T/root.key" -set_serial 0x2233445566778899 \
	-out "$T/nomarker.pem" -days 3650 -sha1 -extfile "$T/cfg_nomarker.cnf" -extensions v3_leaf >/dev/null 2>&1
for n in root leaf nomarker; do openssl x509 -in "$T/$n.pem" -outform DER -out "$T/$n.der" 2>/dev/null; done
python3 - "$T" <<'PY'
import struct, sys
t = sys.argv[1]
root = open(t + '/root.der', 'rb').read()
leaf = open(t + '/leaf.der', 'rb').read()
nomarker = open(t + '/nomarker.der', 'rb').read()
def container(*certs):
    return bytes([1, len(certs)]) + b''.join(struct.pack('>I', len(c)) + c for c in certs)
open(t + '/chain.bin', 'wb').write(container(root, leaf))
open(t + '/nomarker.bin', 'wb').write(container(root, nomarker))
# tampered leaf: flip one byte in the signature at the very end of the DER
bad = bytearray(leaf); bad[-5] ^= 0x01
open(t + '/bad_sig.bin', 'wb').write(container(root, bytes(bad)))
PY

xcrun clang++ -std=c++20 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations \
	-I "$vendor/include" -I "$vendor/src" -I "$userland/src" \
	"$vendor/src/sap/session.cpp" "$userland/src/sap_certificate.cpp" \
	"$userland/src/inject_anisette_crypto.cpp" "$here/sap-engine-host-test.cpp" \
	$(find "$vendor/src/adi" -name '*.cpp' | sort) \
	-framework Security -o "$T/sap-engine-host-test"

MOD_REF=$(openssl x509 -in "$T/leaf.pem" -noout -modulus 2>/dev/null | sed 's/^Modulus=//' | tr 'A-F' 'a-f')
SER_REF=$(openssl x509 -in "$T/leaf.pem" -noout -serial 2>/dev/null | sed 's/^serial=//' | tr 'A-F' 'a-f')
python3 - "$T" "$MOD_REF" <<'PY'
import os, sys
t, mod = sys.argv[1], sys.argv[2]
# A 256-byte value below the modulus, and Python's reference for the raw RSA public operation.
import secrets
while True:
    x = secrets.token_bytes(256)
    if int.from_bytes(x, 'big') < int(mod, 16):
        break
open(t + '/rsa-in.bin', 'wb').write(x)
open(t + '/rsa-ref.txt', 'w').write('%064x' % pow(int.from_bytes(x, 'big'), 65537, int(mod, 16)))
PY

"$T/sap-engine-host-test" "$T/chain.bin" "$T/rsa-in.bin" --session > "$T/out.txt"
grep -q "^modulus=$MOD_REF$" "$T/out.txt" || { echo 'FAIL: modulus differs from the leaf certificate'; cat "$T/out.txt"; exit 1; }
grep -q "^identifier=$SER_REF$" "$T/out.txt" || { echo 'FAIL: identifier differs from the leaf serial'; cat "$T/out.txt"; exit 1; }
grep -q "^rsa=$(cat "$T/rsa-ref.txt")$" "$T/out.txt" || { echo 'FAIL: rsa_public differs from pow(x, 65537, n)'; cat "$T/out.txt"; exit 1; }
grep -q '^request_length=354$' "$T/out.txt" || { echo 'FAIL: SAP-200 request is not 354 bytes'; cat "$T/out.txt"; exit 1; }
grep -q '^request_prefix_ok=1$' "$T/out.txt" || { echo 'FAIL: request does not carry the 8-byte key id'; cat "$T/out.txt"; exit 1; }
grep -q '^ready_before_finish=0$' "$T/out.txt" || { echo 'FAIL: session ready before finish'; cat "$T/out.txt"; exit 1; }

if "$T/sap-engine-host-test" "$T/bad_sig.bin" > "$T/bad.txt" 2>&1; then
	echo 'FAIL: a tampered certificate signature was accepted'; cat "$T/bad.txt"; exit 1
fi
grep -q 'Invalid SAP certificate chain signature' "$T/bad.txt" || { echo 'FAIL: wrong error for a tampered chain'; cat "$T/bad.txt"; exit 1; }
if "$T/sap-engine-host-test" "$T/nomarker.bin" > "$T/nomarker.txt" 2>&1; then
	echo 'FAIL: a leaf without Apple marker was accepted'; cat "$T/nomarker.txt"; exit 1
fi
grep -q 'Apple marker extension' "$T/nomarker.txt" || { echo 'FAIL: wrong error for the missing marker'; cat "$T/nomarker.txt"; exit 1; }

echo "sap-engine-host-test: ok (chain+synthetic SAP cert verified, rsa_public matches pow(), 354-byte request, negative cases rejected)"
