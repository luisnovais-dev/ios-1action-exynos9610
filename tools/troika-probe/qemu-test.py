#!/usr/bin/env python3
"""Run the QEMU build on `virt` at EL1 and EL2, check its report and save the screen as out/screen-elN.png."""
import struct, subprocess, sys, time, zlib

W, H = 1080, 2520

def png(path, raw):
    rows = b"".join(b"\0" + bytes(c for i in range(0, W * 4, 4) for c in (r[i + 2], r[i + 1], r[i]))
                    for r in (raw[y * W * 4:(y + 1) * W * 4] for y in range(H)))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))

ok = True
for el, virt in ((1, "virt"), (2, "virt,virtualization=on")):
    q = subprocess.Popen(["qemu-system-aarch64", "-M", virt, "-cpu", "cortex-a53", "-m", "4G", "-display", "none",
                          "-serial", f"file:out/serial-el{el}.txt", "-monitor", "stdio", "-kernel", sys.argv[1],
                          "-append", "troika.probe=1"], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, text=True)
    time.sleep(8)
    q.stdin.write(f"pmemsave 0xed000000 {W * H * 4} out/screen.raw\nquit\n")
    q.stdin.flush()
    q.wait(timeout=60)
    text = open(f"out/serial-el{el}.txt").read()
    png(f"out/screen-el{el}.png", open("out/screen.raw", "rb").read())
    for want in (f"exception level: 0x{el}", "DT size:", "our cmdline: PASSED ON", "take a photo"):
        if want not in text:
            ok = False
            print(f"EL{el}: missing {want!r}")
    print(text)
sys.exit(0 if ok else "FAILED")
