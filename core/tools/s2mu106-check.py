#!/usr/bin/env python3
"""The first run's battery lines against what Android showed: docs/troika/BATERIA.md, "Conferência".

The cable is taken to be OUT at the last reading (pulled during the run). Whether the log says "charging" proves
nothing about the sign (the driver derives it from the sign): only the reading without a cable does.
"""
import argparse
import re
import sys

LINE = re.compile(r"s2mu106: (?:now|changed|every 30 s): (\d+)\.(\d\d)%, (\d+) mV, (-?\d+) mA, ")


def check(text, level, millivolts=None):
    """-> (ok, lines to print)"""
    seen = [(int(a) + int(b) / 100, int(mv), int(ma)) for a, b, mv, ma in LINE.findall(text)]
    if not seen:
        return False, ["FALHA: nenhuma leitura s2mu106 no log"]
    ok, out = True, ["%d leituras" % len(seen)]

    def result(good, what):
        nonlocal ok
        ok = ok and good
        out.append(("ok    " if good else "FALHA ") + what)

    percent, mv, _ = seen[0]
    result(abs(percent - level) <= 5, "nível %.2f%%, Android %g%%" % (percent, level))
    result(3400 <= mv <= 4450, "tensão %d mV na faixa de uma célula" % mv)
    if millivolts is not None:
        result(abs(mv - millivolts) <= 150, "tensão %d mV, Android %d mV" % (mv, millivolts))
    last = seen[-1][2]
    if abs(last) <= 10:
        result(False, "sinal: %d mA sem cabo é pouco para decidir" % last)
    else:
        result(last < 0, "sinal: %d mA sem cabo%s" % (last, "" if last < 0 else " (INVERTIDO, ou o cabo não saiu)"))
    return ok, out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("log")
    parser.add_argument("--nivel", type=float, required=True, help="nível no Android, em %%")
    parser.add_argument("--tensao", type=int, help="tensão no Android, em mV")
    args = parser.parse_args()
    with open(args.log, errors="replace") as f:
        ok, out = check(f.read(), args.nivel, args.tensao)
    print("\n".join(out))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
