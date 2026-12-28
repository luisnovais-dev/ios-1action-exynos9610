#!/usr/bin/env python3
"""tools/s2mu106-check.py on made-up logs."""
import importlib.util
import os

spec = importlib.util.spec_from_file_location("c", os.path.join(os.path.dirname(os.path.abspath(__file__)), "s2mu106-check.py"))
c = importlib.util.module_from_spec(spec)
spec.loader.exec_module(c)


def line(ma, when="every 30 s"):
    return "[1.0] s2mu106: %s: 55.10%%, 3900 mV, %d mA, not charging; raw VBAT 0x1\n" % (when, ma)


assert c.check(line(450, "now") + line(-300, "changed"), 57, 3950)[0]
assert not c.check(line(-450, "now") + line(300), 57)[0]     # the sign turned round
assert not c.check(line(450) + line(3), 57)[0]              # too little to tell
assert not c.check(line(-300), 80)[0]                       # the level is off
assert not c.check(line(-300), 55, 4200)[0]                 # the voltage is off
assert not c.check("nada\n", 55)[0]
print("s2mu106-check-test: all passed")
