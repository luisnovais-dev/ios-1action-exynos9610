#!/usr/bin/env python3
"""The Motorola One Action's Wi-Fi/Bluetooth files, from its factory firmware, into core/fw-scsc (never the repository).

    tools/troika-scsc-fw.py FIRMWARE.xml.zip [--dtb live-fdt.dtb] [--kernel SOURCE] [--country BR]

FIRMWARE.xml.zip is Motorola's package for the phone (only vendor.img is read). Needs debugfs (e2fsprogs).
    mx140.bin, mx140_bt.hcf, mx140_wlan.hcf, mx140_wlan_sw.hcf   from vendor (the .hcf of leman_s620_troika_dualfem)
    scsc_ka.bin        with --kernel: the phone's GPL kernel source (drivers/misc/samsung/scsc/platform_mif_9610.c)
    scsc_country.bin   with --country BR: 2.4 GHz and the Brazilian 5 GHz rules (tools/a50-scsc-country.py --br);
                       other countries: channels 1-11 (--2g4; the vendor has no database)
    fw-wifi/mac.info   with --dtb: the phone's own live device tree, androidboot.wifimacaddr. It is the phone's
                       address: the file stays local. No partition of the phone is read or written.
    fw-bt/btmac.info   with --dtb: the same device tree, androidboot.btmacaddr; local too.
userland/build.sh puts these into fw/ of the small image.
"""
import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CONF = '/etc/wifi/mx140/conf/leman_s620_troika_dualfem'
FILES = {
    'mx140.bin': '/etc/wifi/mx140.bin',
    'mx140_bt.hcf': CONF + '/bluetooth/bt.hcf',
    'mx140_wlan.hcf': CONF + '/wlan/wlan.hcf',
    'mx140_wlan_sw.hcf': CONF + '/wlan/wlan_sw.hcf',
}


def unsparse(source, target):
    """An Android sparse image (vendor.img as flashfile.xml flashes it) as the plain file system."""
    magic, _, _, header, chunk_header, block, _, chunks, _ = struct.unpack('<IHHHHIIII', source.read(28))
    if magic != 0xED26FF3A:
        sys.exit('vendor.img is not an Android sparse image')
    source.read(header - 28)
    for _ in range(chunks):
        kind, _, blocks, total = struct.unpack('<HHII', source.read(12))
        source.read(chunk_header - 12)
        if kind == 0xCAC1:                                  # raw
            target.write(source.read(blocks * block))
        elif kind == 0xCAC2:                                # fill
            fill = source.read(4) * (block // 4)
            for _ in range(blocks):
                target.write(fill)
        elif kind == 0xCAC3:                                # don't care
            target.seek(blocks * block, 1)
        else:                                               # CRC
            source.read(total - chunk_header)
    target.truncate()


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('firmware')
    p.add_argument('--dtb')
    p.add_argument('--kernel')
    p.add_argument('--embed', action='store_true',
                   help='with --kernel: also drivers/wifi/hakios.scsc_ka.h, to build the patch into the kernel')
    p.add_argument('--country')
    a = p.parse_args()
    if not shutil.which('debugfs'):
        sys.exit('debugfs (e2fsprogs) is needed')
    out = os.path.join(ROOT, 'fw-scsc')
    os.makedirs(out, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        raw = os.path.join(tmp, 'vendor.raw')
        with zipfile.ZipFile(a.firmware) as z, z.open('vendor.img') as source, open(raw, 'wb') as target:
            unsparse(source, target)
        for name, path in FILES.items():
            dest = os.path.join(out, name)
            if os.path.exists(dest):
                os.remove(dest)
            subprocess.run(['debugfs', '-R', 'dump %s "%s"' % (path, dest), raw], check=True, capture_output=True)
            if not os.path.exists(dest) or os.path.getsize(dest) == 0:
                sys.exit('%s is not in vendor.img' % path)
            print('fw-scsc/%s: %d bytes' % (name, os.path.getsize(dest)))
    tools = os.path.join(ROOT, 'tools')
    if a.kernel:
        source = os.path.join(a.kernel, 'drivers/misc/samsung/scsc/platform_mif_9610.c')
        subprocess.run([sys.executable, os.path.join(tools, 'a50-scsc-ka.py'), source,
                        os.path.join(out, 'scsc_ka.bin')], check=True)
        if a.embed:
            subprocess.run([sys.executable, os.path.join(tools, 'a50-scsc-ka.py'), source,
                            os.path.join(ROOT, 'drivers/wifi/hakios.scsc_ka.h')], check=True)
    else:
        print('no --kernel: no scsc_ka.bin, and scsc=3 and up will not start')
    if a.country:
        mode = '--br' if a.country.upper() == 'BR' else '--2g4'
        subprocess.run([sys.executable, os.path.join(tools, 'a50-scsc-country.py'), mode, a.country,
                        os.path.join(out, 'scsc_country.bin')], check=True)
    if a.dtb:
        with open(a.dtb, 'rb') as f:
            dtb = f.read()
        found = re.search(rb'androidboot\.wifimacaddr=([0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5})', dtb)
        if not found:
            sys.exit('no androidboot.wifimacaddr in %s' % a.dtb)
        os.makedirs(os.path.join(ROOT, 'fw-wifi'), exist_ok=True)
        with open(os.path.join(ROOT, 'fw-wifi', 'mac.info'), 'wb') as f:
            f.write(found.group(1) + b'\n')
        print('fw-wifi/mac.info: written')
        found = re.search(rb'androidboot\.btmacaddr=([0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5})', dtb)
        if found:
            os.makedirs(os.path.join(ROOT, 'fw-bt'), exist_ok=True)
            with open(os.path.join(ROOT, 'fw-bt', 'btmac.info'), 'wb') as f:
                f.write(found.group(1) + b'\n')
            print('fw-bt/btmac.info: written')
        else:
            print('no androidboot.btmacaddr in %s: no fw-bt/btmac.info' % a.dtb)


if __name__ == '__main__':
    main()
