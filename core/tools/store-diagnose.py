#!/usr/bin/env python3
"""Classify where an App Store / Apple Account attempt stopped, from a device log.

Stage 1 of docs/troika/FAIRPLAY-APPSTORE.md: before building anything, reproduce
the S9+/Note9 diagnosis on the troika and learn which layer fails first. This
tool reads a captured log (USB console, ramoops, unified log export), redacts
identifiers, and reports the furthest layer the log shows evidence for:

  network -> bag -> anisette -> login -> catalog -> download -> fairplay
  icloud is reported separately: login, qualification and sync are distinct.

It never prints a raw line that carries an e-mail, a UUID, a token-like blob or
a long hex identifier; matched evidence is shown redacted. Read-only: it opens
files, writes nothing, talks to no network.

usage: tools/store-diagnose.py LOG [LOG...]     exit 0; exit 2 on unreadable input
"""
import re
import sys

# Evidence patterns per layer. A layer counts as reached when a line matches;
# a failure marker on the same layer is reported as where it stopped.
LAYERS = [
    ("network", [r"\ben0\b.*\b(inet|dhcp|up)\b", r"Wi-?Fi.*(joined|connected|associated)",
                 r"NWPath.*satisfied", r"dns.*(resolved|answer)"]),
    ("bag", [r"bag\.itunes\.apple\.com", r"init\.itunes\.apple\.com", r"\bbag\b.*\b200\b",
             r"storefront.*(loaded|changed)", r"BAG FETCH", r"x-set-apple-store-front",
             r"ios-appstore\.jetpack", r"task \d+ COMPLETED status 200"]),
    ("anisette", [r"anisette", r"X-Apple-I-MD", r"ADI.*(provision|otp|mid)", r"machineID"]),
    ("login", [r"GSA.*(auth|login)", r"appleid.*(auth|sign)", r"AKAppleIDSession",
               r"two.factor|2FA|trusted device", r"accountsd.*(authenticated|signed in)"]),
    ("catalog", [r"AppStore.*(today|search|charts)", r"catalog.*(loaded|200)",
                 r"mzstore.*(search|lookup)", r"software.*lookup.*200"]),
    ("download", [r"appstored.*(download|install)", r"installd.*(install|staged)",
                  r"ASD.*(download|progress)", r"\.ipa\b.*(downloaded|installed)"]),
    ("fairplay", [r"fairplayd", r"FairPlayIOKit", r"cryptid", r"sinf|SC_Info",
                  r"code signature.*(invalid|failed)", r"AMSFairPlayGetDeviceType",
                  r"NSCocoaErrorDomain 4099", r"Service only ran for 0 seconds"]),
]
ICLOUD = [
    ("login", [r"iCloud.*(signed in|login)", r"CKAccount.*(available|signed)"]),
    ("qualification", [r"Absinthe|NAC.*(qualif|sign)", r"account.*qualification"]),
    ("sync", [r"bird.*(sync|upload|download)", r"CloudKit.*(fetch|push|sync)",
              r"fileproviderd.*(sync|materializ)"]),
    ("push", [r"apsd.*(token|connected)", r"push token", r"copyTokenForDomain"]),
]
FAIRPLAY_LOOKUP_FAILURE = re.compile(
    r"failed lookup:\s*name\s*=\s*com\.apple\.fairplayd(?:\.versioned)?\b.*No such process", re.I)
FAILURE = re.compile(r"(error|failed|failure|cannot connect|timed out|timeout|denied|"
                     r"invalid|missing|unavailable|refused|\(null\)|exited|interrupted|"
                     r"only ran for 0 seconds|\b403\b|\b400\b|\b401\b)", re.I)

