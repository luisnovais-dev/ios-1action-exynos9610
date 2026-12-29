#!/usr/bin/env bash
# Testa o instalador com imagens inventadas e adb/fastboot de mentira. Nenhum aparelho é tocado.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/troika-test.XXXXXX")
trap 'rm -rf "$T"' EXIT
export FAKE=$T/device
mkdir -p "$T/bin" "$FAKE/by-name" "$FAKE/sys" "$T/files/boot" "$T/files/twrp" "$T/files/partitions" "$T/in/data"
for n in adb fastboot; do cp "$HERE/fake-device.py" "$T/bin/$n"; chmod +x "$T/bin/$n"; done
# caminhos absolutos: o adb/fastboot de verdade nunca são chamados
export ADB=$T/bin/adb FASTBOOT=$T/bin/fastboot

python3 -I - "$T" <<'EOF'
import gzip, hashlib, os, struct, sys
t = sys.argv[1]
def write(p, data):
    with open(os.path.join(t, p), "wb") as f:
        f.write(data)
def boot(extra=b"troika: the boot loader's layout", args=b"-v", header=b"scion.kick=0", dtb=b"\xd0\x0d\xfe\xed"):
    def entry(name, data):
        return struct.pack("<16sII", name, len(data), 0) + data + b"\0" * (-len(data) % 16)
    body = entry(b"loader.efi", b"loader") + entry(b"cmdline", args + b"\0") + b"\0" * 24
    kernel = (b"shim" + extra).ljust(64, b"\0") + b"XNUP" + struct.pack("<I", len(body)) + body
    head = b"ANDROID!" + struct.pack("<9I", len(kernel), 0, 0, 0, 2048, 0, 0, 2048, 1)
    head = (head.ljust(64, b"\0") + header).ljust(2048, b"\0")
    return head + kernel.ljust(2048, b"\0") + dtb.ljust(2048, b"\0")
write("in/nodtb.img", boot(dtb=b"nada"))
write("in/kick.img", boot(header=b""))
write("in/torch.img", boot(args=b"-v torch=1"))
write("in/write.img", boot(args=b"ufs_native=4 ufs_native_write=userdata"))
write("in/xnu.img", boot())
write("in/a50.img", boot(b"the A50's known layout"))
write("in/system.apfs", os.urandom(8 * 4096))
blocks, head, seek = 262144, os.urandom(4 * 4096), 262143
with gzip.open(f"{t}/in/data/userdata-head.img.gz", "wb") as f:
    f.write(head)
write("in/data/userdata-tail.img", os.urandom(4096))
write("in/data/userdata.txt", (f"USERDATA: {blocks} blocks of 4096 (x bytes)\n"
      f"head: blocks 0..3 from userdata-head.img.gz (16384 bytes), sha256 {hashlib.sha256(head).hexdigest()}\n"
      f"tail: blocks {seek}..{seek} from userdata-tail.img (seek={seek})\n").encode())
def sums(folder, names):
    out = []
    for n in names:
        data = os.urandom(4096)
        write(f"{folder}/{n}", data)
        out.append(f"{hashlib.sha256(data).hexdigest()}  {n}\n")
    write(f"{folder}/SHA256SUMS", "".join(out).encode())
sums("files", ["boot/boot_stock.img", "boot/vbmeta_stock.img", "boot/boot_b_twrp.img",
               "boot/boot_b_twrp_magisk.img", "twrp/twrp-3.7.0_9-0-troika.img"])
sums("files/partitions", ["efs.img", "persist.img", "persist2.img", "boot_a.img", "boot_b.img"])
write("device/lun0", os.urandom(8192))
write("device/mounts", b"rootfs / rootfs rw 0 0\n")
for n, size in (("boot_b", 64 << 20), ("system_b", 3072 << 20), ("userdata", 1 << 30), ("vbmeta_b", 65536)):
    with open(f"{t}/device/by-name/{n}", "wb") as f:
        f.truncate(size)
