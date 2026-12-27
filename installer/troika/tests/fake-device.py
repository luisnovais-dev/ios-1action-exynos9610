#!/usr/bin/env python3
"""adb e fastboot de mentira para os testes: as "partições" são arquivos em $FAKE. Não fala com aparelho algum.

Instalado com os nomes `adb` e `fastboot` por run-tests.sh. Cada chamada que mudaria algo é anotada em $FAKE/log.
"""
import os
import shutil
import subprocess
import sys

FAKE = os.environ["FAKE"]
SIZES = {"boot_a": 64 << 20, "boot_b": 64 << 20, "system_a": 3072 << 20, "system_b": 3072 << 20,
         "userdata": 1 << 30}


def log(text):
    with open(os.path.join(FAKE, "log"), "a") as f:
        f.write(text + "\n")


def fastboot(args):
    if args[0] == "devices":
        print("FAKESERIAL\tfastboot")
    elif args[0] == "getvar":
        value = {"product": os.environ.get("FAKE_PRODUCT", "troika"), "unlocked": "yes", "current-slot": "b"}
        print(f"{args[1]}: {value.get(args[1], '')}", file=sys.stderr)
    else:
        log("fastboot " + " ".join([args[0]] + [os.path.basename(a) for a in args[1:]]))


def shell(cmd):
    """Roda o comando do aparelho no bash local, com os caminhos levados para dentro de $FAKE."""
    for old, new in (("/dev/block/by-name/", f"{FAKE}/by-name/"), ("/dev/block/sda bs", f"{FAKE}/lun0 bs"),
                     ("/tmp/troika.rc", f"{FAKE}/rc"), ("/proc/mounts /proc/swaps", f"{FAKE}/mounts"),
                     ("/sys/class/block/", f"{FAKE}/sys/")):
        cmd = cmd.replace(old, new)
    if cmd.startswith("readlink -f "):
        print("/dev/block/sda" + str(list(SIZES).index(cmd.rsplit("/", 1)[1]) + 10))
        return 0
    if cmd.startswith("blockdev --getsize64 "):
        print(SIZES[cmd.rsplit("/", 1)[1]])
        return 0
    if cmd.startswith("getprop "):
        print({"ro.product.device": "troika", "ro.twrp.version": "3.7.0"}[cmd.split()[1]])
        return 0
    if "of=" in cmd:
        log("adb dd " + cmd.split("of=")[1].split()[0].rsplit("/", 1)[1])
    prelude = "umount(){ :; }; "
    return subprocess.run(["bash", "-c", prelude + cmd]).returncode


def adb(args):
    if args[0] == "get-state":
        print("recovery")
        return 0
    rc = shell(args[1])
    if args[0] == "exec-in" and os.environ.get("FAKE_CORRUPT"):
        target = args[1].split("of=")[1].split()[0].replace("/dev/block/by-name/", f"{FAKE}/by-name/")
        with open(target, "r+b") as f:
            f.write(b"corrompido")
    return rc


if __name__ == "__main__":
    name = os.path.basename(sys.argv[0])
    sys.exit(fastboot(sys.argv[1:]) if name == "fastboot" else adb(sys.argv[1:]))
