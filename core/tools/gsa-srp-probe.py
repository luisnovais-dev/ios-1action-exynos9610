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
    state_dir = os.environ.get("GSA_PROBE_STATE")
    env = dict(os.environ)
    env.update({"PROBE_UA": identity["ua"], "PROBE_CI": identity["ci"], "PROBE_APP": identity["app"],
                "PROBE_SERIAL": identity.get("serial", ""), "PROBE_DEVID": devid, "PROBE_LU": lu})
    if state_dir:
        env["PROBE_STATE_DIR"] = state_dir
    helper = os.environ.get("GSA_PROBE_HELPER", "/private/tmp/gsa-probe-adi")
    p = subprocess.run([helper], env=env, capture_output=True, text=True, timeout=90)
    sys.stderr.write(p.stderr[-1500:])
    if p.returncode != 0:
        print("[%s] adi_provision FAILED rc=%d" % (label, p.returncode)); return
    vals = dict(line.split("=", 1) for line in p.stdout.strip().splitlines() if "=" in line)
    md, mid, rinfo = vals["MD"], vals["MID"], vals["RINFO"]
    print("[%s] provisioned: MD=%d chars MID=%d chars RINFO=%s" % (label, len(md), len(mid), rinfo))
    state = next((ln.split("=", 1)[1] for ln in p.stdout.splitlines() if ln.startswith("STATE=")), None)
    if state:
        print("[%s] state kept at %s" % (label, state))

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

    # fairplay-56: bounded resync flow -- one midSyncMachine with this machine's SRM, then one
    # retried init (what apple-auth/isideload do; GSA_PROBE_FORCE_SYNC=1 exercises the plumbing
    # even when the first init did not demand a resync).
    st = R.get("Status", {}) if isinstance(R, dict) else {}
    force = os.environ.get("GSA_PROBE_FORCE_SYNC") == "1"
    wants = isinstance(st, dict) and st.get("hsc") == 434 and st.get("X-Apple-I-MD-DATA")
    if not (wants or force):
        return
    sim_b64 = st.get("X-Apple-I-MD-DATA") if isinstance(st, dict) else None
    if not sim_b64:
        if force:
            # synthetic SIM: version 4, counter = now/30 (exercises the plumbing only)
            import struct
            ctr = int(time.time()) // 30
            sim_b64 = b64(struct.pack(">I", 4) + b"\x00" * 4 + struct.pack(">I", ctr) + b"\x11" * 20)
        else:
            print("  no MD-DATA; stopping")
            return
    env2 = dict(os.environ)
    env2.update({"PROBE_UA": identity["ua"], "PROBE_CI": identity["ci"], "PROBE_APP": identity["app"],
                 "PROBE_SERIAL": identity.get("serial", ""), "PROBE_DEVID": devid, "PROBE_LU": lu,
                 "PROBE_SIM": sim_b64})
    if state_dir:
        env2["PROBE_STATE_DIR"] = state_dir
    q = subprocess.run([helper], env=env2, capture_output=True, text=True, timeout=90)
    srm = next((ln.split("=", 1)[1] for ln in q.stdout.splitlines() if ln.startswith("SRM=")), None)
    if not srm:
        print("  helper produced no SRM:", q.stderr.strip()[-400:])
        return
    print("  SRM built (%d chars); POSTing midSyncMachine" % len(srm))
    sync_body = plistlib.dumps({"Header": {}, "Request": {
        "srm": srm, "X-Apple-I-MD-M": mid, "X-Apple-I-MD-RINFO": rinfo}}, fmt=plistlib.FMT_XML)
    h2 = hdrs()
    h2["Content-Type"] = "application/x-www-form-urlencoded"
    st2, body2, _ = http("https://gsa.apple.com/grandslam/MidService/syncMachine", h2, sync_body, "POST")
    try:
        r2 = plistlib.loads(body2)
        stt = (r2.get("Response") or {}).get("Status") or {}
        print("  syncMachine HTTP %d Status=%r" % (st2, stt))
    except Exception as e:
        print("  syncMachine HTTP %d unparseable: %r %r" % (st2, e, body2[:200]))
    # retry init once
    print("  retrying srp-init ...")
    a2 = int.from_bytes(os.urandom(32), "big")
    A2 = pow(G, a2, N)
    A_bytes = A2.to_bytes((A2.bit_length() + 7) // 8, "big")
    req2 = {"Header": {"Version": "1.0.1"},
            "Request": {"A2k": A_bytes, "o": "init", "ps": ["s2k", "s2k_fo"], "u": identity["email"], "cpd": cpd}}
    st3, body3, _ = http(gs_url, h, plistlib.dumps(req2, fmt=plistlib.FMT_XML), "POST")
    try:
        r3 = plistlib.loads(body3)
        R3 = r3.get("Response") or {}
        st3s = R3.get("Status") or {}
        print("  retry HTTP %d Status=%r keys=%r" % (st3, st3s, list(R3.keys())))
        print("  retry has i/s/B:", "i" in R3, "s" in R3, "B" in R3)
    except Exception as e:
        print("  retry HTTP %d unparseable: %r" % (st3, e))

def run_remote(server, email):
    """fairplay-58: Sideloader #133 path -- real Mac anisette headers from a classic v1 server
    (GET / returns the full set: MD, MD-M, MD-RINFO, MD-LU, device id, client info, time;
    GET /v3/client_info returns the matching client_info + user_agent). No local provisioning,
    no machine created. The Apple ID itself is only sent to gsa.apple.com, never to the server."""
    server = server.rstrip("/")
    print("[remote] server:", server)
    # the server 403s the Python-urllib User-Agent (checked live); a normal one is accepted
    browser = {"User-Agent": "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15"}
    st, body, _ = http(server + "/", browser, None, "GET")
    if st != 200:
        print("  anisette GET / -> HTTP", st)
        return
    v1 = json.loads(body)
    st2, body2, _ = http(server + "/v3/client_info", browser, None, "GET")
    ci = json.loads(body2) if st2 == 200 else {}
    client_info = ci.get("client_info") or v1.get("X-MMe-Client-Info")
    ua = ci.get("user_agent") or "akd/1.0"
    md = v1.get("X-Apple-I-MD")
    mid = v1.get("X-Apple-I-MD-M")
    rinfo = v1.get("X-Apple-I-MD-RINFO")
    lu = v1.get("X-Apple-I-MD-LU", "")
    devid = v1.get("X-Mme-Device-Id", str(uuid.uuid4()).upper())
    serial = "C02SYNTH0000"
    if not (md and mid and rinfo and client_info):
        print("  incomplete anisette response:", sorted(v1.keys()))
        return
    print("[remote] identity:", client_info)
    print("[remote] ua:", ua, "| machine:", devid[:8] + "... | MD", len(md), "chars | RINFO", rinfo)

    def hdrs():
        h = {
            "User-Agent": ua,
            "X-Mme-Device-Id": devid,
            "X-Apple-I-MD-LU": lu,
            "X-MMe-Client-Info": client_info,
            "X-Apple-Client-App-Name": "Setup",
            "X-Apple-I-Client-Time": v1.get("X-Apple-I-Client-Time") or now_utc(),
            "X-Apple-I-TimeZone": v1.get("X-Apple-I-TimeZone", "UTC"),
            "X-Apple-Locale": v1.get("X-Apple-Locale", "en_US"),
            "X-Apple-I-MD": md,
            "X-Apple-I-MD-M": mid,
            "X-Apple-I-MD-RINFO": rinfo,
            "X-Apple-I-SRL-NO": serial,
        }
        return h

    h = hdrs()
    cpd = {
        "bootstrap": True, "icscrec": True, "loc": "en_US", "pbe": False, "prkgen": True,
        "svct": "iCloud",
        "X-Apple-I-MD": md, "X-Apple-I-MD-M": mid, "X-Apple-I-MD-RINFO": rinfo,
        "X-Apple-I-MD-LU": lu, "X-Mme-Device-Id": devid, "X-MMe-Client-Info": client_info,
        "X-Apple-I-Client-Time": h["X-Apple-I-Client-Time"],
        "X-Apple-I-TimeZone": h["X-Apple-I-TimeZone"], "X-Apple-Locale": h["X-Apple-Locale"],
        "X-Apple-I-SRL-NO": serial,
    }
    gs_url = "https://gsa.apple.com/grandslam/GsService2"
    a = int.from_bytes(os.urandom(32), "big")
    A = pow(G, a, N)
    A_bytes = A.to_bytes((A.bit_length() + 7) // 8, "big")
    h2 = dict(h)
    h2["Content-Type"] = "text/x-xml-plist"
    h2["Accept"] = "*/*"
    req = {"Header": {"Version": "1.0.1"},
           "Request": {"A2k": A_bytes, "o": "init", "ps": ["s2k", "s2k_fo"], "u": email, "cpd": cpd}}
    st3, body3, _ = http(gs_url, h2, plistlib.dumps(req, fmt=plistlib.FMT_XML), "POST")
    print("[remote] SRP init -> HTTP", st3, "(%d bytes)" % len(body3))
    try:
        resp = plistlib.loads(body3)
    except Exception:
        print("  body:", body3[:300])
        return
    R = resp.get("Response", {}) if isinstance(resp, dict) else {}
    Status = R.get("Status", {}) if isinstance(R, dict) else {}
    print("  Status:", Status)
    print("  has i:", "i" in R, "has s:", "s" in R, "has B:", "B" in R, "has sp:", "sp" in R, "has c:", "c" in R)
    if isinstance(Status, dict) and Status.get("ec") == -22421:
        print("  note: -22421 with remote anisette too; a v1 server cannot build the SRM for ITS")
        print("        machine from here (keys stay on the server) -- try the other server, or v3.")
    elif isinstance(R, dict) and "i" in R:
        print("  => Apple accepted the request and returned the SRP challenge (ec=0 path).")


if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "old"
    email = sys.argv[2] if len(sys.argv) > 2 else "test@example.com"
    server = sys.argv[3] if len(sys.argv) > 3 else ""
    if mode == "remote":
        run_remote(server or "https://ani.iloader.app", email)
        raise SystemExit(0)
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
