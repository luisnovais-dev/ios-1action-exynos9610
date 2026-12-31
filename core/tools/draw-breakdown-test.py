#!/usr/bin/env python3
"""draw-breakdown-test.py: the drawing-time reader, on a log written here."""
import importlib.util
import os
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('draw_breakdown', os.path.join(here, 'draw-breakdown.py'))
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

# two cumulative summaries: the window between them is 200 frames of 31 ms, split
# 4 attach, 6 flush, 2 wait, 3 readback and 16 the rest
LOG = """\
troika_cpu: governor: up to A53 1638 and A73 1898 MHz, the ceiling down from 75 C
troika_cpu: gov: hottest 70 C, ceiling 2, 3 switches; tenths of a second at A53 0 10 40 0 0 0 0, A73 0 10 40 0 0 0 0 0
troika_cpu: 70 C, PLL A53 1638 A73 1898 MHz; cpu0(A73) 1898 MHz 90% cpu4(A53) 1638 MHz 50%
a50_tmu: 0=65.0 1=66.0 2=70.0 degrees; hottest 70.0
fps: 20 presented, 20 drawn, 20 flips, 0 lost, 0 held; drawing 1000 us a frame, 2000 at most; waiting for the flip before 500 us, 900 at most; 55 refreshes; 0 partial; 55 refresh notifications sent; 0 from the surface before, 0 not done by the GPU; flip
fps: 0 refreshes missed while moving, the longest gap 40.0 ms; zc: 0 in place, 0 copied, 0 into the one shown; gpu: 40% busy, 13000 us a frame shown, 20 jobs (13000 us each, 100 us queued), 1053 MHz (mali_gov), 2 switches, G3D 65 C
fps: cpu: the render thread 31000 us a frame, 40000 at most, 20 frames, on cpus 0x7f (fb_rt); gpu 13000 us a frame; zc: 0 surfaces in turn
hakios-gl: after 200 frames: 300 calls, 146 draws and 9000 triangles a frame on average; the most in one: 400 calls, 12000 triangles; 20000 us a frame, of which 4000 handing the commands on, 1000 waiting for the picture to be drawn and 2000 copying it out, and before each 3000 making textures of IOSurfaces; 10 IOSurfaces were the textures' memory, 2 had to be copied; 5 shaders, 3 programs; biggest texture 1080 x 2520; 0 errors; 0 frames paced, not waited for
hakios-gl: after 400 frames: 300 calls, 146 draws and 9000 triangles a frame on average; the most in one: 400 calls, 12000 triangles; 25500 us a frame, of which 5000 handing the commands on, 1500 waiting for the picture to be drawn and 2500 copying it out, and before each 3500 making textures of IOSurfaces; 10 IOSurfaces were the textures' memory, 2 had to be copied; 5 shaders, 3 programs; biggest texture 1080 x 2520; 0 errors; 0 frames paced, not waited for
hakios-prof: 4000 samples of the drawing thread on a processor, in 8000 looks:
hakios-prof: 50.0% libOSMesa.8.dylib+0x1000(panfrost_draw) <- libhakios.gl.dylib+0x2000(glDrawArrays)
hakios-prof: 25.0% libhakios.gl.dylib+0x3000(surface_to_texture)
tl: g 1 began 1000000 ended 1031000 146 cpu 1
tl: s 1 at 1032000
tl: v 1 ready 1045000 shown 1046000 done 1047000
tl: g 2 began 1046000 ended 1077000 146 cpu 5
tl: s 2 at 1078000
tl: v 2 ready 1091000 shown 1092000 done 1093000
s2mu106: every 30 s: 90.00%, 4000 mV, -500 mA, not charging; raw VBAT 0x1
s2mu106: every 30 s: 89.50%, 3900 mV, -1000 mA, not charging; raw VBAT 0x1
"""

with tempfile.NamedTemporaryFile('w', suffix='.log', delete=False) as f:
    f.write(LOG)
    path = f.name
try:
    text = '\n'.join(tool.report(tool.read([path])))
finally:
    os.unlink(path)

checks = [
    'render thread: 20 frames, 31.0 ms of CPU a frame',
    'GPU 13.0 ms a frame',
    'window server, frames 200 to 400: 31.0 ms a frame, of which 4.0 making textures of IOSurfaces, '
    '6.0 handing commands on, 2.0 waiting for the picture, 3.0 copying it out and 16.0 the rest',
    '146 draws a frame',
    'glprof: 4000 samples on a processor in 8000 looks (50% of looks found it running)',
    '50.0% libOSMesa.8.dylib+0x1000(panfrost_draw)',
    'stages (touch_lat=1): 1 frame steps in movement; draw 31.0 ms, GPU after hand-over 13.0 ms, '
    'idle before the draw 1.0 ms, copy 1.0 ms',
    '100% of those frames ended drawing on a small core',
    'governor: 1 periods, hottest 70 C',
    'temperature: hottest sensor 70.0 to 70.0 C',
    'consumption: 2.95 W on average off the cable',
]
for check in checks:
    if check not in text:
        print(f'draw-breakdown-test: missing {check!r} in:\n{text}')
        sys.exit(1)

empty = '\n'.join(tool.report(tool.read([os.devnull])))
for check in ('fps_log=1', 'glprof=500', 'touch_lat=1', 'consumption was not recorded'):
    if check not in empty:
        print(f'draw-breakdown-test: an empty log should say {check!r}, got:\n{empty}')
        sys.exit(1)

print('draw-breakdown-test: the reader splits the drawing time and names what a log does not carry')
