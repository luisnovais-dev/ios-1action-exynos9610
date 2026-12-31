#!/bin/sh
# Host test of core/userland/src/inject_mescal.mm: fake 16.5 classes + a loopback fake sapd
# (Python) that answers SIG:<body>; then the same binary with the fake sapd gone must fail closed.
# Not a phone test.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
T=$(mktemp -d)
SP=
cleanup() { if [ -n "$SP" ]; then kill "$SP" 2>/dev/null || true; fi; rm -rf "$T"; }
trap cleanup EXIT
cat > "$T/fake_sapd.py" <<'PY'
import http.server, socketserver
class Handler(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        n = int(self.headers.get('Content-Length', '0'))
        body = self.rfile.read(n)
        if self.path == '/sign':
            out = b'SIG:' + body
            self.send_response(200)
            self.send_header('Content-Type', 'application/octet-stream')
            self.send_header('Content-Length', str(len(out)))
            self.end_headers()
            self.wfile.write(out)
        else:
            self.send_response(404)
            self.end_headers()
    def do_GET(self):
        self.send_response(200)
        self.send_header('Content-Length', '2')
        self.end_headers()
        self.wfile.write(b'ok')
    def log_message(self, *args):
        pass
socketserver.TCPServer.allow_reuse_address = True
socketserver.TCPServer(('127.0.0.1', 18099), Handler).serve_forever()
PY
python3 "$T/fake_sapd.py" >/dev/null 2>&1 &
SP=$!
sleep 0.4
xcrun clang++ -fobjc-arc -std=c++20 -O1 -Wall -Wextra -Wno-unused-parameter \
	-framework Foundation "$root/userland/src/inject_mescal.mm" "$here/inject-mescal-test.mm" \
	-o "$T/appstored"
HAKIOS_SAPD_PORT=18099 "$T/appstored"
kill "$SP" 2>/dev/null || true
SP=
sleep 0.2
HAKIOS_SAPD_PORT=18099 "$T/appstored" --expect-fail
echo "inject-mescal-test: ok (fail-closed with sapd stopped)"
