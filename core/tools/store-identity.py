#!/usr/bin/env python3
"""Persistent synthetic store identity for the troika, stage 2 scaffolding.

Fact borrowed, with credit, from tiann/iauth's architecture (GPL-3.0; no code
copied): login and store layers need ONE persistent synthetic identity, aligned
across processes, provisioned once and reused, instead of each daemon inventing
its own. This tool owns that state on disk:

  - creates the state directory private (0700) and the identity file 0600;
  - generates a device UUID and a 12-hex-digit store GUID once, then reuses;
  - records which layers are provisioned, without storing any account secret;
  - refuses to overwrite an existing identity, and never prints the GUID whole.

The account authorization imported from the owner's own Mac (the known FairPlay
limitation in docs/troika/FAIRPLAY-APPSTORE.md) is NOT handled here and never
enters the repository: when that stage exists, it lives in a private file on
the device's /var, mode 0600, outside git.

usage: tools/store-identity.py STATE_DIR [--init|--show|--mark LAYER]
exit 0 on success, 2 on misuse or a state it refuses to touch.
"""
import json
import os
import secrets
import sys
import uuid

LAYERS = ("anisette", "store", "icloud-qualification", "fairplay-authorization")
FILE = "identity.json"


def path(state_dir):
    return os.path.join(state_dir, FILE)


def load(state_dir):
    with open(path(state_dir)) as handle:
        return json.load(handle)


def init(state_dir):
    if os.path.exists(path(state_dir)):
        print("store-identity: identity already exists; refusing to overwrite", file=sys.stderr)
        return 2
    existed = os.path.isdir(state_dir)
    os.makedirs(state_dir, mode=0o700, exist_ok=True)
    if not existed:
        os.chmod(state_dir, 0o700)
    identity = {
        "version": 1,
        "device_uuid": str(uuid.uuid4()),
        "store_guid": secrets.token_hex(6),  # 12 hex digits, as the store expects
        "presentation": "mac",  # maintainer decision, 2026-12-28; see FAIRPLAY-APPSTORE.md
        "provisioned": {layer: False for layer in LAYERS},
    }
    fd = os.open(path(state_dir), os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "w") as handle:
        json.dump(identity, handle, indent=2, sort_keys=True)
        handle.write("\n")
    print(f"identity created in {state_dir} (guid ...{identity['store_guid'][-4:]})")
    return 0


def show(state_dir):
    try:
        identity = load(state_dir)
    except (OSError, ValueError) as error:
        print(f"store-identity: no readable identity: {error}", file=sys.stderr)
        return 2
    print(f"presentation: {identity['presentation']}")
    print(f"store guid: ...{identity['store_guid'][-4:]} (whole value stays in the file)")
    for layer in LAYERS:
        print(f"  {layer:<24} {'provisioned' if identity['provisioned'].get(layer) else 'not yet'}")
    return 0


def mark(state_dir, layer):
    if layer not in LAYERS:
        print(f"store-identity: unknown layer {layer}; known: {', '.join(LAYERS)}", file=sys.stderr)
        return 2
    try:
        identity = load(state_dir)
    except (OSError, ValueError) as error:
        print(f"store-identity: no readable identity: {error}", file=sys.stderr)
        return 2
    identity["provisioned"][layer] = True
    tmp = path(state_dir) + ".tmp"
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as handle:
        json.dump(identity, handle, indent=2, sort_keys=True)
        handle.write("\n")
    os.replace(tmp, path(state_dir))
    print(f"{layer}: provisioned")
    return 0


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip().splitlines()[-2], file=sys.stderr)
        return 2
    state_dir, rest = argv[1], argv[2:]
    if not rest or rest == ["--show"]:
        return show(state_dir)
    if rest == ["--init"]:
        return init(state_dir)
    if len(rest) == 2 and rest[0] == "--mark":
        return mark(state_dir, rest[1])
    print("store-identity: unknown arguments", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
