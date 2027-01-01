#!/usr/bin/env python3
"""The stepped thermal curves of hakios.troika_cpu.c: curve 0 unchanged, 1 to 3 towards Android's.

Reads the thresholds out of the driver source and checks the shape docs/troika/CPU.md
promises: each step starts lowering the ceiling at 83 C (the Android big-cluster
control temperature of this phone), the safe level and the boot clocks only move
later, and nothing but 1, 2 or 3 leaves curve 0.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "drivers", "core", "hakios.troika_cpu.c")
src = open(SRC).read()

failures = []


def check(name, ok, detail=""):
    print("%s %s%s" % ("ok  " if ok else "FAIL", name, (" -- " + detail) if detail and not ok else ""))
    if not ok:
        failures.append(name)


curves = {}
for m in re.finditer(r"curve == (\d)\) \{\s+hot_c = (\d+);\s+safe_c = (\d+);\s+boot_c = (\d+);", src):
    curves[int(m.group(1))] = tuple(int(m.group(i)) for i in (2, 3, 4))

check("curves 1, 2 and 3 are in the driver", sorted(curves) == [1, 2, 3], str(curves))
check("curve 1 is 83/88/93", curves.get(1) == (83, 88, 93), str(curves.get(1)))
check("curve 2 is 83/90/97", curves.get(2) == (83, 90, 97), str(curves.get(2)))
check("curve 3 is 83/95/105", curves.get(3) == (83, 95, 105), str(curves.get(3)))
check("every step starts at 83, the Android control temperature",
      all(c[0] == 83 for c in curves.values()))
check("safe and boot only move later, step by step",
      all(curves[n][1] < curves[n + 1][1] and curves[n][2] < curves[n + 1][2] for n in (1, 2)))
check("start < safe < boot in every curve", all(c[0] < c[1] < c[2] for c in curves.values()))
check("curve 0 keeps the 80/83 caps of the curve in use",
      "safe_c = hot_c + 5 < 80 ? hot_c + 5 : 80;" in src
      and "boot_c = hot_c + 8 < 83 ? hot_c + 8 : 83;" in src)
check("anything else falls back to curve 0", "curve = 0;" in src)
check("the boot-arg is read", 'PE_parse_boot_argn("troika_thermal_curve"' in src)

if failures:
    sys.exit("thermal-curve-test: %d FAILED" % len(failures))
print("thermal-curve-test: all passed")
