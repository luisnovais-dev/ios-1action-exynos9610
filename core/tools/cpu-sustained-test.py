#!/usr/bin/env python3
"""cpu-sustained-test.py: the sustained-run reader, on a log written here."""
import importlib.util
import os
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('cpu_sustained', os.path.join(here, 'cpu-sustained.py'))
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

LOG = """\
cpustress: moderate profile, 1200 s of load on 8 threads after 60 s quiet, stopping at 83 C; hottest sensor 41 C
troika_cpu: governor: up to A53 1638 and A73 1898 MHz, the ceiling down from 75 C
troika_cpu: gov: hottest 70 C, ceiling 2, 3 switches; tenths of a second at A53 0 10 40 0 0 0 0, A73 0 10 40 0 0 0 0 0
troika_cpu: 70 C, PLL A53 1638 A73 1898 MHz; cpu0(A73) 1898 MHz 90% cpu4(A53) 1638 MHz 50%
fps: cpu: the render thread 20000 us a frame, 30000 at most, 20 frames, on cpus 0x7f; gpu 13000 us a frame; zc: 0
s2mu106: every 30 s: 90.00%, 4000 mV, -500 mA, not charging; raw VBAT 0x1 CURRENT 0x2 SOC 0x3
troika_cpu: gov: hottest 81 C, ceiling 1, 5 switches; tenths of a second at A53 50 0 0 0 0 0 0, A73 50 0 0 0 0 0 0 0
troika_cpu: 81 C, PLL A53 1053 A73 1456 MHz; cpu0(A73) 1456 MHz 100% cpu4(A53) 1053 MHz 100%
fps: cpu: the render thread 31000 us a frame, 40000 at most, 10 frames, on cpus 0x7f (fb_rt); gpu 13000 us a frame; zc: 0
s2mu106: every 30 s: 89.50%, 3900 mV, -1000 mA, not charging; raw VBAT 0x1 CURRENT 0x2 SOC 0x3
cpustress: stopped (done) after 1200 s of load, hottest sensor 81 C, 123456 chunks checked, 0 wrong results
"""

with tempfile.NamedTemporaryFile('w', suffix='.log', delete=False) as f:
    f.write(LOG)
    path = f.name
try:
    lines = tool.report(tool.read(path))
finally:
    os.unlink(path)
text = '\n'.join(lines)

checks = [
    'up to A53 1638 and A73 1898 MHz',
    '2 periods, hottest 81 C, the ceiling down to 1 at its lowest, 8 switches',
    'A53: 10 s counted',
    '1898 MHz 40%',
    'A73: at its allowed top (1898 MHz) 40% of the counted time',
    'A53: at its allowed top (1638 MHz) 40% of the counted time',
    'render thread: 30 frames, 23.7 ms of CPU a frame',
    'GPU 13.0 ms a frame',
    'battery: 2 readings, 90.00% to 89.50%',
    'consumption: 2.95 W on average off the cable',
    'cpustress: moderate profile, 1200 s planned on 8 threads after 60 s quiet, stopping at 83 C, starting at 41 C',
    'cpustress: stopped (done) after 1200 s, hottest sensor 81 C, 123456 chunks checked, 0 wrong results',
]
for check in checks:
    if check not in text:
        print(f'cpu-sustained-test: missing {check!r} in:\n{text}')
        sys.exit(1)

# a log with nothing in it says what is missing instead of inventing numbers
empty = '\n'.join(tool.report(tool.read(os.devnull)))
for check in ('no governor line', 'no gov lines', 'no frames', 'consumption was not recorded',
              'no cpustress lines'):
    if check not in empty:
        print(f'cpu-sustained-test: an empty log should say {check!r}, got:\n{empty}')
        sys.exit(1)

print('cpu-sustained-test: the reader adds a run up and names what a log does not carry')
