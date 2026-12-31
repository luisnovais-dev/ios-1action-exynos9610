#!/usr/bin/env python3
# gsa-srp-probe.py: SRP o=init against gsa.apple.com in the shape the reference apple-auth client
# uses (cpd with bootstrap/icscrec/loc/pbe/prkgen/svct=iCloud, Content-Type text/x-xml-plist), with
# anisette data from gsa-probe-adi (ADI provisioned fresh on this host). Prints the GSA Status.
#
# Purpose: tell a GSA-side refusal (ec=-80044, policy for the client/request) from a reached IDMS
# (ec=-1 "Unexpected response from IDMS Server" for a made-up account such as test@example.com).
# Uses only a clearly made-up account and the synthetic identity below; no real Apple ID or
# credential is read, stored or sent. Run via core/tools/gsa-srp-probe.sh.
# Credits: SRP-6a over the RFC 5054 2048-bit group with SHA-256 (the group apple-auth's srp.cpp uses);
# the request shape follows apple-auth (MIT) and what gsa-probe-adi.hpp documents.
import os, sys, time, uuid, base64, hashlib, plistlib, urllib.request, urllib.error, subprocess, json

GROUP_PRIME = (
    "AC6BDB41324A9A9BF166DE5E1389582FAF72B6651987EE07FC3192943DB56050A37329CBB4A099ED8193E0757767A1"
    "3DD52312AB4B03310DCD7F48A9DA04FD50E8083969EDB767B0CF6095179A163AB3661A05FBD5FAAAE82918A9962F0B"
    "93B855F97993EC975EEAA80D740ADBF4FF747359D041D5C33EA71D281E446B14773BCA97B43A23FB801676BD207A43"
    "6C6481F1D2B9078717461A5B9D32E688F87748544523B524B0D57D5EA77A2775D2ECFA032CFBDBF52FB37861602790"
    "04E57AE6AF874E7303CE53299CCC041C7BC308D82A5698F3A8D0C38271AE35F8E9DBFBB694B5C803D89F7AE435DE23"
    "6D525F54759B65E372FCD68EF20FA7111F9E4AFF73")
N = int(GROUP_PRIME, 16)
G = 2

def now_utc():
    return time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())

