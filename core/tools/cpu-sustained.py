#!/usr/bin/env python3
"""
cpu-sustained.py RUN.log: one sustained governor run, read back from its own log.

The run this reads is the one in docs/troika/CPU.md: troika_cpu=4 with a ceiling, fps_log,
touch_lat=1 and s2mu106=1, the load from cpustress in its known pattern (or the same
gestures repeated), off the cable. The log already carries
everything in one place -- the governor every 5 s (hottest sensor, thermal ceiling, switches,
tenths of a second at each level), the meter line after it (temperature, both PLLs, each core's
measured MHz and busy share), the render thread every second, and the battery every 30 s -- but
nothing added it up, so "sustained" was judged by eye. This adds it up and says what is missing:
a run with no battery lines, or on the cable, has no consumption number, and says so instead of
inventing one. Where the render thread's time went inside the drawing is frames.py's job, on the
same log; this is the clock, the heat and the current around it.
"""
import re
import sys

# the governor's levels, MHz, as in drivers/core/hakios.troika_cpu.c (gov_mhz); level 0 is the boot clock
LEVELS = ([1053, 1456, 1638, 1742, 1846, 1950, 2054],
          [1456, 1768, 1898, 2080, 2184, 2314, 2496, 2600])
NAMES = ('A53', 'A73')

GOVERNOR = re.compile(r'troika_cpu: governor: up to A53 (\d+) and A73 (\d+) MHz, the ceiling down from (\d+) C')
GOV = re.compile(r'troika_cpu: gov: hottest (\d+) C, ceiling (\d+), (\d+) switches; '
                 r'tenths of a second at A53 ([\d ]+), A73 ([\d ]+)')
METER = re.compile(r'troika_cpu: (\d+) C, PLL A53 (\d+) A73 (\d+) MHz;(.*)')
CORE = re.compile(r'cpu(\d+)\((A53|A73)\) (\d+) MHz (\d+)%')
RENDER = re.compile(r'fps: cpu: the render thread (\d+) us a frame, (\d+) at most, (\d+) frames, '
                    r'on cpus (0x[0-9a-f]+|0)(?: \(fb_rt\))?; gpu (\d+) us a frame')
BATTERY = re.compile(r's2mu106: (?:now|changed|every 30 s): ([\d.]+)%, (\d+) mV, (-?\d+) mA, ([^;]+);')
STRESS_START = re.compile(r'cpustress: (moderate|max) profile, (\d+) s of load on (\d+) threads '
                          r'after (\d+) s quiet, stopping at (\d+) C; hottest sensor (\d+|not read)')
STRESS_STOP = re.compile(r'cpustress: stopped \(([^)]+)\) after (\d+) s of load, hottest sensor '
                         r'(\d+|not read)(?: C)?, (\d+) chunks checked, (\d+) wrong results')


def median(values):
    if not values:
        return 0
    values = sorted(values)
    middle = len(values) // 2
    return values[middle] if len(values) % 2 else (values[middle - 1] + values[middle]) / 2


def read(path):
    run = dict(ceiling=None, gov=[], meter=[], render=[], battery=[], stress=None, stress_stop=None)
    with open(path, 'rb') as f:
        for raw in f:
            line = raw.decode('utf-8', 'replace')
            m = GOVERNOR.search(line)
            if m:
                run['ceiling'] = tuple(int(x) for x in m.groups())
                continue
            m = GOV.search(line)
            if m:
                run['gov'].append((int(m.group(1)), int(m.group(2)), int(m.group(3)),
                                   [int(x) for x in m.group(4).split()],
                                   [int(x) for x in m.group(5).split()]))
                continue
            m = METER.search(line)
            if m:
                run['meter'].append((int(m.group(1)), int(m.group(2)), int(m.group(3)),
                                     [(int(c), kind, int(mhz), int(busy))
                                      for c, kind, mhz, busy in CORE.findall(m.group(4))]))
                continue
            m = RENDER.search(line)
            if m:
                run['render'].append(tuple(int(x, 0) for x in m.groups()))
                continue
            m = BATTERY.search(line)
            if m:
                run['battery'].append((float(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4)))
                continue
            m = STRESS_START.search(line)
            if m:
                run['stress'] = (m.group(1), int(m.group(2)), int(m.group(3)),
                                 int(m.group(4)), int(m.group(5)), m.group(6))
                continue
            m = STRESS_STOP.search(line)
            if m:
                run['stress_stop'] = (m.group(1), int(m.group(2)), m.group(3),
                                      int(m.group(4)), int(m.group(5)))
    return run


