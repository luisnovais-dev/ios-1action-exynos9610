#!/usr/bin/env python3
"""Take the parts of a boot image made by devices/troika/mkimage.sh out again: bootimg-parts.py IMAGE OUTDIR

Writes OUTDIR/loader.efi, kernel, ramdisk, cmdline and kernel.ver (the entries of the XNUP payload, xnuloader/mkpayload.py). With
them a Mac without the IPSW can pack another image: the loader carries the identity taken from the IPSW.

The parts are private (Apple's device tree in the loader, this phone's values in the command line): keep OUTDIR out of
git. The command line is written to its file and never printed.
"""
import os
import struct
import sys


def payload(data):
    at = data.find(b'XNUP')
    while at >= 0:
        size, = struct.unpack_from('<I', data, at + 4)
        end, p, parts = at + 8 + size, at + 8, {}
        while end <= len(data) and p + 24 <= end:
            name, length, _ = struct.unpack_from('<16sII', data, p)
            name = name.rstrip(b'\0')
            if not name:
                break
            parts[name.decode('ascii', 'replace')] = data[p + 24:p + 24 + length]
            p += 24 + length + (-length % 16)
        if 'loader.efi' in parts and 'kernel' in parts:
            return parts
        at = data.find(b'XNUP', at + 4)
    sys.exit('bootimg-parts.py: no XNUP payload with a loader and a kernel in this image')


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__.split('\n\n')[0])
    with open(sys.argv[1], 'rb') as f:
        parts = payload(f.read())
    os.makedirs(sys.argv[2], exist_ok=True)
    for name in ('loader.efi', 'kernel', 'ramdisk', 'cmdline', 'kernel.ver'):
        if name in parts:
            data = parts[name].rstrip(b'\0') if name in ('cmdline', 'kernel.ver') else parts[name]
            with open(os.path.join(sys.argv[2], name), 'wb') as f:
                f.write(data)
            print(f'{name}: {len(data)} bytes')


if __name__ == '__main__':
    main()
