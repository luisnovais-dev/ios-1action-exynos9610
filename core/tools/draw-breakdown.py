#!/usr/bin/env python3
"""
draw-breakdown.py RUN.log [MORE.log ...]: where the drawing thread's time went, in one log.

The pieces already existed, in separate lines and separate tools: fps_log's render-thread CPU a
frame and the GPU's time (MiniIOMobileFramebuffer.cpp), the window server's own phases in eagl.c's
cumulative "hakios-gl: after N frames" summary, glprof's sampled stacks ("hakios-prof:"), the
touch_lat=1 stages frames.py separates (draw, GPU, idle before, copy), and around them the
governor, the hottest sensor and the battery. Nothing joined them, so "about 31 ms of CPU a frame"
could not be split. This joins them and says what a log does not carry instead of inventing it.

The summary's averages are cumulative since boot, so consecutive summaries are differenced into
windows: a window is what changed between two of them, which is how a repeated scene is read --
run the scene, and the windows it covers are the scene's, not the boot's. The phases do not have
to add up to the frame: what is left is the draw calls themselves and everything not timed, and it
is printed as the rest, never hidden. glprof samples only while the thread is on a processor, so
its shares are of CPU time, not of the frame's wall time; a run with glprof perturbs the timing,
so the scene is run once without it for the times and once with it for the stacks, and the two
render-thread figures are compared before either is believed. docs/troika/CPU.md has the scene.
"""
import re
import sys

RENDER = re.compile(r'fps: cpu: the render thread (\d+) us a frame, (\d+) at most, (\d+) frames, '
                    r'on cpus (0x[0-9a-f]+|0)(?: \(fb_rt\))?; gpu (\d+) us a frame')
PRESENTED = re.compile(r'fps: (\d+) presented, (\d+) drawn, .*drawing (\d+) us a frame, (\d+) at most; '
                       r'waiting for the flip before (\d+) us')
GPU = re.compile(r'gpu: (?:none; )?(\d+)% busy, (\d+) us a frame shown, (\d+) jobs .*?(\d+) MHz.*G3D (-?\d+) C')
SUMMARY = re.compile(r'hakios-gl: after (\d+) frames: (\d+) calls, (\d+) draws and (\d+) triangles a frame '
                     r'on average; the most in one: \d+ calls, \d+ triangles; (\d+) us a frame, of which '
                     r'(\d+) handing the commands on, (\d+) waiting for the picture to be drawn and (\d+) '
                     r'copying it out, and before each (\d+) making textures of IOSurfaces')
PROF_HEAD = re.compile(r'hakios-prof: (\d+) samples of the drawing thread on a processor, in (\d+) looks:')
PROF_LINE = re.compile(r'hakios-prof: ([\d.]+)% (\S+)')
GOV = re.compile(r'troika_cpu: gov: hottest (\d+) C, ceiling (\d+), (\d+) switches;')
METER = re.compile(r'troika_cpu: (\d+) C, PLL A53 (\d+) A73 (\d+) MHz;')
BATTERY = re.compile(r's2mu106: (?:now|changed|every 30 s): ([\d.]+)%, (\d+) mV, (-?\d+) mA, ([^;]+);')
TMU = re.compile(r'a50_tmu: .*hottest ([\d.]+)')


def median(values):
    if not values:
        return 0
    values = sorted(values)
    middle = len(values) // 2
    return values[middle] if len(values) % 2 else (values[middle - 1] + values[middle]) / 2


