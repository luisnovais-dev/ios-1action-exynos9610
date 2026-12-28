#!/usr/bin/env python3
"""The kernel's own UFS driver (ufs_native=4) exercised in QEMU, on -device ufs with a GPT of partitions named as
the Motorola One Action's. Needs the kernel built with CONFIG_HAKIOS_UFS (make qemu_defconfig kernel), make
loader-open, qemu-system-aarch64 with -device ufs (8.2 or later), AAVMF, and mkfs.hfsplus.

usage: tools/ufs-qemu-test.py [KERNEL]       (default: hakios-kernel)

The runs: read only; writes asked for on a protected partition; the driver's write self-test; the data volume
(HFS Plus on /dev/ufs_userdata_data) over two boots; the read bench with 1 and 4 slots and larger buffers. After
every run each partition but userdata has to be byte for byte as it was made, and both GPTs too. The logs stay in
qemu/ufs-test/.
"""
import hashlib
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import uuid
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W = os.path.join(ROOT, "qemu", "ufs-test")
BS = 4096
# name, blocks; userdata last, as on the phone
PARTS = [("persist", 256), ("efs", 256), ("utags", 128), ("boot_a", 256), ("system_b", 16384), ("userdata", 65536)]
failures = []


def sh(*cmd, **kw):
    return subprocess.run(cmd, check=True, cwd=ROOT, **kw)


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures.append(what)


def gpt_disk(path, fill):
    """A disk of 4096-byte blocks with a protective MBR, both GPTs and PARTS; fill[name] is a partition's content."""
    first = 6
    spans, at = {}, first
    for name, blocks in PARTS:
        spans[name] = (at, blocks)
        at += blocks
    total = at + 5
    last_usable = total - 6
    entries = bytearray(128 * 128)
    for i, (name, blocks) in enumerate(PARTS):
        a = spans[name][0]
        entries[128 * i:128 * (i + 1)] = struct.pack(
            "<16s16sQQQ72s", uuid.UUID(int=i + 1).bytes, uuid.UUID(int=i + 100).bytes, a, a + blocks - 1, 0,
            name.encode("utf-16-le"))

    def header(own, other, table):
        h = bytearray(struct.pack("<8sIIIIQQQQ16sQIII", b"EFI PART", 0x10000, 92, 0, 0, own, other, first, last_usable,
                                  uuid.UUID(int=7).bytes, table, 128, 128, zlib.crc32(bytes(entries))))
        h[16:20] = struct.pack("<I", zlib.crc32(bytes(h)))
        return bytes(h)

    with open(path, "wb") as f:
        f.truncate(total * BS)
        mbr = bytearray(BS)
        mbr[446:462] = struct.pack("<B3sB3sII", 0, b"\0\2\0", 0xEE, b"\xff\xff\xff", 1, total - 1)
        mbr[510:512] = b"\x55\xaa"
        for block, data in ((0, mbr), (1, header(1, total - 1, 2)), (2, entries), (total - 5, entries),
                            (total - 1, header(total - 1, 1, total - 5))):
            f.seek(block * BS)
            f.write(data)
        for name, data in fill.items():
            a, blocks = spans[name]
            assert len(data) <= blocks * BS, name
            f.seek(a * BS)
            f.write(data)
    return spans, total


def digests(path, spans, total):
    """Everything that must never change: the GPTs and every partition but userdata."""
    out = {}
    with open(path, "rb") as f:
        for name, (a, blocks) in list(spans.items()) + [("GPT", (0, 6)), ("backup GPT", (total - 5, 5))]:
            if name != "userdata":
                f.seek(a * BS)
                out[name] = hashlib.sha256(f.read(blocks * BS)).hexdigest()
    return out


def build_images():
    shutil.rmtree(W, ignore_errors=True)
    for d in ("root/dev", "root/mnt", "root/system", "root/sbin", "sys"):
        os.makedirs(os.path.join(W, d))
    sh("bash", "-c", ". ./xnu-env.sh && xnu-clang -arch arm64 -Os -static -nostdlib -ffreestanding "
       "-fno-stack-protector -fno-builtin -Wl,-e,__start -Wl,-pagezero_size,0x100000000 "
       "-o qemu/ufs-test/root/sbin/launchd userland/src/ufs_test.c")
    with open(os.path.join(W, "sys", "marker"), "w") as f:
        f.write("system-b")
    sh("python3", "tools/apfs/mkapfs.py", "-o", W + "/root.apfs", "Root=" + W + "/root", stdout=subprocess.DEVNULL)
    sh("python3", "tools/apfs/mkapfs.py", "-o", W + "/system.apfs", "System=" + W + "/sys", stdout=subprocess.DEVNULL)
    hfs = os.path.join(W, "data.hfs")
    with open(hfs, "wb") as f:
        f.truncate(dict(PARTS)["userdata"] * BS)
    sh(os.environ.get("MKFS", "mkfs.hfsplus"), "-s", "-J", "-U", "0", "-G", "0", "-M", "755", "-v", "Data", hfs,
       stdout=subprocess.DEVNULL)
    rnd = random.Random(1)
    fill = {n: rnd.randbytes(b * BS) for n, b in PARTS if n not in ("system_b", "userdata")}
    fill["system_b"] = open(W + "/system.apfs", "rb").read()
    fill["userdata"] = open(hfs, "rb").read()
    return gpt_disk(W + "/disk.img", fill)