def http(url, headers, body=None, method="POST"):
    req = urllib.request.Request(url, data=body, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            return r.status, r.read(), dict(r.headers)
    except urllib.error.HTTPError as e:
        return e.code, e.read(), dict(e.headers)

def b64(b):
    return base64.b64encode(b).decode()

def run_probe(label, identity):
    devid = str(uuid.uuid4()).upper()
    lu = b64(devid.encode())
    env = dict(os.environ)
    env.update({"PROBE_UA": identity["ua"], "PROBE_CI": identity["ci"], "PROBE_APP": identity["app"],
                "PROBE_SERIAL": identity.get("serial", ""), "PROBE_DEVID": devid, "PROBE_LU": lu})
    p = subprocess.run([os.environ.get("GSA_PROBE_HELPER", "/private/tmp/gsa-probe-adi")], env=env, capture_output=True, text=True, timeout=90)
    sys.stderr.write(p.stderr[-1500:])
    if p.returncode != 0:
        print("[%s] adi_provision FAILED rc=%d" % (label, p.returncode)); return
    vals = dict(line.split("=", 1) for line in p.stdout.strip().splitlines() if "=" in line)
    md, mid, rinfo = vals["MD"], vals["MID"], vals["RINFO"]
    print("[%s] provisioned: MD=%d chars MID=%d chars RINFO=%s" % (label, len(md), len(mid), rinfo))

    def hdrs():
        h = {
            "User-Agent": identity["ua"],
            "X-Mme-Device-Id": devid,
            "X-Apple-I-MD-LU": lu,
            "X-MMe-Client-Info": identity["ci"],
            "X-Apple-Client-App-Name": identity["app"],
            "X-Apple-I-Client-Time": now_utc(),
            "X-Apple-I-TimeZone": "UTC",
            "X-Apple-Locale": "en_US",
            "X-Apple-I-MD": md,
            "X-Apple-I-MD-M": mid,
            "X-Apple-I-MD-RINFO": rinfo,
        }
        if identity.get("serial"):
            h["X-Apple-I-SRL-NO"] = identity["serial"]
        return h

    # apple-auth: lookup_grandslam_urls(authentication_headers(fresh_headers, clock())) -> gsService
    ah = hdrs()
    ah["Content-Type"] = "text/x-xml-plist"
    ah.setdefault("Accept", "*/*")
    st, body, _ = http("https://gsa.apple.com/grandslam/GsService2/lookup", ah, None, "GET")
    gs_url = "https://gsa.apple.com/grandslam/GsService2"
    parsed = {}
    try:
        parsed = plistlib.loads(body)
        if isinstance(parsed, dict) and isinstance(parsed.get("urls"), dict) and parsed["urls"].get("gsService"):
            gs_url = parsed["urls"]["gsService"]
    except Exception as e:
        sys.stderr.write("lookup parse: %r\n" % (e,))
    print("[%s] lookup HTTP %d -> gsService=%s (keys=%s)" % (label, st, gs_url, list(parsed.keys()) if isinstance(parsed, dict) else "?"))

    # SRP init
    h = hdrs()
    h["Content-Type"] = "text/x-xml-plist"
    h["Accept"] = "*/*"
    a = int.from_bytes(os.urandom(32), "big")
    A = pow(G, a, N)
    A_bytes = A.to_bytes((A.bit_length() + 7) // 8, "big")
    cpd = {
        "bootstrap": True, "icscrec": True, "loc": "en_US", "pbe": False, "prkgen": True, "svct": "iCloud",
        "X-Apple-I-MD": md, "X-Apple-I-MD-M": mid, "X-Apple-I-MD-LU": lu, "X-Apple-I-MD-RINFO": rinfo,
        "X-Mme-Device-Id": devid, "X-MMe-Client-Info": identity["ci"], "X-Apple-I-Client-Time": now_utc(),
        "X-Apple-I-TimeZone": "UTC", "X-Apple-Locale": "en_US",
    }
    if identity.get("serial"):
        cpd["X-Apple-I-SRL-NO"] = identity["serial"]
    req = {"Header": {"Version": "1.0.1"},
           "Request": {"A2k": A_bytes, "o": "init", "ps": ["s2k", "s2k_fo"], "u": identity["email"], "cpd": cpd}}
    data = plistlib.dumps(req, fmt=plistlib.FMT_XML)
    st, body, rh = http(gs_url, h, data, "POST")
    print("[%s] SRP init POST %s -> HTTP %d (%d bytes)" % (label, gs_url, st, len(body)))
    try:
        resp = plistlib.loads(body)
    except Exception:
        print("  body:", body[:300]); return
    print("  top keys:", list(resp.keys()) if isinstance(resp, dict) else resp)
    R = resp.get("Response", {}) if isinstance(resp, dict) else {}
    print("  Response keys:", list(R.keys()) if isinstance(R, dict) else R)
    if isinstance(R, dict):
        for k in ("Status", "ptxid"):
            if k in R: print("  %s: %r" % (k, R[k]))
        print("  has i:", "i" in R, "has s:", "s" in R, "has B:", "B" in R, "has sp:", "sp" in R, "has c:", "c" in R)
    hdr = resp.get("Header", {}) if isinstance(resp, dict) else {}
    print("  Header:", {k: (v if not isinstance(v, bytes) else "<%d bytes>" % len(v)) for k, v in hdr.items()} if isinstance(hdr, dict) else hdr)

if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "old"
    email = sys.argv[2] if len(sys.argv) > 2 else "test@example.com"
    if mode == "old":
        ident = {"ua": "akd/1.0", "ci": "<MacBookPro18,3> <macOS;13.1;22C65> <com.apple.AuthKit/1 (com.apple.akd/1.0)>",
                 "app": "Setup", "serial": "", "email": email}
        label = "apple-auth defaults"
    else:
        ident = {"ua": "akd/1.0 CFNetwork/811.5.4 Darwin/16.7.0",
                 "ci": "<MacBookPro13,3> <Mac OS X;26.6;25F84> <com.apple.AuthKit/1 (com.apple.akd/1.0)>",
                 "app": "Setup", "serial": "C02SYNTH0000", "email": email}
        label = "Mac OS X 26.6 identity"
    run_probe(label, ident)
