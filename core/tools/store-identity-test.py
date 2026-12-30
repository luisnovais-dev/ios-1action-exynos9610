#!/usr/bin/env python3
"""Tests for store-identity.py. Run directly; uses a temporary directory."""
import importlib.util
import json
import os
import stat
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("store_identity", os.path.join(HERE, "store-identity.py"))
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

failures = []


def check(name, condition):
    print(("PASS " if condition else "FAIL ") + name)
    if not condition:
        failures.append(name)


with tempfile.TemporaryDirectory() as tmp:
    state = os.path.join(tmp, "store")
    check("show before init fails", tool.main(["x", state]) == 2)
    check("init succeeds", tool.main(["x", state, "--init"]) == 0)
    check("init twice refuses", tool.main(["x", state, "--init"]) == 2)
    identity = json.load(open(os.path.join(state, "identity.json")))
    check("guid is 12 hex", len(identity["store_guid"]) == 12)
    check("presentation is mac", identity["presentation"] == "mac")
    check("nothing provisioned yet", not any(identity["provisioned"].values()))
    mode = stat.S_IMODE(os.stat(os.path.join(state, "identity.json")).st_mode)
    check("identity file is 0600", mode == 0o600)
    check("dir is 0700", stat.S_IMODE(os.stat(state).st_mode) == 0o700)
    check("mark known layer", tool.main(["x", state, "--mark", "anisette"]) == 0)
    check("mark unknown layer fails", tool.main(["x", state, "--mark", "nope"]) == 2)
    identity = json.load(open(os.path.join(state, "identity.json")))
    check("mark persisted", identity["provisioned"]["anisette"] is True)
    check("guid stable across marks", len(identity["store_guid"]) == 12)
    check("show succeeds", tool.main(["x", state, "--show"]) == 0)

sys.exit(1 if failures else 0)