def run(name, kernel, args, seconds=30):
    cmdline = f"cpus=1 debug=0x8 rd=md0 -v loader_return_after={seconds} ufs_native=4 {args}"
    sh("python3", "xnuloader/mkpayload.py", "-o", "qemu/payload.bin", "kernel=" + kernel,
       "ramdisk=" + W + "/root.apfs", "--cmdline", cmdline, stdout=subprocess.DEVNULL)
    p = subprocess.run(["qemu/run.sh", str(seconds + 90), "-device", "ufs,id=ufs0,serial=hakios", "-drive",
                        f"file={W}/disk.img,format=raw,if=none,id=hd", "-device", "ufs-lu,drive=hd,bus=ufs0"],
                       cwd=ROOT, stdout=subprocess.PIPE, stdin=subprocess.DEVNULL)
    log = p.stdout.decode("utf-8", "replace")
    with open(f"{W}/{name}.log", "w") as f:
        f.write(log)
    print(f"-- {name}: {args}")
    return log


def main():
    kernel = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "hakios-kernel"))
    spans, total = build_images()
    made = digests(W + "/disk.img", spans, total)

    def untouched(run_name):
        now = digests(W + "/disk.img", spans, total)
        changed = [n for n in made if made[n] != now[n]]
        check(not changed, f"{run_name}: nothing but userdata changed" + (f" ({', '.join(changed)})" if changed else ""))

    def userdata():
        with open(W + "/disk.img", "rb") as f:
            f.seek(spans["userdata"][0] * BS)
            return hashlib.sha256(f.read(spans["userdata"][1] * BS)).hexdigest()

    before = userdata()
    log = run("ro", kernel, "ufs_native_ro=1 ufs_native_write=userdata ufs_native_data=1")
    check("ufs: own: READ ONLY (ufs_native_ro=1)" in log, "ro: says read only")
    for part, blocks in PARTS:
        check(re.search(rf"ufs: own: {part}\s+LUN 0, blocks {spans[part][0]}\.\.{spans[part][0] + blocks - 1} ", log)
              is not None, f"ro: {part} listed with its blocks")
    check("marker: system-b" in log, "ro: the system volume mounted from ufs_system_b and read")
    check("ufs_test: no data volume" in log, "ro: no data volume")
    check(userdata() == before, "ro: userdata unchanged")
    untouched("ro")

    for target in ("persist", "system_b", "efs"):
        log = run("refuse-" + target, kernel, f"ufs_native_write={target} ufs_native_data=1")
        check(f"ufs_native_write={target} REFUSED" in log, f"{target}: refused as the partition to write")
        check(userdata() == before, f"{target}: userdata unchanged")
        untouched("refuse-" + target)

    log = run("selftest", kernel, "ufs_native_write=userdata ufs_native_test=1")
    check("ufs: own test PASSED" in log, "write self-test passed")
    check(userdata() == before, "self-test: userdata put back as it was")
    untouched("selftest")

    for boot in (1, 2):
        log = run(f"var{boot}", kernel, "ufs_native_write=userdata ufs_native_data=1")
        check(f"data volume's boot number {boot}" in log, f"data volume: boot number {boot}")
        check("ufs_test: ALL OK" in log, f"data volume, boot {boot}: written, unmounted, mounted and read back")
        untouched(f"var{boot}")
    check(userdata() != before, "data volume: userdata was written")

    before = userdata()
    for slots, buffer in ((1, 65536), (4, 65536), (4, 131072), (4, 262144)):
        name = f"bench-{slots}-{buffer >> 10}k"
        log = run(name, kernel, f"ufs_native_ro=1 ufs_native_slots={slots} ufs_native_buffer={buffer} "
                  "ufs_native_bench=1 ufs_native_bench_part=system_b", seconds=120)
        check(f"ufs: own: {slots} slots of {buffer >> 10} KB" in log, f"{name}: the slots and buffers asked for")
        lines = [line for line in log.splitlines() if "ufs: native bench:" in line]
        check(len(lines) >= 24 and not any("ERRORS" in line for line in lines), f"{name}: 24 bench lines, no errors")
        check(userdata() == before, f"{name}: userdata unchanged")
        untouched(name)

    print(f"ufs-qemu-test: {len(failures)} FAILED" if failures else "ufs-qemu-test: all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