def read(paths):
    run = dict(render=[], presented=[], gpu=[], summary=[], prof=[], gov=[], meter=[], battery=[],
               tmu=[], frames=[], swaps={}, shows={})
    seen_tl = set()
    prof_taken = None
    for path in paths:
        with open(path, 'rb') as f:
            for raw in f:
                line = raw.decode('utf-8', 'replace')
                m = RENDER.search(line)
                if m:
                    run['render'].append(tuple(int(x, 0) for x in m.groups()))
                    continue
                m = PRESENTED.search(line)
                if m:
                    run['presented'].append(tuple(int(x) for x in m.groups()))
                    continue
                m = GPU.search(line)
                if m and 'fps:' in line:
                    run['gpu'].append(tuple(int(x) for x in m.groups()))
                    continue
                m = SUMMARY.search(line)
                if m:
                    run['summary'].append(tuple(int(x) for x in m.groups()))
                    continue
                m = PROF_HEAD.search(line)
                if m:
                    prof_taken = int(m.group(1))
                    run['prof'].append([prof_taken, int(m.group(2)), []])
                    continue
                m = PROF_LINE.search(line)
                if m and run['prof']:
                    run['prof'][-1][2].append((float(m.group(1)), m.group(2)))
                    continue
                m = GOV.search(line)
                if m:
                    run['gov'].append(tuple(int(x) for x in m.groups()))
                    continue
                m = METER.search(line)
                if m:
                    run['meter'].append(tuple(int(x) for x in m.groups()))
                    continue
                m = BATTERY.search(line)
                if m:
                    run['battery'].append((float(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4)))
                    continue
                m = TMU.search(line)
                if m:
                    run['tmu'].append(float(m.group(1)))
                    continue
                at = line.find('tl: ')
                if at >= 0:
                    tl = line[at:].strip()
                    if tl in seen_tl:
                        continue
                    seen_tl.add(tl)
                    w = tl.split()
                    try:
                        if w[1] == 'g' and len(w) >= 8:
                            run['frames'].append((int(w[4]), int(w[6]), int(w[7]),
                                                   int(w[9]) if len(w) >= 10 and w[8] == 'cpu' else -1))
                        elif w[1] == 's' and len(w) >= 5:
                            run['swaps'][int(w[2])] = int(w[4])
                        elif w[1] == 'v' and len(w) >= 9:
                            run['shows'][int(w[2])] = (int(w[4]), int(w[6]), int(w[8]))
                    except (ValueError, IndexError):
                        pass
    return run