REDACTIONS = [
    (re.compile(r"[\w.+-]+@[\w-]+\.[\w.]+"), "<email>"),
    (re.compile(r"\b[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\b"), "<uuid>"),
    (re.compile(r"\b[0-9a-fA-F]{32,}\b"), "<hex>"),
    (re.compile(r"\b[A-Za-z0-9+/=_-]{40,}\b"), "<token>"),
    (re.compile(r"\b(?:\d{1,3}\.){3}\d{1,3}\b"), "<ip>"),
    (re.compile(r"\b(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}\b"), "<mac>"),
    (re.compile(r"\b\d{15}\b"), "<imei>"),
    (re.compile(r"(?i)\b(serial|guid|storefront)[=:\s]+[A-Za-z0-9-]{6,}"), r"\1=<redacted>"),
]


def redact(line):
    for pattern, replacement in REDACTIONS:
        line = pattern.sub(replacement, line)
    return line.strip()


def scan(lines, layers):
    """Return {layer: (hits, failures, first_redacted_evidence)}."""
    out = {}
    for name, patterns in layers:
        compiled = [re.compile(p, re.I) for p in patterns]
        hits = failures = 0
        evidence = None
        for line in lines:
            if any(p.search(line) for p in compiled):
                hits += 1
                if FAILURE.search(line):
                    failures += 1
                if evidence is None or (FAILURE.search(line) and not FAILURE.search(evidence)):
                    evidence = redact(line)[:160]
        out[name] = (hits, failures, evidence)
    return out


def fairplay_lookup_failures(lines):
    """Count launchd lookups for fairplayd that found no such process.

    Measured on the troika (2026-12-28): AppStore, promotedcontent and
    amsengagementd ask for com.apple.fairplayd(.versioned), launchd answers
    'No such process', and the catalog is never requested. That is the
    fairplay layer failing before the catalog, even when no bag line was
    captured.
    """
    return sum(1 for line in lines if FAIRPLAY_LOOKUP_FAILURE.search(line))


def report(lines):
    store = scan(lines, LAYERS)
    icloud = scan(lines, ICLOUD)
    reached = [name for name, (hits, _, _) in store.items() if hits]
    stopped = None
    for name, (hits, failures, _) in store.items():
        if hits and failures == hits:
            stopped = name
            break
    print("store layers (evidence lines / failure lines):")
    for name, (hits, failures, evidence) in store.items():
        mark = "reached" if hits else "no evidence"
        print(f"  {name:<10} {mark:<12} {hits}/{failures}")
        if evidence:
            print(f"             e.g. {evidence}")
    print("icloud (login, qualification, sync and push are separate):")
    for name, (hits, failures, evidence) in icloud.items():
        mark = "reached" if hits else "no evidence"
        print(f"  {name:<14} {mark:<12} {hits}/{failures}")
        if evidence:
            print(f"               e.g. {evidence}")
    lookup_dead = fairplay_lookup_failures(lines) > 0 and store["catalog"][0] == 0
    signing_dead = store["fairplay"][1] > 0 and store["bag"][0] > 0 and store["catalog"][0] == 0
    if lookup_dead:
        print(f"verdict: fairplay lookup failing ({fairplay_lookup_failures(lines)}x 'failed lookup: "
              "name = com.apple.fairplayd(.versioned) ... No such process'), catalog never requested")
        print("         (the troika 2026-12-28 shape: fairplay layer fails before the catalog; "
              "Cannot Connect in the Apps tab)")
    elif signing_dead:
        print("verdict: bag reached, signing daemon dying, catalog content never requested")
        print("         (the upstream 16.5 shape: fairplayd.H2 exits, XPC 4099, Cannot Connect)")
    elif stopped:
        print(f"verdict: stopped at {stopped} (every evidence line there is a failure)")
    elif reached:
        print(f"verdict: furthest layer with evidence: {reached[-1]}; no layer is all-failure")
    else:
        print("verdict: no store evidence in this log; capture from Wi-Fi join, not after it")
    return store, icloud


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip().splitlines()[-1], file=sys.stderr)
        return 2
    lines = []
    for path in argv[1:]:
        try:
            with open(path, errors="replace") as handle:
                lines.extend(handle.read().splitlines())
        except OSError as error:
            print(f"store-diagnose: {path}: {error.strerror}", file=sys.stderr)
            return 2
    print(f"{len(lines)} lines from {len(argv) - 1} file(s)")
    report(lines)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
