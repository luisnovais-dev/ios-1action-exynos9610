#!/usr/bin/env python3
"""Tests for store-diagnose.py: layer classification and redaction. Run directly."""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("store_diagnose", os.path.join(HERE, "store-diagnose.py"))
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

failures = []


def check(name, condition):
    print(("PASS " if condition else "FAIL ") + name)
    if not condition:
        failures.append(name)


# The S9+ shape: Wi-Fi and HTTPS fine, bag answers, anisette fails, nothing after.
s9 = [
    "en0 inet 192.168.1.20 dhcp up",
    "bag.itunes.apple.com 200",
    "itunesstored anisette error preparing registration request",
    "AppStore Cannot Connect",
]
store, _ = tool.report(s9)
check("s9 network reached", store["network"][0] > 0)
check("s9 bag reached", store["bag"][0] > 0)
check("s9 anisette all failure", store["anisette"][0] == store["anisette"][1] > 0)
check("s9 no login evidence", store["login"][0] == 0)

# The Note9 shape: login and install work, protected binary dies at fairplay.
note9 = [
    "accountsd authenticated user@example.com",
    "appstored download finished, installd installed",
    "fairplayd.H2 missing, FairPlayIOKit unavailable",
    "iCloud login error",
]
store, icloud = tool.report(note9)
check("note9 login reached", store["login"][0] > 0)
check("note9 download reached", store["download"][0] > 0)
check("note9 fairplay all failure", store["fairplay"][0] == store["fairplay"][1] > 0)
check("note9 icloud sync no evidence", icloud["sync"][0] == 0)

# Redaction: no e-mail, uuid, token or ip survives.
dirty = ("user@example.com 123e4567-e89b-12d3-a456-426614174000 "
         "deadbeefdeadbeefdeadbeefdeadbeefdeadbeef 10.0.0.5")
clean = tool.redact(dirty)
check("redact email", "example.com" not in clean)
check("redact uuid", "123e4567" not in clean)
check("redact hex/token", "deadbeef" not in clean)
check("redact ip", "10.0.0.5" not in clean)

# The upstream 16.5 shape, from core/docs/ru/notes.md: bag and jetpack 200,
# fairplayd.H2 dying 26 times, XPC 4099, catalog content never requested.
upstream = [
    "AppStore: task 0 COMPLETED status 200, 56859 bytes, application/json, bag.xml",
    "AppStore: task 2 COMPLETED status 200, 177786 bytes, https://apps.mzstatic.com/content/ios-appstore.jetpack",
    "com.apple.fairplayd.H2: Service only ran for 0 seconds, exited due to exit(0)",
    "NSCocoaErrorDomain 4099 NSXPCConnectionInterrupted",
    "akd gsa.apple.com reachable",
    "apsd copyTokenForDomain push.apple.com (null)",
]
store, icloud = tool.report(upstream)
check("upstream bag reached", store["bag"][0] > 0)
check("upstream fairplay failures", store["fairplay"][1] > 0)
check("upstream catalog no evidence", store["catalog"][0] == 0)
check("upstream push no token is failure", icloud["push"][1] > 0)

# The troika shape (2026-12-28): Wi-Fi joined, first use passed, Apps tab
# Cannot Connect; launchd has no fairplayd to look up, catalog never asked.
troika = [
    "AppStore: failed lookup: name = com.apple.fairplayd, requestor = AppStore, error = 3: No such process",
    "promotedcontent: failed lookup: name = com.apple.fairplayd.versioned, error = 3: No such process",
    "amsengagementd: failed lookup: name = com.apple.fairplayd, error = 3: No such process",
]
store, _ = tool.report(troika)
check("troika fairplay lookup failures counted", tool.fairplay_lookup_failures(troika) == 3)
check("troika fairplay all failure", store["fairplay"][0] == store["fairplay"][1] > 0)
check("troika catalog no evidence", store["catalog"][0] == 0)
check("troika bag no evidence", store["bag"][0] == 0)

check("empty log classifies nothing", all(h == 0 for h, _, _ in tool.scan([], tool.LAYERS).values()))
check("unreadable input exits 2", tool.main(["store-diagnose.py", "/nonexistent/log"]) == 2)

sys.exit(1 if failures else 0)
