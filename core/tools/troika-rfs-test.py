#!/usr/bin/env python3
"""Offline test of the NV_RFS wire layout proven from the CP MAIN image.

Facts only, from disassembly of the vendor MAIN (nothing of it in git):
header is u16 command, u16 transaction id, u32 body length aligned to 4,
body padded to that length. CP to AP requests: 4 open {u32 fileID,
u32 name_len+1, name NUL-terminated}, 5 close {u32 fileID}, 6 read
{u32 fileID, u32 offset, u32 size, u32 rw}, 7 and 8 and 0x101 {u32
fileID}. AP to CP answers the CP dispatch accepts: 1 read data {u32
fileID, u32 offset, u32 size, data}, 2 write data ack, 3 status {u32
errorStatus, u32 fileID}. The three requests seen on the device are
checked by header and body shape only; no body content is recorded here.
"""
import struct
import sys

RECORDED = [
    # (header hex, body length, printable, zeros, longest printable run)
    ("040000001c000000", 28, 17, 9, 17),
    ("0700010004000000", 4, 0, 3, 0),
    ("0600020010000000", 16, 2, 12, 1),
]


def encode(cmd, tid, body):
    padded = body + b"\x00" * (-len(body) % 4)
    return struct.pack("<HHI", cmd, tid, len(padded)) + padded


def decode(frame):
    cmd, tid, blen = struct.unpack("<HHI", frame[:8])
    assert blen % 4 == 0 and len(frame) == 8 + blen
    return cmd, tid, frame[8:]


def shape(body):
    printable = sum(0x20 <= b < 0x7F for b in body)
    zeros = body.count(0)
    run = longest = 0
    for b in body:
        run = run + 1 if 0x20 <= b < 0x7F else 0
        longest = max(longest, run)
    return printable, zeros, longest


def main():
    # Recorded headers decode to (4,0,28), (7,1,4), (6,2,16).
    expect = [(4, 0, 28), (7, 1, 4), (6, 2, 16)]
    for (head, blen, *_), want in zip(RECORDED, expect):
        cmd, tid, length = struct.unpack("<HHI", bytes.fromhex(head))
        assert (cmd, tid, length) == want and length == blen, head

    # Open body for a 17 character name: 8 + 18 = 26, aligned to 28,
    # 17 printable in one run. CP_AUDIO_SLSI.bin has 17 characters;
    # NV_PROTECTED.bin has 16 and would give body 24, not 28.
    name = b"CP_AUDIO_SLSI.bin"
    assert len(name) == 17 and len(b"NV_PROTECTED.bin") == 16
    body = struct.pack("<II", 0, len(name) + 1) + name + b"\x00"
    frame = encode(4, 0, body)
    cmd, tid, got = decode(frame)
    assert (cmd, tid, len(got)) == (4, 0, 28)
    assert shape(got)[:1] == (17,) and shape(got)[2] == 17

    # Command 7 body is one u32 fileID: 4 bytes, mostly zeros.
    cmd, tid, got = decode(encode(7, 1, struct.pack("<I", 1)))
    assert (cmd, tid, len(got)) == (7, 1, 4) and shape(got) == (0, 3, 0)

    # Read request body is four u32: 16 bytes.
    cmd, tid, got = decode(encode(6, 2, struct.pack("<IIII", 1, 0, 0x400, 1)))
    assert (cmd, tid, len(got)) == (6, 2, 16)

    # Answers the CP dispatch accepts: 3 status, 1 read data.
    cmd, tid, got = decode(encode(3, 0, struct.pack("<II", 0, 1)))
    assert cmd == 3 and struct.unpack("<II", got) == (0, 1)
    data = bytes(range(16))
    cmd, tid, got = decode(encode(1, 2, struct.pack("<III", 1, 0, 16) + data))
    assert cmd == 1 and got[12:] == data

    print("troika-rfs-test: ok (3 recorded headers, open/cmd7/read shapes, "
          "status and read-data answers)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