EOF

S=$HERE/../troika-install.sh
opts=(-m "$T/in/troika-build.conf" --files "$T/files" --state "$T/state")
ok=0
pass() { ok=$((ok + 1)); echo "ok   $1"; }
fail() { echo "FALHOU: $1"; cat "$T/out"; exit 1; }
# t NOME RESPOSTA comando...: deve dar certo / tf: deve falhar
t() { local n=$1 a=$2; shift 2; printf '%s\n' "$a" | bash "$S" "${opts[@]}" "$@" >"$T/out" 2>&1 && pass "$n" || fail "$n"; }
tf() { local n=$1 a=$2; shift 2; if printf '%s\n' "$a" | bash "$S" "${opts[@]}" "$@" >"$T/out" 2>&1; then fail "$n"; else pass "$n"; fi; }
nolog() { [ ! -s "$FAKE/log" ] && pass "$1" || { cat "$FAKE/log"; fail "$1"; }; }

for bad in nodtb kick torch; do tf "recusa imagem: $bad" '' manifest "$T/in/$bad.img"; done
t "manifesto de imagem que grava no disco" '' manifest "$T/in/write.img"
tf "ramboot que grava no disco é recusado" '' ramboot
t "ramboot com --allow-disk-write" '' --allow-disk-write ramboot
tf "recusa imagem do A50" '' manifest "$T/in/a50.img"
t "cria manifesto" '' manifest "$T/in/xnu.img" "$T/in/system.apfs" "$T/in/data"
for c in check twrp check-twrp ramboot confirm-ramboot system userdata boot "restore-boot stock"; do
	t "simulação: $c" '' $c
done
nolog "simulação não toca no aparelho"

tf "system antes do ramboot" 'APAGAR system_b' --execute system
tf "boot antes do ramboot" 'GRAVAR boot_b' --execute boot
FAKE_PRODUCT=a50 tf "outro aparelho" '' --execute check
t "check" '' --execute check
t "check-twrp" '' --execute check-twrp
t "ramboot" '' --execute ramboot
grep -qx 'fastboot boot xnu.img' "$FAKE/log" && pass "ramboot só pela RAM" || fail "ramboot"
tf "confirmação errada" 'sim' --execute confirm-ramboot
t "confirm-ramboot" 'INICIOU' --execute confirm-ramboot
: > "$FAKE/log"
tf "frase errada não grava" 'sim' --execute system
nolog "nada gravado sem a frase"
echo "x $(printf '%s' /dev/block/sda12)" >/dev/null
# pedaços pequenos: o sistema e o userdata passam por vários
TROIKA_CHUNK=12288 t "system" 'APAGAR system_b' --execute system
cmp -s <(head -c 32768 "$FAKE/by-name/system_b") "$T/in/system.apfs" && pass "system_b confere" || fail "conteúdo system"
TROIKA_CHUNK=12288 t "userdata" 'APAGAR userdata' --execute userdata
grep -q '16384 de 16384' "$T/out" && pass "userdata em vários pedaços" || fail "pedaços"
cmp -s <(dd if="$FAKE/by-name/userdata" bs=4096 count=4 2>/dev/null) <(gzip -dc "$T/in/data/userdata-head.img.gz") && pass "cabeça no lugar" || fail "cabeça"
cmp -s <(dd if="$FAKE/by-name/userdata" bs=4096 skip=262143 2>/dev/null) "$T/in/data/userdata-tail.img" && pass "cauda no lugar" || fail "cauda"
t "userdata por fastboot" 'APAGAR userdata' --execute userdata-fastboot
grep -qx 'fastboot flash userdata userdata.simg' "$FAKE/log" && pass "flash só de userdata" || fail "flash"
python3 -I "$HERE/../lib.py" sparse "$T/in/data/userdata-head.img.gz" "$T/in/data/userdata-tail.img" 262144 262143 "$T/u.simg"
python3 -I - "$T" <<'PY' && pass "sparse reconstrói cabeça e cauda" || fail "sparse"
import gzip, struct, sys
t = sys.argv[1]
d = open(t + "/u.simg", "rb").read()
at, block, got = 28, 0, {}
for _ in range(struct.unpack_from("<I", d, 20)[0]):
    kind, _, n, size = struct.unpack_from("<HHII", d, at)
    body = d[at + 12:at + size]
    for i in range(n if kind != 0xCAC3 else 0):
        got[block + i] = body[i * 4096:(i + 1) * 4096] if kind == 0xCAC1 else body * 1024
    block, at = block + n, at + size
