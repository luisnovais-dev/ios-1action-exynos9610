#!/usr/bin/env python3
"""tools/s2mu106-twrp-check.py on made-up captures."""
import importlib.util
import os

spec = importlib.util.spec_from_file_location(
    "c", os.path.join(os.path.dirname(os.path.abspath(__file__)), "s2mu106-twrp-check.py"))
c = importlib.util.module_from_spec(spec)
spec.loader.exec_module(c)

TWRP = """epoch=1767225600
battery/capacity=57
battery/voltage_now=3900000
battery/current_now=-123000
battery/temp=285
battery/status=Discharging
battery/charge_full_design=3500000
battery/cycle_count=412
usb/online=0
"""
IOS = ("[6.4] s2mu106: now: 56.80%, 3880 mV, -210 mA, not charging; raw VBAT 0x1 CURRENT 0x2 SOC 0x3\n"
       "s2mu106: now: battery thermistor raw 330 = 28.40 C\n"
       "s2mu106: cable: out; charger 0x0E 0x0 0x0F 0x80, MUIC 0x4E 0x0\n"
       "s2mu106: now: capcc raw 7000 = 3500000 uAh\n"
       "s2mu106: every 30 s: capcc raw 6990 = 3495000 uAh\n")

ok, out = c.compare(TWRP, IOS, dt_seconds=180)
assert ok, out
assert any("diferença de -0.20 pontos" in line for line in out), out
assert any("termistor no iOS" in line for line in out), out
assert any("ciclos: 412" in line for line in out), out
assert any("CAPCC no iOS" in line and "-5000 µAh" in line for line in out), out

# the level and the voltage far off, and the sign turned round without a cable
assert not c.compare(TWRP, IOS.replace("56.80", "40.00"))[0]
assert not c.compare(TWRP, IOS.replace("3880", "3400"))[0]
assert not c.compare(TWRP, IOS.replace("-210", "210"))[0]
# with the cable in, the sign decides nothing and does not fail the comparison
ok, out = c.compare(TWRP, IOS.replace("-210", "210"), cable="in")
assert ok and any(line.startswith("?") for line in out), out
# a capture in millivolts/milliamps and a missing reading
t = c.twrp_reading("capacity=57\nvoltage_now=3900\ncurrent_now=-123\ntemp=28\n")
assert t["voltage_mv"] == 3900 and t["current_ma"] == -123 and t["temp_c"] == 28
assert not c.compare("nada\n", IOS)[0]
assert not c.compare(TWRP, "nada\n")[0]
print("s2mu106-twrp-check-test: all passed")