def report(run, small_from=4):
    out = []
    render, presented, gpu = run['render'], run['presented'], run['gpu']
    frames = sum(r[2] for r in render)
    if frames:
        cpu = sum(r[0] * r[2] for r in render) / frames / 1000
        gpu_ms = sum(r[4] * r[2] for r in render) / frames / 1000
        masks = sorted({r[3] for r in render if r[2]})
        out.append(f'render thread: {frames} frames, {cpu:.1f} ms of CPU a frame on average, '
                   f'{max(r[1] for r in render) / 1000:.1f} ms at most in a second, '
                   f'on cpu masks {", ".join(hex(m) for m in masks)}; GPU {gpu_ms:.1f} ms a frame')
    else:
        out.append('render thread: no fps_log cpu lines, so the drawing CPU a frame was not recorded '
                   '(fps_log=1)')
    shown = sum(p[1] for p in presented)
    if shown:
        draw = sum(p[2] * p[1] for p in presented) / shown / 1000
        wait = sum(p[4] * p[1] for p in presented) / shown / 1000
        out.append(f'display: {shown} frames drawn, {draw:.1f} ms drawing a frame on average in the '
                   f'display driver, {wait:.1f} ms waiting for the flip before it')
    if gpu:
        busy = [g for g in gpu if g[2]]
        if busy:
            out.append(f'GPU: {median([g[0] for g in busy]):.0f}% busy at the median second with jobs, '
                       f'{median([g[3] for g in busy]):.0f} MHz, G3D {max(g[4] for g in gpu)} C at most')

    summary = run['summary']
    if len(summary) >= 2:
        # cumulative averages differenced: (frames, calls, draws, triangles, frame, flush, wait,
        # readback, attach), each average times its frame count, window by window
        for before, after in zip(summary, summary[1:]):
            n = after[0] - before[0]
            if n <= 0:
                continue
            per = [((after[i] * after[0] - before[i] * before[0]) / n) / 1000 for i in range(4, 9)]
            frame, flush, wait, readback, attach = per
            rest = frame - (flush + wait + readback + attach)
            draws = (after[2] * after[0] - before[2] * before[0]) / n
            out.append(f'window server, frames {before[0]} to {after[0]}: {frame:.1f} ms a frame, of which '
                       f'{attach:.1f} making textures of IOSurfaces, {flush:.1f} handing commands on, '
                       f'{wait:.1f} waiting for the picture, {readback:.1f} copying it out and '
                       f'{rest:.1f} the rest (the draw calls and the untimed); {draws:.0f} draws a frame')
    elif summary:
        s = summary[0]
        out.append(f'window server: one summary only ({s[0]} frames, {s[4] / 1000:.1f} ms a frame), so no '
                   f'window can be differenced; the scene needs two summaries around it')
    else:
        out.append('window server: no hakios-gl summaries, so its phases were not recorded '
                   '(the GL path; with metal=2 this line does not exist)')

    prof = run['prof']
    if prof:
        taken = sum(p[0] for p in prof)
        looks = sum(p[1] for p in prof)
        shares = {}
        for samples, _, lines in prof:
            for pct, where in lines:
                shares[where] = shares.get(where, 0) + pct * samples
        out.append(f'glprof: {taken} samples on a processor in {looks} looks '
                   f'({100 * taken / looks:.0f}% of looks found it running); shares of its CPU time:')
        for where, weighted in sorted(shares.items(), key=lambda kv: -kv[1])[:10]:
            out.append(f'  {weighted / taken:.1f}% {where}')
    else:
        out.append('glprof: no samples, so where inside the drawing the CPU went was not recorded '
                   '(glprof=500 in its own run of the same scene)')

    timeline = []
    drawn = sorted(run['frames'], key=lambda f: f[1])
    for sid in sorted(run['shows']):
        if sid not in run['swaps']:
            continue
        swap = run['swaps'][sid]
        before = [f for f in drawn if f[1] <= swap]
        if not before:
            continue
        began, ended, draws, cpu = before[-1]
        ready, shown_at, done = run['shows'][sid]
        timeline.append((began, ended, draws, cpu, swap, ready, shown_at, done))
    timeline.sort(key=lambda f: f[7])
    moving = [(b, a) for a, b in zip(timeline, timeline[1:]) if 0 < b[7] - a[7] < 100000]
    if moving:
        def mean(values):
            return sum(values) / len(values) / 1000 if values else 0
        out.append(f'stages (touch_lat=1): {len(moving)} frame steps in movement; draw '
                   f'{mean([b[1] - b[0] for b, a in moving]):.1f} ms, GPU after hand-over '
                   f'{mean([b[5] - b[4] for b, a in moving]):.1f} ms, idle before the draw '
                   f'{mean([b[0] - a[5] for b, a in moving]):.1f} ms, copy '
                   f'{mean([b[7] - b[6] for b, a in moving]):.1f} ms')
        known = [b for b, a in moving if b[3] >= 0]
        if known:
            out.append(f'stages: {100 * sum(b[3] >= small_from for b in known) / len(known):.0f}% of those '
                       f'frames ended drawing on a small core (cpu {small_from} and up)')
    else:
        out.append('stages: no touch_lat=1 frame stages in movement, so draw/GPU/idle/copy were not '
                   'separated (touch_lat=1)')

    gov, meter, battery, tmu = run['gov'], run['meter'], run['battery'], run['tmu']
    if gov:
        out.append(f'governor: {len(gov)} periods, hottest {max(g[0] for g in gov)} C, ceiling down to '
                   f'{min(g[1] for g in gov)} at its lowest, {sum(g[2] for g in gov)} switches')
    if meter:
        out.append(f'clocks: PLL A53 {median([m[1] for m in meter]):.0f} MHz and A73 '
                   f'{median([m[2] for m in meter]):.0f} MHz at the median reading, '
                   f'{min(m[0] for m in meter)} to {max(m[0] for m in meter)} C')
    if tmu:
        out.append(f'temperature: hottest sensor {min(tmu):.1f} to {max(tmu):.1f} C in the log')
    if battery:
        on_cable = [b for b in battery if 'cable' in b[3] or b[3].strip() == 'charging']
        out.append(f'battery: {len(battery)} readings, {battery[0][0]:.2f}% to {battery[-1][0]:.2f}%, '
                   f'{median([b[2] for b in battery]):.0f} mA at the median reading')
        if on_cable:
            out.append(f'battery: {len(on_cable)} readings were on the cable, and battery current on '
                       f'the cable is not the phone\'s consumption')
        else:
            watts = [b[1] * -b[2] / 1e6 for b in battery if b[2] < 0]
            if watts:
                out.append(f'consumption: {sum(watts) / len(watts):.2f} W on average off the cable, '
                           f'from {len(watts)} readings')
    else:
        out.append('battery: no s2mu106 readings, so consumption was not recorded (s2mu106=1)')
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    small_from = 4
    for a in sys.argv[1:]:
        if a.startswith('--small-from='):
            small_from = int(a.split('=', 1)[1])
    if not args:
        sys.exit(__doc__)
    print('\n'.join(report(read(args), small_from)))


if __name__ == '__main__':
    main()
