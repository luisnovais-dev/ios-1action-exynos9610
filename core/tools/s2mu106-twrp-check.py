#!/usr/bin/env python3
"""Compare a TWRP power_supply capture with the s2mu106 lines of an iOS boot.

The capture is plain ``key=value`` text read in TWRP (booted by RAM only), one
file of /sys/class/power_supply per line, for example::

    epoch=1767225600
    battery/capacity=57
    battery/voltage_now=3900000
    battery/current_now=-123000
    battery/temp=285
    battery/status=Discharging
    battery/charge_full_design=3500000
    usb/online=0

Units follow the kernel's power_supply ABI: voltage_now and current_now in
microvolts/microamps (a small voltage_now is taken as millivolts, as some
drivers report it), temp in tenths of a degree, charge_* in microamp-hours.
The sign of current_now is whatever the TWRP kernel reports; it is printed
as read and only judged against the iOS reading when the cable is known to
be out, because with the cable in the battery current is not the phone's
consumption and the two boots draw different loads.

Nothing here proves accuracy by itself: it puts the two readings side by
side, with the time between them, so the difference can be explained or not.
docs/troika/BATERIA.md, "Validação contra o TWRP".
"""
import argparse
import re
import sys

IOS_LINE = re.compile(
    r"s2mu106: (now|changed|every 30 s): (\d+)\.(\d\d)%, (\d+) mV, (-?\d+) mA, ([^;]+);")
IOS_CHIP_TEMP = re.compile(r"s2mu106: (?:now|changed|every 30 s): the chip at (-?\d+)\.(\d\d) C")
IOS_CELL_TEMP = re.compile(
    r"s2mu106: (?:now|changed|every 30 s): battery thermistor raw (\d+) = (-?\d+)\.(\d\d) C")
IOS_CABLE = re.compile(r"s2mu106: cable: (in|out); charger 0x0E (0x[0-9a-fA-F]+) 0x0F (0x[0-9a-fA-F]+)")
IOS_CAPCC = re.compile(r"s2mu106: (?:now|changed|every 30 s): capcc raw (-?\d+) = (-?\d+) uAh")


def parse_twrp(text):
    """-> {short key: raw string value}; keys keep their supply prefix too."""
    out = {}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, _, value = line.partition("=")
        key, value = key.strip(), value.strip()
        out[key] = value
        out.setdefault(key.rsplit("/", 1)[-1], value)
    return out


def number(values, *keys):
    for key in keys:
        if key in values:
            try:
                return float(values[key])
            except ValueError:
                return None
    return None


def twrp_reading(text):
    v = parse_twrp(text)
    voltage = number(v, "voltage_now")
    if voltage is not None and voltage > 10000:      # microvolts
        voltage /= 1000.0
    current = number(v, "current_now")
    if current is not None and abs(current) > 10000:  # microamps
        current /= 1000.0
    temp = number(v, "temp")
    if temp is not None and abs(temp) > 200:         # tenths of a degree
        temp /= 10.0
    charge_full = number(v, "charge_full", "charge_full_design")
    if charge_full is not None and charge_full > 100000:  # microamp-hours
        charge_full /= 1000.0
    return {
        "epoch": number(v, "epoch"),
        "capacity": number(v, "capacity"),
        "voltage_mv": voltage,
        "current_ma": current,
        "temp_c": temp,
        "status": v.get("status"),
        "charge_counter_uah": number(v, "charge_counter"),
        "charge_full_mah": charge_full,
        "cycle_count": number(v, "cycle_count"),
        "raw": v,
    }


def ios_readings(text):
    readings = []
    for m in IOS_LINE.finditer(text):
        readings.append({
            "when": m.group(1),
            "capacity": int(m.group(2)) + int(m.group(3)) / 100.0,
            "voltage_mv": float(m.group(4)),
            "current_ma": float(m.group(5)),
            "status": m.group(6).strip(),
        })
    chip = IOS_CHIP_TEMP.search(text)
    cell = IOS_CELL_TEMP.search(text)
    cable = IOS_CABLE.search(text)
    capcc = IOS_CAPCC.findall(text)
    return readings, {
        "chip_temp_c": (int(chip.group(1)) + int(chip.group(2)) / 100.0) if chip else None,
        "cell_temp_c": (int(cell.group(2)) + int(cell.group(3)) / 100.0) if cell else None,
        "cell_raw": int(cell.group(1)) if cell else None,
        "cable": cable.group(1) if cable else None,
        "capcc": [(int(a), int(b)) for a, b in capcc],
    }


def fmt(value, unit="", digits=2):
    return "não lido" if value is None else "%.*f%s" % (digits, value, unit)


