#!/usr/bin/env python3
"""tools/a50-fvp.py on made-up data (Samsung's plugin is not here): what it finds, what it refuses, and that the header
in the repository is still the placeholder (the real one must never be committed)."""
import hashlib
import importlib.util
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('fvp', os.path.join(HERE, 'a50-fvp.py'))
fvp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fvp)


def ihex(data):
    def rec(addr, kind, payload):
        raw = bytes([len(payload), addr >> 8, addr & 0xff, kind]) + payload
        return ':' + (raw + bytes([-sum(raw) & 0xff])).hex().upper()
    return '\n'.join([rec(i, 0, data[i:i + 16]) for i in range(0, len(data), 16)] + [rec(0, 1, b'')])


fake = fvp.ANCHOR + bytes(i % 251 for i in range(fvp.SIZE - len(fvp.ANCHOR)))
fvp.SHA256 = hashlib.sha256(fake).hexdigest()
# found after a decoy with the same first instructions; a changed byte or a cut file is refused
assert fvp.find(b'x' * 7 + fvp.ANCHOR + b'\0' * 9000 + fake + b'y') == fake
assert fvp.find(fake[:-1] + b'\xff') is None
assert fvp.find(fake[:-1]) is None
assert fvp.from_ihex(ihex(fake)) == fake

with tempfile.TemporaryDirectory() as d:
    stock, out = os.path.join(d, 'boot.img'), os.path.join(d, 'out.h')
    open(stock, 'wb').write(b'no plugin here')
    r = subprocess.run([sys.executable, os.path.join(HERE, 'a50-fvp.py'), stock, out], capture_output=True)
    assert r.returncode != 0 and not os.path.exists(out)

header = open(os.path.join(HERE, '..', 'drivers', 'core', 'hakios.exynos9610_fvp.h')).read()
if '#define HAKIOS_FVP_9610_SIZE 0\n' not in header:
    # a builder's own tree has the real one here; in a commit it would be Samsung's binary
    head = subprocess.run(['git', '-C', HERE, 'show', 'HEAD:./../drivers/core/hakios.exynos9610_fvp.h'],
                          capture_output=True, text=True, check=True).stdout
    assert '#define HAKIOS_FVP_9610_SIZE 0\n' in head, 'the real fvp header is committed'
print('a50-fvp-test.py: ok')