def report(run):
    out = []
    gov, meter, render, battery = run['gov'], run['meter'], run['render'], run['battery']
    if run['ceiling']:
        out.append(f"governor: up to A53 {run['ceiling'][0]} and A73 {run['ceiling'][1]} MHz, "
                   f"the ceiling down from {run['ceiling'][2]} C")
    else:
        out.append('governor: no governor line in the log, so no ceiling was recorded')
    if gov:
        # each gov line covers the period since the one before it, 5 s at the default troika_cpu_ms
        out.append(f"governor: {len(gov)} periods, hottest {max(g[0] for g in gov)} C, "
                   f"the ceiling down to {min(g[1] for g in gov)} at its lowest, "
                   f"{sum(g[2] for g in gov)} switches in all")
        for i, name in enumerate(NAMES):
            tenths = [0] * len(LEVELS[i])
            for g in gov:
                for level, t in enumerate(g[3 + i][:len(LEVELS[i])]):
                    tenths[level] += t
            total = sum(tenths)
            if total:
                mean = sum(t * mhz for t, mhz in zip(tenths, LEVELS[i])) / total
                share = ', '.join(f'{mhz} MHz {100 * t / total:.0f}%'
                                  for t, mhz in zip(tenths, LEVELS[i]) if t)
                out.append(f'{name}: {total / 10:.0f} s counted, {mean:.0f} MHz on average; {share}')
                if run['ceiling']:
                    # the top the ceiling allowed, not the table's top: 1898/1638 is a run's top too
                    allowed = [level for level, mhz in enumerate(LEVELS[i]) if mhz <= run['ceiling'][i]]
                    if allowed:
                        top = allowed[-1]
                        out.append(f'{name}: at its allowed top ({LEVELS[i][top]} MHz) '
                                   f'{100 * tenths[top] / total:.0f}% of the counted time')
            else:
                out.append(f'{name}: no time counted at any level (the screen was off, or the governor slept)')
        asleep = sum(1 for g in gov if not any(g[3]) and not any(g[4]))
        if asleep:
            out.append(f'governor: {asleep} of {len(gov)} periods counted nothing, which is the screen off')
    else:
        out.append('governor: no gov lines in the log, so the clock over time was not recorded')
    if meter:
        out.append(f"meter: {len(meter)} readings, {min(m[0] for m in meter)} to {max(m[0] for m in meter)} C, "
                   f"PLL A53 {median([m[1] for m in meter]):.0f} MHz and A73 {median([m[2] for m in meter]):.0f} MHz "
                   f"at the median reading")
        for name in NAMES:
            busy = [b for m in meter for _, kind, _, b in m[3] if kind == name]
            if busy:
                out.append(f'{name} cores: {sum(busy) / len(busy):.0f}% busy on average over the readings')
    frames = sum(r[2] for r in render)
    if frames:
        cpu = sum(r[0] * r[2] for r in render) / frames / 1000
        gpu = sum(r[4] * r[2] for r in render) / frames / 1000
        out.append(f'render thread: {frames} frames, {cpu:.1f} ms of CPU a frame on average, '
                   f'{max(r[1] for r in render) / 1000:.1f} ms at most in a second; GPU {gpu:.1f} ms a frame')
        masks = {r[3] for r in render if r[2]}
        out.append(f"render thread: seen on cpu masks {', '.join(hex(m) for m in sorted(masks))}")
    else:
        out.append('render thread: no frames in the log, so the drawing time was not recorded')
    if battery:
        on_cable = [b for b in battery if 'cable' in b[3] or b[3].strip() == 'charging']
        out.append(f"battery: {len(battery)} readings, {battery[0][0]:.2f}% to {battery[-1][0]:.2f}%, "
                   f"{median([b[2] for b in battery]):.0f} mA at the median reading, "
                   f"{min(b[2] for b in battery)} to {max(b[2] for b in battery)} mA")
        if on_cable:
            out.append(f'battery: {len(on_cable)} of the readings were on the cable, and battery current on '
                       f'the cable is not the phone\'s consumption')
        else:
            watts = [b[1] * -b[2] / 1e6 for b in battery if b[2] < 0]
            if watts:
                out.append(f"consumption: {sum(watts) / len(watts):.2f} W on average off the cable, "
                           f"from {len(watts)} readings")
    else:
        out.append('battery: no s2mu106 readings in the log, so consumption was not recorded')
    if run.get('stress'):
        profile, seconds, threads, delay, stop_c, start_c = run['stress']
        out.append(f'cpustress: {profile} profile, {seconds} s planned on {threads} threads '
                   f'after {delay} s quiet, stopping at {stop_c} C, '
                   f'starting at {start_c} C' if start_c != 'not read' else
                   f'cpustress: {profile} profile, {seconds} s planned on {threads} threads '
                   f'after {delay} s quiet, stopping at {stop_c} C, '
                   f'with no temperature reading at the start')
        if run.get('stress_stop'):
            reason, elapsed, hottest, chunks, wrong = run['stress_stop']
            out.append(f'cpustress: stopped ({reason}) after {elapsed} s, '
                       f'hottest sensor {hottest} C, {chunks} chunks checked, '
                       f'{wrong} wrong results' if hottest != 'not read' else
                       f'cpustress: stopped ({reason}) after {elapsed} s, '
                       f'with no temperature reading, {chunks} chunks checked, '
                       f'{wrong} wrong results')
        else:
            out.append('cpustress: no stopped line in the log, so the load was still '
                       'running when the log ended, or it died without saying')
    else:
        out.append('cpustress: no cpustress lines in the log, so the load was not the '
                   'known pattern (gestures, or the program never started)')
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    print('\n'.join(report(read(sys.argv[1]))))


if __name__ == '__main__':
    main()