head = gzip.open(t + "/in/data/userdata-head.img.gz").read()
want = {i: head[i * 4096:(i + 1) * 4096] for i in range(4)}
want[262143] = open(t + "/in/data/userdata-tail.img", "rb").read()
assert got == want and block == 262144
PY
t "boot" 'GRAVAR boot_b' --execute boot
cmp -s <(head -c "$(wc -c < "$T/in/xnu.img")" "$FAKE/by-name/boot_b") "$T/in/xnu.img" && pass "boot_b confere" || fail "conteúdo boot"
ls "$T"/state/boot_b_before_*.img >/dev/null && pass "cópia do boot anterior" || fail "sem cópia"
t "restore-boot" 'GRAVAR boot_b' --execute restore-boot twrp-magisk
FAKE_TRUNCATE=1 tf "pedaço truncado no envio é erro" 'APAGAR system_b' --execute system
FAKE_CORRUPT=1 tf "releitura diferente é erro" 'APAGAR system_b' --execute system
tf "slot inválido" '' --slot c check
grep -vE '^(adb dd (boot_b|system_b|userdata)|fastboot boot |fastboot flash userdata )' "$FAKE/log" && fail "gravou algo fora da lista" || pass "só boot_b, system_b e userdata"
t "manifesto sem sistema" '' manifest "$T/in/xnu.img" "$T/in/data"
t "userdata sem imagem de sistema" 'APAGAR userdata' --execute userdata
tf "system sem imagem no manifesto" 'APAGAR system_b' --execute system
t "manifesto completo de novo" '' manifest "$T/in/xnu.img" "$T/in/system.apfs" "$T/in/data"
printf x >> "$T/in/system.apfs"
tf "hash do sistema alterado" '' system
printf x >> "$T/files/partitions/efs.img"
tf "backup alterado trava" '' ramboot

# restauração de fábrica: só as partições permitidas, mesmo que o flashfile peça outras
mkdir "$T/fab"
python3 -I - "$T/fab" <<'EOF'
import hashlib, sys
d = sys.argv[1]
steps = []
for p in ("pit", "bootloader_a", "modem_a", "vbmeta_a", "dtbo_a", "boot_a", "system_a", "system_b", "vendor_a"):
    data = p.encode()
    open(f"{d}/{p}.img", "wb").write(data)
    steps.append(f'<step MD5="{hashlib.md5(data).hexdigest()}" filename="{p}.img" operation="flash" partition="{p}"/>')
open(f"{d}/flashfile.xml", "w").write("<flashing><steps>" + "".join(steps) + "</steps></flashing>")
EOF
: > "$FAKE/log"
t "restore-factory" 'RESTAURAR FABRICA' --execute restore-factory "$T/fab"
grep -qE 'pit|bootloader|modem' "$FAKE/log" && fail "tocou em partição proibida" || pass "fábrica sem pit/bootloader/modem"
printf x >> "$T/fab/system_a.img"
: > "$FAKE/log"
tf "MD5 errado trava" 'RESTAURAR FABRICA' --execute restore-factory "$T/fab"
nolog "nada gravado com MD5 errado"
echo "$ok verificações passaram"
