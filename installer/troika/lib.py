#!/usr/bin/env python3
"""Cálculos locais do instalador do troika (hashes, cabeçalho de boot, manifesto, pacote de fábrica).

Nunca fala com o aparelho. Chamado por troika-install.sh com `python3 -I`.
"""
import gzip
import hashlib
import os
import re
import struct
import sys
import xml.etree.ElementTree as ET

BOOT_BYTES = 64 * 1024 * 1024          # boot_a/boot_b
SYSTEM_BYTES = 3072 * 1024 * 1024      # system_a/system_b

# Texto que o shim (core/devices/a50/soc/shim/shim.c) só tem desde que conhece o troika: sem ele, o shim trata o
# aparelho como A50 (desenha em 0xCA000000).
TROIKA_MARK = b"troika: the boot loader's layout"

# Partições que o pacote de fábrica pode regravar na restauração. Todo o resto do flashfile.xml é ignorado.
RESTORE_ALLOWED = ("vbmeta_a", "dtbo_a", "boot_a", "system_a", "system_b", "vendor_a")

# Espaço entre os endereços de carga do kernel (0x80080000) e do ramdisk (0x84000000): shim + payload têm de caber.
# Análise estática, A VERIFICAR no aparelho.
KERNEL_BYTES = 0x84000000 - 0x80080000

# Drivers do A50 que no troika acionam pinos de outra coisa ou chips que não existem (torch: gpa1-3, reset do
# toque; vib: gpa2-1, IRQ do S2MU106).
A50_DRIVER_ARGS = ("torch", "vib", "melfas", "sm5713", "ea8076", "tfa9872", "rt5665", "campwr")

MANIFEST_KEYS = ("TARGET", "BOOT_IMG", "BOOT_SHA256")
SYSTEM_KEYS = ("SYSTEM_IMG", "SYSTEM_SHA256")
USERDATA_KEYS = ("USERDATA_BLOCKS", "USERDATA_HEAD", "USERDATA_HEAD_SHA256",
                 "USERDATA_TAIL", "USERDATA_TAIL_SHA256", "USERDATA_TAIL_SEEK")
FULL_KEYS = SYSTEM_KEYS + USERDATA_KEYS


def die(msg):
    sys.exit(f"erro: {msg}")