def compare(twrp_text, ios_text, dt_seconds=None, cable=None, ios_index=0,
            level_tolerance=5.0, voltage_tolerance_mv=150.0):
    """-> (ok, lines). ok is False only on a difference the tolerances reject
    or on a reading that is missing; an undecidable sign is said, not failed."""
    t = twrp_reading(twrp_text)
    readings, extra = ios_readings(ios_text)
    if not readings:
        return False, ["FALHA: nenhuma leitura s2mu106 no log do iOS"]
    if t["capacity"] is None and t["voltage_mv"] is None:
        return False, ["FALHA: captura do TWRP sem capacity nem voltage_now"]
    ios = readings[min(ios_index, len(readings) - 1)] if ios_index >= 0 else readings[-1]
    cable = cable or extra["cable"]
    ok, out = True, []

    def result(good, what):
        nonlocal ok
        if good is None:
            out.append("?     " + what)
        else:
            ok = ok and good
            out.append(("ok    " if good else "FALHA ") + what)

    out.append("TWRP: nível %s, tensão %s, corrente %s, temperatura da célula %s, estado %s"
               % (fmt(t["capacity"], "%", 0), fmt(t["voltage_mv"], " mV", 0),
                  fmt(t["current_ma"], " mA", 0), fmt(t["temp_c"], " °C", 1),
                  t["status"] or "não lido"))
    out.append("iOS (%s): nível %s, tensão %s, corrente %s, estado %s; cabo %s"
               % (ios["when"], fmt(ios["capacity"], "%"), fmt(ios["voltage_mv"], " mV", 0),
                  fmt(ios["current_ma"], " mA", 0), ios["status"], cable or "não sabido"))
    if dt_seconds is not None:
        out.append("tempo entre as leituras: %g s" % dt_seconds)
    if t["capacity"] is not None:
        diff = ios["capacity"] - t["capacity"]
        result(abs(diff) <= level_tolerance,
               "nível: diferença de %+.2f pontos (tolerância %g)" % (diff, level_tolerance))
        if dt_seconds and t["charge_full_mah"] and t["current_ma"] is not None:
            # charge that left (or entered) between the readings, at the mean
            # of the two currents: an order of magnitude, not a correction
            mean_ma = (t["current_ma"] + ios["current_ma"]) / 2.0
            expected = mean_ma * dt_seconds / 3600.0 / t["charge_full_mah"] * 100.0
            out.append("      pela corrente média de %+.0f mA em %g s e capacidade de %g mAh, "
                       "o nível andaria cerca de %+.3f pontos no intervalo"
                       % (mean_ma, dt_seconds, t["charge_full_mah"], expected))
    if t["voltage_mv"] is not None:
        diff = ios["voltage_mv"] - t["voltage_mv"]
        result(abs(diff) <= voltage_tolerance_mv,
               "tensão: diferença de %+.0f mV (tolerância %g mV; a carga de cada boot move a tensão)"
               % (diff, voltage_tolerance_mv))
    if cable == "out":
        if abs(ios["current_ma"]) <= 10:
            result(None, "sinal: %+.0f mA sem cabo é pouco para decidir" % ios["current_ma"])
        else:
            result(ios["current_ma"] < 0,
                   "sinal: %+.0f mA sem cabo%s"
                   % (ios["current_ma"], "" if ios["current_ma"] < 0 else " (INVERTIDO, ou o cabo não saiu)"))
    else:
        result(None, "sinal: com o cabo dentro, a corrente da bateria não é o consumo; "
                     "o sinal só se decide sem cabo")
    if t["temp_c"] is not None and extra["cell_temp_c"] is not None:
        out.append("temperatura da célula: TWRP %s, termistor no iOS %s (raw %s), diferença de %+.1f °C"
                   % (fmt(t["temp_c"], " °C", 1), fmt(extra["cell_temp_c"], " °C", 1),
                      extra["cell_raw"], extra["cell_temp_c"] - t["temp_c"]))
    elif t["temp_c"] is not None and extra["chip_temp_c"] is not None:
        out.append("temperatura: TWRP %s é a da célula; %s no iOS é a do chip S2MU106, "
                   "não são a mesma coisa" % (fmt(t["temp_c"], " °C", 1), fmt(extra["chip_temp_c"], " °C", 1)))
    if extra["capcc"]:
        first, last = extra["capcc"][0], extra["capcc"][-1]
        out.append("CAPCC no iOS: cru %d (%d µAh) na primeira leitura, cru %d (%d µAh) na última, "
                   "variação de %+d µAh no boot; se ele acumula carga ou estima a capacidade cheia "
                   "ainda não se sabe" % (first[0], first[1], last[0], last[1], last[1] - first[1]))
    for key, label in (("charge_counter_uah", "charge_counter (µAh)"),
                       ("charge_full_mah", "capacidade cheia (mAh)"),
                       ("cycle_count", "ciclos")):
        if t[key] is not None:
            out.append("TWRP informa %s: %g" % (label, t[key]))
    return ok, out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("twrp", help="captura key=value do /sys/class/power_supply no TWRP")
    parser.add_argument("ios", help="log do boot do iOS com as linhas s2mu106:")
    parser.add_argument("--dt", type=float, help="segundos entre a leitura do TWRP e a do iOS")
    parser.add_argument("--cabo", choices=("in", "out"), help="cabo na leitura do iOS")
    parser.add_argument("--ios-ultima", action="store_true", help="comparar com a última leitura do iOS")
    args = parser.parse_args()
    with open(args.twrp, errors="replace") as f:
        twrp_text = f.read()
    with open(args.ios, errors="replace") as f:
        ios_text = f.read()
    ok, out = compare(twrp_text, ios_text, dt_seconds=args.dt, cable=args.cabo,
                      ios_index=-1 if args.ios_ultima else 0)
    print("\n".join(out))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
