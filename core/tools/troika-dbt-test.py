#!/usr/bin/env python3
"""tools/troika-dbt.py against the real sanitised logs and a spaced-hex sample.

The modem53-60 logs are the evidence: their unspaced DBT hex was eaten by the
sanitiser, and the tool has to report that instead of inventing SimState. The
spaced sample is what the driver writes now, and every chunk must survive.
"""
import importlib.util
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
spec = importlib.util.spec_from_file_location("troika_dbt", os.path.join(HERE, "troika-dbt.py"))
dbt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dbt)

failures = []


def check(label, ok, detail=""):
    print("%s %s" % ("ok  " if ok else "FAIL", label))
    if not ok:
        failures.append(label)
        if detail:
            print("     " + str(detail)[:500])


LOGS = {
    "53": "docs/troika/logs/2026-12-31-modem53base-console.log",
    "54": "docs/troika/logs/2026-12-31-modem54o1u1-console.log",
    "55": "docs/troika/logs/2026-12-31-modem55o1u0-console.log",
    "60": "docs/troika/logs/2026-12-31-modem60o1u0confirm-console.log",
}
for name, rel in LOGS.items():
    with open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace") as f:
        parsed = dbt.parse(f.read())
    check("modem%s has a DBT dump" % name, len(parsed["frames"]) == 900 and parsed["duplicates"] > 0,
          (len(parsed["frames"]), parsed["duplicates"]))
    check("modem%s hex was eaten by the sanitiser" % name,
          parsed["redactions"] > 1000 and parsed["clean_chunks"] < parsed["chunks"] // 4,
          (parsed["redactions"], parsed["clean_chunks"], parsed["chunks"]))

SPACED_LOGS = {
    "61": "docs/troika/logs/2026-12-31-modem61o3u0-console.log",
    "63": "docs/troika/logs/2026-12-31-modem63o2u0-console.log",
    "64": "docs/troika/logs/2026-12-31-modem64o2u1-console.log",
    "66": "docs/troika/logs/2026-12-31-modem66o3u1-console.log",
    "67": "docs/troika/logs/2026-12-31-modem67o4u0-console.log",
    "68": "docs/troika/logs/2026-12-31-modem68o4u1-console.log",
}
for name, rel in SPACED_LOGS.items():
    with open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace") as f:
        parsed = dbt.parse(f.read())
    check("modem%s spaced hex survives whole" % name,
          parsed["redactions"] == 0 and parsed["clean_chunks"] == parsed["chunks"],
          (parsed["redactions"], parsed["clean_chunks"], parsed["chunks"]))
    check("modem%s dump cap truncated frames" % name,
          len(parsed["frames"]) == 900 and parsed["truncated_frames"] > 400
          and parsed["dumped_bytes"] < sum(p for _, _, p in parsed["frames"]) // 2,
          (len(parsed["frames"]), parsed["truncated_frames"], parsed["dumped_bytes"]))
    check("modem%s capture duplicates counted" % name, parsed["duplicates"] > 0,
          parsed["duplicates"])

spaced = "\n".join([
    "modem: UICC subscription (0): cause 0xb",
    "modem: DBT frame 3 payload 64",
    "modem: dbt[0..47]: 7f123456 7890abcd 00001111 22223333 44445555 66667777 "
    "88889999 aaaabbbb ccccdddd eeeeffff 00001111 22223333",
    "modem: dbt[48..63]: 44445555 66667777 88889999 aaaabbbb",
])
parsed = dbt.parse(spaced)
check("spaced hex survives whole", parsed["clean_chunks"] == 2 and parsed["redactions"] == 0, parsed)
check("spaced sample milestone", parsed["frames"][0][0] == "subscription", parsed["frames"])

run = subprocess.run([sys.executable, os.path.join(HERE, "troika-dbt.py"),
                      os.path.join(ROOT, LOGS["55"]), os.path.join(ROOT, LOGS["53"])],
                     capture_output=True, text=True)
check("tool compares 55 with 53", run.returncode == 0 and "unknown without modem_b.img" in run.stdout,
      run.stdout[-500:] + run.stderr)

# Volume simulation of the buffered dump (troika_modem_dbt=0, the default since the
# modem69 flood): the real modem67 frame sizes arrive all at once, which is the
# worst case for the buffer, nothing may print before sit_start() returns, and
# the throttled dump after it must stay inside its rate and finish inside a
# 160 s test image. Constants are read from the driver so the test cannot drift
# from the code it proves.
import re

with open(os.path.join(ROOT, "core/drivers/modem/hakios.troika_modem.c")) as f:
    driver = f.read()


def const(name):
    m = re.search(r"#define %s\s+\(?(\d+)u?(?: \* (\d+)u?)?\)?" % name, driver)
    return int(m.group(1)) * int(m.group(2) or 1)


BUF = const("DBT_BUF_BYTES")
MAX_FRAMES = const("DBT_MAX_FRAMES")
RATE = const("DBT_DUMP_BYTES_PER_SEC")
BURST = const("DBT_DUMP_BURST_BYTES")
check("dbt default mode is the buffered one",
      "static int troika_dbt_mode;" in driver and "dbt_dump_allowed = true;" in driver
      and driver.index("sit_start();", driver.index("dbt_dump_allowed")) <
      driver.index("dbt_dump_allowed = true;"))

with open(os.path.join(ROOT, SPACED_LOGS["67"]), encoding="utf-8", errors="replace") as f:
    payloads = [p for _, _, p in dbt.parse(f.read())["frames"]]
stored = []
used = dropped = 0
for plen in payloads:  # every frame arrives before the dump may start
    take = min(plen, 2048)
    if len(stored) < MAX_FRAMES and take <= BUF - used:
        stored.append(take)
        used += take
    else:
        dropped += 1
check("simulation accounts for every modem67 frame",
      len(stored) + dropped == len(payloads), (len(stored), dropped, len(payloads)))
check("simulation buffer cap holds", used <= BUF, used)

# Dump from t=25 s (after sit_start), one slice per 10 ms poll-loop pass, token
# bucket exactly as dbt_dump_slice() does it, whole 48 byte lines except tails.
tokens = 0
last_ms = 0
idx = off = 0
printed_payload = 0
text_by_second = {}
dump_start_ms = 25000
for now_ms in range(dump_start_ms, 160000, 10):
    if last_ms and now_ms > last_ms:
        tokens = min(BURST, tokens + (now_ms - last_ms) * RATE // 1000)
    last_ms = now_ms
    budget = tokens
    while budget and idx < len(stored):
        n = min(stored[idx] - off, budget)
        if n < stored[idx] - off:
            n -= n % 48
        if n == 0:
            break
        # Spaced hex text: about 126 console bytes per 48 payload bytes, plus
        # one header line per frame.
        text = n * 126 // 48 + (90 if off == 0 else 0)
        text_by_second[now_ms // 1000] = text_by_second.get(now_ms // 1000, 0) + text
        printed_payload += n
        off += n
        budget -= n
        if off >= stored[idx]:
            idx += 1
            off = 0
    tokens = budget
    if idx >= len(stored):
        break
check("simulation dump finishes inside the 160 s image",
      idx == len(stored) and printed_payload == used, (idx, len(stored), printed_payload, used))
worst_second = max(text_by_second.values())
check("simulation console rate stays bounded",
      worst_second <= RATE * 126 // 48 + BURST * 126 // 48 + 2000, worst_second)
print("simulation: %d frames stored (%d B), %d dropped, worst console second %d B, "
      "dump done by %d ms" % (len(stored), used, dropped, worst_second, now_ms))

print("FAILURES: %d" % len(failures))
sys.exit(1 if failures else 0)