def digest(path, kind="sha256", opener=open):
    h = hashlib.new(kind)
    size = 0
    with opener(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
            size += len(block)
    return h.hexdigest(), size


def payload_args(blob):
    """Os argumentos do kernel: a entrada 'cmdline' do payload XNUP (core/xnuloader/mkpayload.py)."""
    at = blob.find(b"XNUP")
    while at >= 0:
        pos, names, cmdline = at + 8, [], ""
        while pos + 24 <= len(blob):
            name, size = struct.unpack("<16sI", blob[pos:pos + 20])
            name = name.rstrip(b"\0")
            if not name or pos + 24 + size > len(blob):
                break
            names.append(name)
            if name == b"cmdline":
                cmdline = blob[pos + 24:pos + 24 + size].rstrip(b"\0").decode("utf-8", "replace")
            pos += 24 + (size + 15) // 16 * 16
        if b"loader.efi" in names:
            return cmdline.split()
        at = blob.find(b"XNUP", at + 1)
    die("a imagem não tem o payload XNUP com loader.efi: não é uma imagem do port")


def check_boot(path, disk_write=False):
    size = os.path.getsize(path)
    if size > BOOT_BYTES:
        die(f"{path}: {size} bytes não cabem em boot (64 MiB)")
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"ANDROID!" or len(data) < 1660:
        die(f"{path}: não é uma imagem de boot Android")
    kernel, _, ramdisk, _, second, _, _, page, version = struct.unpack("<9I", data[8:44])
    if version != 1 or page not in (2048, 4096):
        die(f"{path}: esperado cabeçalho v1 (achado v{version}, página {page})")
    if TROIKA_MARK not in data:
        die(f"{path}: o shim não conhece o troika (é o do A50 sem adaptação); não serve")
    pages = lambda n: (n + page - 1) // page * page
    at = page + pages(kernel) + pages(ramdisk)
    if second == 0 or data[at:at + 4] != b"\xd0\x0d\xfe\xed":
        die(f"{path}: sem device tree no estágio 'second' (o bootloader da Motorola o espera ali)")
    if kernel > KERNEL_BYTES:
        die(f"{path}: kernel (shim + payload) com {kernel} bytes; só cabem {KERNEL_BYTES} antes do ramdisk")
    if b"scion.kick=0" not in data[64:576].split(b"\0")[0].split() + data[608:1632].split(b"\0")[0].split():
        die(f"{path}: falta scion.kick=0 na linha de comando do cabeçalho (painel em modo vídeo)")
    args = payload_args(data[page:page + kernel])
    for arg in args:
        key, _, value = arg.partition("=")
        if key in A50_DRIVER_ARGS and value != "0":
            die(f"{path}: argumento {arg} é de driver do A50; no troika aciona pinos errados")
    if not disk_write and any(a.startswith("ufs_native_write=") for a in args):
        die(f"{path}: o XNU gravaria no disco (ufs_native_write) e a escrita ainda não foi "
            "testada no aparelho (docs/troika/UFS.md). Use ufs_native_ro=1, ou --allow-disk-write")


def manifest_read(path):
    out = {}
    base = os.path.dirname(os.path.abspath(path))
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            key, sep, value = line.partition("=")
            if not sep or key not in MANIFEST_KEYS + FULL_KEYS:
                die(f"{path}: linha desconhecida: {line}")
            if key.endswith(("_IMG", "_HEAD", "_TAIL")):
                value = os.path.join(base, value)
            out[key] = value
    return out


def verify(path, stage, disk_write=""):
    """stage: boot (só a imagem de boot), userdata (boot e userdata) ou full (boot, system e userdata)."""
    m = manifest_read(path)
    need = MANIFEST_KEYS + {"boot": (), "userdata": USERDATA_KEYS, "full": FULL_KEYS}[stage]
    missing = [k for k in need if k not in m]
    if missing:
        die(f"{path}: faltam {', '.join(missing)}")
    if m["TARGET"] != "troika":
        die(f"{path}: TARGET={m['TARGET']}, esperado troika")
    if digest(m["BOOT_IMG"])[0] != m["BOOT_SHA256"]:
        die("hash da imagem de boot difere do manifesto")
    check_boot(m["BOOT_IMG"], disk_write == "disk-write")
    if stage == "full":
        sha, size = digest(m["SYSTEM_IMG"])
        if sha != m["SYSTEM_SHA256"]:
            die("hash da imagem de sistema difere do manifesto")
        if size > SYSTEM_BYTES or size % 4096:
            die(f"sistema com {size} bytes: não cabe em system (3 GiB) ou não é múltiplo de 4096")
    if stage != "boot":
        sha, size = digest(m["USERDATA_HEAD"], opener=gzip.open)
        if sha != m["USERDATA_HEAD_SHA256"] or size % 4096:
            die("userdata-head difere do manifesto")
        sha, tail = digest(m["USERDATA_TAIL"])
        if sha != m["USERDATA_TAIL_SHA256"] or tail % 4096:
            die("userdata-tail difere do manifesto")
        blocks, seek = int(m["USERDATA_BLOCKS"]), int(m["USERDATA_TAIL_SEEK"])
        if seek * 4096 < size or seek + tail // 4096 != blocks:
            die("userdata: posições de head/tail incoerentes com o tamanho do volume")


def manifest_write(out, boot, *rest):
    """rest: nada, PASTA_USERDATA, ou SYSTEM.apfs PASTA_USERDATA."""
    system = rest[0] if len(rest) == 2 else None
    datadir = rest[-1] if rest else None
    base = os.path.dirname(os.path.abspath(out))
    rel = lambda p: os.path.relpath(os.path.abspath(p), base)
    check_boot(boot, True)
    lines = ["TARGET=troika", f"BOOT_IMG={rel(boot)}", f"BOOT_SHA256={digest(boot)[0]}"]
    if system:
        lines += [f"SYSTEM_IMG={rel(system)}", f"SYSTEM_SHA256={digest(system)[0]}"]
    if datadir:
        with open(os.path.join(datadir, "userdata.txt"), encoding="utf-8") as f:
            note = f.read()
        blocks = re.search(r"^USERDATA: (\d+) blocks of 4096", note, re.M)
        head = re.search(r"^head: .*sha256 ([0-9a-f]{64})", note, re.M)
        seek = re.search(r"^tail: .*\(seek=(\d+)\)", note, re.M)
        if not (blocks and head and seek):
            die("userdata.txt em formato inesperado (ver core/tools/mkdatavol.py)")
        hp, tp = os.path.join(datadir, "userdata-head.img.gz"), os.path.join(datadir, "userdata-tail.img")
        lines += [f"USERDATA_BLOCKS={blocks[1]}", f"USERDATA_HEAD={rel(hp)}", f"USERDATA_HEAD_SHA256={head[1]}",
                  f"USERDATA_TAIL={rel(tp)}", f"USERDATA_TAIL_SHA256={digest(tp)[0]}",
                  f"USERDATA_TAIL_SEEK={seek[1]}"]
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    verify(out, "full" if system else "userdata" if datadir else "boot", "disk-write")


def data_open(path):
    return gzip.open(path, "rb") if path.endswith(".gz") else open(path, "rb")


def chunk(path, index, size, out):
    """Copia para `out` o pedaço `index` (de `size` bytes) do conteúdo de `path` e imprime quantos bytes saíram."""
    size = int(size)
    with data_open(path) as f:
        f.seek(int(index) * size)
        done = 0
        with open(out, "wb") as o:
            while done < size:
                block = f.read(min(1 << 20, size - done))
                if not block:
                    break
                o.write(block)
                done += len(block)
    print(done)


def sparse(head, tail, blocks, seek, out):
    """Imagem sparse do Android para `fastboot flash userdata`: a cabeça no bloco 0, a cauda em `seek`, o resto
    intocado (DONT_CARE). Os zeros dos dois trechos vão como FILL e são gravados."""
    bs, blocks, seek = 4096, int(blocks), int(seek)
    chunks = []                                         # [tipo, blocos, dados]

    def add(path):
        total = 0
        with data_open(path) as f:
            while block := f.read(bs):
                if len(block) != bs:
                    die(f"{path}: não é múltiplo de {bs}")
                total += 1
                kind = 0xCAC2 if block == bytes(bs) else 0xCAC1
                last = chunks[-1] if chunks else None
                if last and last[0] == kind and last[1] < 16384:
                    last[1] += 1
                    if kind == 0xCAC1:
                        last[2] += block
                else:
                    chunks.append([kind, 1, bytearray(block if kind == 0xCAC1 else bytes(4))])
        return total

    used = add(head)
    if seek < used:
        die("userdata: a cauda se sobrepõe à cabeça")
    chunks.append([0xCAC3, seek - used, b""])
    if seek + add(tail) != blocks:
        die("userdata: a cauda não termina no fim do volume")
    with open(out, "wb") as o:
        o.write(struct.pack("<IHHHHIIII", 0xED26FF3A, 1, 0, 28, 12, bs, blocks, len(chunks), 0))
        for kind, count, data in chunks:
            o.write(struct.pack("<HHII", kind, 0, count, 12 + len(data)) + data)


def sums_check(sums, name):
    """Confere o arquivo `name` (relativo à pasta do SHA256SUMS) contra a lista."""
    with open(sums, encoding="utf-8") as f:
        for line in f:
            parts = line.split(None, 1)
            if len(parts) == 2 and parts[1].strip().lstrip("*") == name:
                if digest(os.path.join(os.path.dirname(sums), name))[0] != parts[0]:
                    die(f"{name}: hash difere de {sums}")
                return
    die(f"{name} não está em {sums}")


def factory(folder):
    """Confere os MD5 do flashfile.xml e lista 'partição<TAB>arquivo' do que a restauração grava, na ordem."""
    steps = []
    for step in ET.parse(os.path.join(folder, "flashfile.xml")).getroot().iter("step"):
        part, name = step.get("partition"), step.get("filename")
        if step.get("operation") != "flash" or part not in RESTORE_ALLOWED:
            continue
        if name != os.path.basename(name):
            die(f"nome de arquivo suspeito no flashfile.xml: {name}")
        if digest(os.path.join(folder, name), "md5")[0] != step.get("MD5"):
            die(f"{name}: MD5 difere do flashfile.xml")
        steps.append(f"{part}\t{name}")
    if {s.split("\t")[0] for s in steps} != set(RESTORE_ALLOWED):
        die("flashfile.xml não cobre todas as partições da restauração")
    print("\n".join(steps))


def fnv(path):
    h = 0xCBF29CE484222325
    with open(path, "rb") as f:
        data = f.read(8192)
    if len(data) != 8192:
        die("leitura do LUN 0 incompleta")
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & (2 ** 64 - 1)
    print(hex(h))


def main():
    cmd, args = sys.argv[1], sys.argv[2:]
    if cmd == "sha256":
        print(digest(args[0])[0])
    elif cmd == "len":
        print(digest(args[0], opener=lambda p, _: data_open(p))[1])
    elif cmd == "sparse":
        sparse(*args)
    elif cmd == "chunk":
        chunk(*args)
    elif cmd == "size":
        print(os.path.getsize(args[0]))
    elif cmd == "verify":
        verify(*args)
    elif cmd == "get":
        print(manifest_read(args[0])[args[1]])
    elif cmd == "manifest":
        manifest_write(*args)
    elif cmd == "sums":
        sums_check(*args)
    elif cmd == "factory":
        factory(*args)
    elif cmd == "fnv":
        fnv(*args)
    else:
        die(f"comando desconhecido: {cmd}")


if __name__ == "__main__":
    main()
