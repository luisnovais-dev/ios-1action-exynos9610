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

print("FAILURES: %d" % len(failures))
sys.exit(1 if failures else 0)
