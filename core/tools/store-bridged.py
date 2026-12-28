#!/usr/bin/env python3
"""Loopback store-bridge daemon skeleton for the troika.

Architecture fact borrowed, with credit, from tiann/iauth (GPL-3.0; no code
copied): identity/store work lives in a local daemon speaking HTTP on loopback
only, and the compatibility layer in system processes talks to it. This is our
own skeleton of that shape, stage 3 of docs/troika/FAIRPLAY-APPSTORE.md:

  GET /health    -> {"ok": true, "presentation": "mac"}
  GET /identity  -> presentation and provisioned layers; GUID only as suffix
  GET /layers    -> the layer list with provisioned flags

It binds 127.0.0.1 only, refuses any other bind address, serves no secret and
writes nothing. The identity state comes from store-identity.py's directory.
Provisioning the layers themselves (anisette codes, store session, iCloud
qualification, imported FairPlay authorization) is later work, on the device,
behind this same loopback surface.

usage: tools/store-bridged.py STATE_DIR [--port N]   (default port 0: ephemeral)
"""
import argparse
import json
import os
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer

LAYERS = ("anisette", "store", "icloud-qualification", "fairplay-authorization")


def load_identity(state_dir):
    with open(os.path.join(state_dir, "identity.json")) as handle:
        return json.load(handle)


def make_handler(state_dir):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass  # no request lines in logs: they can carry identifiers later

        def reply(self, payload, status=200):
            body = json.dumps(payload).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            try:
                identity = load_identity(state_dir)
            except (OSError, ValueError, KeyError, TypeError):
                return self.reply({"ok": False, "error": "no identity state"}, 503)
            path = self.path.split("?", 1)[0]
            if path == "/health":
                return self.reply({"ok": True, "presentation": identity["presentation"]})
            if path == "/identity":
                return self.reply({
                    "presentation": identity["presentation"],
                    "store_guid_suffix": identity["store_guid"][-4:],
                    "provisioned": identity["provisioned"],
                })
            if path == "/layers":
                return self.reply({"layers": [
                    {"name": layer, "provisioned": bool(identity["provisioned"].get(layer))}
                    for layer in LAYERS]})
            return self.reply({"ok": False, "error": "unknown path"}, 404)

    return Handler


def serve(state_dir, port):
    server = HTTPServer(("127.0.0.1", port), make_handler(state_dir))
    print(f"store-bridged: loopback only, port {server.server_address[1]}", flush=True)
    return server


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("state_dir")
    parser.add_argument("--port", type=int, default=0)
    args = parser.parse_args(argv[1:])
    try:
        load_identity(args.state_dir)
    except (OSError, ValueError) as error:
        print(f"store-bridged: no readable identity in {args.state_dir}: {error}", file=sys.stderr)
        print("run store-identity.py STATE_DIR --init first", file=sys.stderr)
        return 2
    server = serve(args.state_dir, args.port)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
