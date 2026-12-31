#!/usr/bin/env python3
"""Summarise the DBT dump inside a troika modem console log, and compare two logs.

The CP's DBT trace records carry a dbt_addr pointer into the CP MAIN image
(0x40010000, size 0x2a2f790 in docs/troika/MODEM.md); the format string at that
address lives in modem_b.img, which is manufacturer material and is not in this
repository. Without that image this tool cannot name a record: SimState and
NsStartupFullService stay unknown, and it says so instead of guessing.

What it can do with the sanitised logs in docs/troika/logs/:

  - count DBT frames and payload bytes, in log order, split by the console
    milestones around them (subscription, radio OFF/ON, SIM status, polls);
  - count duplicate frames in the serial capture (each raw frame once), how
    many payload bytes the dump cap kept, and how many frames it truncated;
  - count how much of the hex dump the sanitiser destroyed: it replaced runs
    of ten or more digits with REDACTED_DIGITS, and unspaced hex is full of
    them, so most 48-byte chunks lost their offsets. Chunks that survived
    whole are counted, and pointer candidates into MAIN are extracted from
    those only;
  - read the spaced hex the driver writes since the order-4 change, which the
    sanitiser cannot eat, so future logs keep every byte.

usage: tools/troika-dbt.py LOG [LOG...]     exit 1 if a log has no DBT dump
"""
import collections
import re
import sys

MAIN_BASE = 0x40010000
MAIN_END = MAIN_BASE + 0x2A2F790

FRAME = re.compile(r"modem: DBT frame (\d+) payload (\d+)")
CHUNK = re.compile(r"modem: dbt\[(\d+)\.\.(\d+)\]: (\S+(?: \S+)*)$")
MILESTONES = [
    ("subscription", "UICC subscription ("),
    ("radio-off", "radio power OFF"),
    ("sim-power-off", "SIM card power OFF"),
    ("sim-power-on", "SIM card power ON"),
    ("slot-mapping", "slot mapping"),
    ("sim-status", "SIM status try"),
    ("after-subscription", "SIM status after subscription 0"),
    ("radio-on", "radio power ON"),
    ("poll", "modem: poll:"),
]


def parse(text):
    """One log: frames with the milestone they follow, chunk survival, pointers."""
    milestone = "start"
    frames = []
    seen_raw = set()
    duplicates = 0
    dumped = {}
    chunks = clean = redactions = 0
    pointers = collections.Counter()
    current = None
    for line in text.splitlines():
        for label, needle in MILESTONES:
            if needle in line:
                milestone = label
        m = FRAME.search(line)
        if m:
            raw = int(m.group(1))
            # The serial capture repeats some frames whole; count each raw frame once.
            if raw in seen_raw:
                duplicates += 1
                current = None
                continue
            seen_raw.add(raw)
            current = raw
            dumped[raw] = 0
            frames.append((milestone, raw, int(m.group(2))))
            continue
        m = CHUNK.search(line)
        if m:
            if current is None:
                continue
            chunks += 1
            body = m.group(3)
            if "REDACTED" in body:
                redactions += body.count("REDACTED_DIGITS")
                continue
            clean += 1
            try:
                data = bytes.fromhex(body.replace(" ", ""))
            except ValueError:
                continue
            dumped[current] += len(data)
            for i in range(len(data) - 3):
                value = int.from_bytes(data[i:i + 4], "little")
                if MAIN_BASE <= value < MAIN_END:
                    pointers[value] += 1
    truncated = sum(1 for _, raw, payload in frames if dumped.get(raw, 0) < payload)
    return {
        "frames": frames,
        "duplicates": duplicates,
        "dumped_bytes": sum(dumped.values()),
        "truncated_frames": truncated,
        "chunks": chunks,
        "clean_chunks": clean,
        "redactions": redactions,
        "pointers": pointers,
    }


def summarise(name, parsed):
    frames = parsed["frames"]
    by_milestone = collections.Counter(m for m, _, _ in frames)
    bytes_by = collections.Counter()
    for milestone, _, payload in frames:
        bytes_by[milestone] += payload
    lines = [
        "%s: %d DBT frames, %d payload bytes, raw frames %s..%s" % (
            name, len(frames), sum(p for _, _, p in frames),
            frames[0][1] if frames else "-", frames[-1][1] if frames else "-"),
        "  after milestone: " + ", ".join(
            "%s %d frames/%d B" % (m, by_milestone[m], bytes_by[m])
            for m, _ in [("start", None)] + MILESTONES if by_milestone[m]),
        "  hex chunks %d, whole %d, sanitiser redactions inside hex %d" % (
            parsed["chunks"], parsed["clean_chunks"], parsed["redactions"]),
        "  dumped %d of %d payload bytes, %d frames truncated by the dump cap, "
        "%d duplicate frames in the capture" % (
            parsed["dumped_bytes"], sum(p for _, _, p in frames),
            parsed["truncated_frames"], parsed["duplicates"]),
        "  pointer candidates into MAIN from whole chunks: %d (%d distinct)" % (
            sum(parsed["pointers"].values()), len(parsed["pointers"])),
        "  SimState/NsStartupFullService: unknown without modem_b.img "
        "(dbt_addr strings are not in this repository)",
    ]
    return lines


def main(argv):
    if not argv:
        print(__doc__.strip().splitlines()[-1])
        return 2
    status = 0
    parsed_logs = []
    for path in argv:
        with open(path, encoding="utf-8", errors="replace") as f:
            parsed = parse(f.read())
        parsed_logs.append((path, parsed))
        for line in summarise(path, parsed):
            print(line)
        if not parsed["frames"]:
            status = 1
    if len(parsed_logs) == 2:
        (name_a, a), (name_b, b) = parsed_logs
        only_a = a["pointers"] - b["pointers"]
        only_b = b["pointers"] - a["pointers"]
        print("pointers only in %s: %s" % (
            name_a, ", ".join("%#x x%d" % kv for kv in only_a.most_common(10)) or "none"))
        print("pointers only in %s: %s" % (
            name_b, ", ".join("%#x x%d" % kv for kv in only_b.most_common(10)) or "none"))
        print("note: whole-chunk survival depends on the digit runs the sanitiser ate, "
              "so a pointer missing here is not proof the CP never logged it")
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
