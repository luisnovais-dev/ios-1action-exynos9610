#!/usr/bin/env python3
"""Troca os argumentos do kernel de uma imagem de boot do troika já pronta, sem compilar nada.

usage: troika-reargs.py IN.img OUT.img nome=valor [nome=valor ...]

Cada argumento substitui o de mesmo nome no payload XNUP, ou entra no fim. Shim, loader, kernel, ramdisk e device
tree são os de IN.img; o empacotamento é o do core/mkxnuimg.py. A imagem sai com os dados do seu aparelho: não
publicar.
"""
import os
import struct
import subprocess
import sys
import tempfile

CORE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def payload_parts(kernel):
    """(shim, entradas) do estágio kernel: o XNUP que tem loader.efi."""
    at = kernel.find(b"XNUP")
    while at >= 0:
        size, = struct.unpack_from("<I", kernel, at + 4)
        pos, entries = at + 8, []
        while pos + 24 <= min(len(kernel), at + 8 + size):
            name, length = struct.unpack_from("<16sI", kernel, pos)
            name = name.rstrip(b"\0")
            if not name:
                break
            entries.append((name, kernel[pos + 24:pos + 24 + length]))
            pos += 24 + (length + 15) // 16 * 16
        if any(n == b"loader.efi" for n, _ in entries):
            return kernel[:at], entries
        at = kernel.find(b"XNUP", at + 1)
    sys.exit("troika-reargs.py: sem payload XNUP com loader.efi")


def merge(cmdline, new):
    args = cmdline.split()
    for arg in new:
        name = arg.partition("=")[0]
        same = [i for i, a in enumerate(args) if a.partition("=")[0] == name]
        if same:
            args[same[0]] = arg
        else:
            args.append(arg)
    return " ".join(args)


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    src, out, new = sys.argv[1], sys.argv[2], sys.argv[3:]
    with open(src, "rb") as f:
        image = f.read()
    if image[:8] != b"ANDROID!":
        sys.exit(f"troika-reargs.py: {src}: não é uma imagem de boot")
    ksize, page = struct.unpack_from("<I", image, 8)[0], struct.unpack_from("<I", image, 36)[0]
    shim, entries = payload_parts(image[page:page + ksize])
    body = b""
    for name, data in entries:
        if name == b"cmdline":
            line = merge(data.rstrip(b"\0").decode(), new)
            data = line.encode() + b"\0"
        body += struct.pack("<16sII", name, len(data), 0) + data + b"\0" * (-len(data) % 16)
    body += b"\0" * 24
    with tempfile.TemporaryDirectory() as tmp:
        for name, data in (("shim.bin", shim), ("payload", b"XNUP" + struct.pack("<I", len(body)) + body)):
            with open(os.path.join(tmp, name), "wb") as f:
                f.write(data)
        env = dict(os.environ, UEFI_TARGET="troika", STOCK_BOOT=os.path.abspath(src), SHIM=os.path.join(tmp, "shim.bin"),
                   BOOT_CMDLINE=image[64:576].split(b"\0")[0].decode())
        subprocess.run([sys.executable, os.path.join(CORE, "mkxnuimg.py"), "-p", os.path.join(tmp, "payload"),
                        "-o", os.path.abspath(out)], env=env, check=True)
    # sem os valores: ufs_native_ref_fnv identifica o aparelho
    print(f"troika-reargs.py: {len(line)} caracteres de argumentos (o XNU guarda cerca de 607, com os do loader)")


if __name__ == "__main__":
    main()
