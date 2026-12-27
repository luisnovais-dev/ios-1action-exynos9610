#!/usr/bin/env python3
"""Pack probe.Image as an Android boot image (header v1) with the ramdisk and base device tree of YOUR stock boot.img."""
import hashlib, struct, sys

stock, kernel, out = sys.argv[1:4]
s = open(stock, "rb").read()
assert s[:8] == b"ANDROID!", "not a boot image"
ksize, kaddr, rsize, raddr, ssize, saddr, tags, page, version, osver = struct.unpack_from("<10I", s, 8)
assert version == 1, "expected header v1"
pad = lambda n: (n + page - 1) // page * page
roff = page + pad(ksize)
ramdisk = s[roff:roff + rsize]
dtb = s[roff + pad(rsize):][:ssize]
assert dtb[:4] == b"\xd0\x0d\xfe\xed", "no device tree in the second stage"
k = open(kernel, "rb").read()
digest = hashlib.sha1()
for part in (k, ramdisk, dtb, b""):
    digest.update(part + struct.pack("<I", len(part)))
h = bytearray(page)
struct.pack_into("<8s10I", h, 0, b"ANDROID!", len(k), kaddr, len(ramdisk), raddr, len(dtb), saddr, tags, page, 1, osver)
cmdline = b"troika.probe=1"
h[64:64 + len(cmdline)] = cmdline
h[576:596] = digest.digest()
struct.pack_into("<IQI", h, 1632, 0, 0, 1648)
with open(out, "wb") as f:
    f.write(h)
    for part in (k, ramdisk, dtb):
        f.write(part.ljust(pad(len(part)), b"\0"))
print(out)
