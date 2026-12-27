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

# Textos que só existem no shim do A50 sem adaptação (core/devices/a50/soc/shim/shim.c): uma imagem com eles
# desenha em 0xCA000000 e não é do troika.
A50_MARKS = (b"s3cfb.bootloaderfb= (the EA8076)", b"the A50's known layout")

# Partições que o pacote de fábrica pode regravar na restauração. Todo o resto do flashfile.xml é ignorado.
RESTORE_ALLOWED = ("vbmeta_a", "dtbo_a", "boot_a", "system_a", "system_b", "vendor_a")

MANIFEST_KEYS = ("TARGET", "BOOT_IMG", "BOOT_SHA256")
FULL_KEYS = ("SYSTEM_IMG", "SYSTEM_SHA256", "USERDATA_BLOCKS", "USERDATA_HEAD", "USERDATA_HEAD_SHA256",
             "USERDATA_TAIL", "USERDATA_TAIL_SHA256", "USERDATA_TAIL_SEEK")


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


def check_boot(path):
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
    if any(mark in data for mark in A50_MARKS):
        die(f"{path}: contém o shim do A50 sem adaptação; não serve para o troika")
    pages = lambda n: (n + page - 1) // page * page
    at = page + pages(kernel) + pages(ramdisk)
    if second == 0 or data[at:at + 4] != b"\xd0\x0d\xfe\xed":
        print("aviso: sem device tree no estágio 'second' (o boot de fábrica do troika tem). "
              "A VERIFICAR se o bootloader aceita.", file=sys.stderr)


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


def verify(path, stage):
    """stage: boot (só a imagem de boot) ou full (boot, system e userdata)."""
    m = manifest_read(path)
    need = MANIFEST_KEYS + (FULL_KEYS if stage == "full" else ())
    missing = [k for k in need if k not in m]
    if missing:
        die(f"{path}: faltam {', '.join(missing)}")
    if m["TARGET"] != "troika":
        die(f"{path}: TARGET={m['TARGET']}, esperado troika")
    if digest(m["BOOT_IMG"])[0] != m["BOOT_SHA256"]:
        die("hash da imagem de boot difere do manifesto")
    check_boot(m["BOOT_IMG"])
    if stage == "full":
        sha, size = digest(m["SYSTEM_IMG"])
        if sha != m["SYSTEM_SHA256"]:
            die("hash da imagem de sistema difere do manifesto")
        if size > SYSTEM_BYTES or size % 4096:
            die(f"sistema com {size} bytes: não cabe em system (3 GiB) ou não é múltiplo de 4096")
        sha, size = digest(m["USERDATA_HEAD"], opener=gzip.open)
        if sha != m["USERDATA_HEAD_SHA256"] or size % 4096:
            die("userdata-head difere do manifesto")
        sha, tail = digest(m["USERDATA_TAIL"])
        if sha != m["USERDATA_TAIL_SHA256"] or tail % 4096:
            die("userdata-tail difere do manifesto")
        blocks, seek = int(m["USERDATA_BLOCKS"]), int(m["USERDATA_TAIL_SEEK"])
        if seek * 4096 < size or seek + tail // 4096 != blocks:
            die("userdata: posições de head/tail incoerentes com o tamanho do volume")


def manifest_write(out, boot, system=None, datadir=None):
    base = os.path.dirname(os.path.abspath(out))
    rel = lambda p: os.path.relpath(os.path.abspath(p), base)
    check_boot(boot)
    lines = ["TARGET=troika", f"BOOT_IMG={rel(boot)}", f"BOOT_SHA256={digest(boot)[0]}"]
    if system:
        with open(os.path.join(datadir, "userdata.txt"), encoding="utf-8") as f:
            note = f.read()
        blocks = re.search(r"^USERDATA: (\d+) blocks of 4096", note, re.M)
        head = re.search(r"^head: .*sha256 ([0-9a-f]{64})", note, re.M)
        seek = re.search(r"^tail: .*\(seek=(\d+)\)", note, re.M)
        if not (blocks and head and seek):
            die("userdata.txt em formato inesperado (ver core/tools/mkdatavol.py)")
        hp, tp = os.path.join(datadir, "userdata-head.img.gz"), os.path.join(datadir, "userdata-tail.img")
        lines += [f"SYSTEM_IMG={rel(system)}", f"SYSTEM_SHA256={digest(system)[0]}",
                  f"USERDATA_BLOCKS={blocks[1]}", f"USERDATA_HEAD={rel(hp)}", f"USERDATA_HEAD_SHA256={head[1]}",
                  f"USERDATA_TAIL={rel(tp)}", f"USERDATA_TAIL_SHA256={digest(tp)[0]}",
                  f"USERDATA_TAIL_SEEK={seek[1]}"]
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    verify(out, "full" if system else "boot")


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
