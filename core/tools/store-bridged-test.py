#!/usr/bin/env python3
"""Tests for store-bridged.py: loopback surface, no secret served. Run directly."""
import importlib.util
import json
import os
import sys
import tempfile
import threading
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))


def load(name, filename):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, filename))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


identity_tool = load("store_identity", "store-identity.py")
daemon = load("store_bridged", "store-bridged.py")

failures = []


def check(name, condition):
    print(("PASS " if condition else "FAIL ") + name)
    if not condition:
        failures.append(name)


with tempfile.TemporaryDirectory() as tmp:
    state = os.path.join(tmp, "store")
    identity_tool.main(["x", state, "--init"])
    identity = json.load(open(os.path.join(state, "identity.json")))
    server = daemon.serve(state, 0)
    port = server.server_address[1]
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()

    def get(path):
        with urllib.request.urlopen(f"http://127.0.0.1:{port}{path}", timeout=5) as response:
            return response.status, json.load(response)

    status, health = get("/health")
    check("health ok", status == 200 and health["ok"] and health["presentation"] == "mac")
    status, shown = get("/identity")
    check("identity suffix only", shown["store_guid_suffix"] == identity["store_guid"][-4:])
    check("guid whole never served", identity["store_guid"] not in json.dumps(shown))
    check("uuid never served", identity["device_uuid"] not in json.dumps(shown))
    status, layers = get("/layers")
    check("layers listed", [layer["name"] for layer in layers["layers"]] == list(daemon.LAYERS))
    try:
        get("/nope")
        check("unknown path 404", False)
    except urllib.error.HTTPError as error:
        check("unknown path 404", error.code == 404)
    check("binds loopback only", server.server_address[0] == "127.0.0.1")
    server.shutdown()

check("no identity exits 2", daemon.main(["x", "/nonexistent/state"]) == 2)
sys.exit(1 if failures else 0)
