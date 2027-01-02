#!/usr/bin/env python3
# gsa-srp-probe.py: SRP o=init against gsa.apple.com in the shape the reference apple-auth client
# uses (cpd with bootstrap/icscrec/loc/pbe/prkgen/svct=iCloud, Content-Type text/x-xml-plist), with
# anisette data from gsa-probe-adi (ADI provisioned fresh on this host). Prints the GSA Status.
#
# Purpose: tell a GSA-side refusal (ec=-80044, policy for the client/request) from a reached IDMS
# (ec=-1 "Unexpected response from IDMS Server" for a made-up account such as test@example.com).
# Uses only a clearly made-up account and the synthetic identity below; no real Apple ID or
# credential is read, stored or sent. Run via core/tools/gsa-srp-probe.sh.
# fairplay-64: with GSA_PROBE_PASSWORD set (read from the environment, never printed or stored) the
# remote mode continues into a real o=complete: SRP-6a over the RFC 5054 group, spd decrypted
# (AES-256-CBC, keys from the SRP session) and the session printed as names/types/sizes only --
# adsid, tokens and sk are never shown. GSA_PROBE_POSTDATA=1 then exercises gsas.../Gsservice2/
# postData (the endpoint every public client skips; akd calls it and our device logs stop there)
# and lookup/v2. GSA_PROBE_NATIVE=1 replays auth.itunes.apple.com/auth/v1/native (the store-level
# sign-in accountsd does, whose reply our on-device capture hook cannot read), signing the body
# with GSA_PROBE_SAP_SIGNER (core/tools/sap-sign-probe.cpp, a real SAP-200 X-Apple-ActionSignature)
# when that helper is present, for an unsigned-vs-signed comparison. GSA_PROBE_2FA=1
# drives the trusted-device code (stdin) and re-logins once.
# Credits: SRP-6a over the RFC 5054 2048-bit group with SHA-256 (the group apple-auth's srp.cpp uses);
# the request shape follows apple-auth (MIT) and what gsa-probe-adi.hpp documents.
import os, sys, time, uuid, base64, hashlib, hmac, plistlib, urllib.request, urllib.error, urllib.parse, subprocess, json, select, threading, atexit, gzip
from http import cookiejar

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
    # one cookie jar for the whole probe: the GSA session (postData, lookup/v2) travels in cookies
    _opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(_JAR))
    req = urllib.request.Request(url, data=body, headers=headers, method=method)
    try:
        with _opener.open(req, timeout=30) as r:
            return r.status, r.read(), dict(r.headers)
    except urllib.error.HTTPError as e:
        return e.code, e.read(), dict(e.headers)


class _NoRedirect(urllib.request.HTTPErrorProcessor):
    def http_response(self, request, response):
        return response
    https_response = http_response


def http_post_keep_method(url, headers, body, max_redirects=4):
    # fairplay-90 (ipatool#513): buy.itunes.apple.com/.../authenticate answers with a 301/302 to a
    # pod host (p7-buy.itunes.apple.com?Pod=7&PRH=7) that must be RE-POSTed with the same body --
    # urllib's default HTTPRedirectHandler turns a POST into a GET on 301/302 (old HTTP semantics),
    # silently losing the body. Follow redirects ourselves, keeping method and body every time.
    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(_JAR), _NoRedirect())
    for _ in range(max_redirects):
        req = urllib.request.Request(url, data=body, headers=headers, method="POST")
        with opener.open(req, timeout=30) as r:
            status, raw, resp_headers = r.status, r.read(), dict(r.headers)
        if status in (301, 302, 303, 307, 308) and resp_headers.get("Location"):
            print("  (redirect %d -> %s)" % (status, resp_headers["Location"]))
            url = resp_headers["Location"]
            continue
        return status, raw, resp_headers, url
    return status, raw, resp_headers, url

_JAR = cookiejar.CookieJar()

def b64(b):
    return base64.b64encode(b).decode()

# fairplay-64: o=complete. The formulas are apple-auth's srp.cpp (MIT; "SRP formulas adapted from
# ipsw/ipatool"): SRP-6a on the RFC 5054 2048-bit group, x = SHA256(salt | SHA256(":" |
# PBKDF2-HMAC-SHA256(SHA256(password), salt, i))), K = SHA256(S), M1 = SHA256((SHA256(N) xor
# SHA256(g padded to N)) | SHA256(user) | salt | A | B | K), M2 = SHA256(A | M1 | K); the spd is
# AES-256-CBC with HMAC(K, "extra data key:") and IV HMAC(K, "extra data iv:")[:16]. Integers
# encode minimal big-endian (apple-auth's Number::encode), A as sent, B per GSA_PROBE_BENC.
def _sha(b):
    return hashlib.sha256(b).digest()


def srp_proof(email, password, salt, B_bytes, iterations, scheme, a, A_bytes):
    n_bytes = N.to_bytes(256, "big")
    g_pad = bytes(255) + b"\x02"
    k = int.from_bytes(_sha(n_bytes + g_pad), "big")
    # ehmo/imsg docs/04 (validated against the live GSA): u hashes A and B PADDED to the256-byte
    # group size, while M1 hashes their minimal encodings -- identical unless the top byte is zero,
    # which is why the earlier runs passed with u over the minimal bytes too
    u = int.from_bytes(_sha(int.from_bytes(A_bytes, "big").to_bytes(256, "big") +
                            int.from_bytes(B_bytes, "big").to_bytes(256, "big")), "big")
    material = _sha(password.encode())
    if scheme == "s2k_fo":
        material = material.hex().encode()
    derived = hashlib.pbkdf2_hmac("sha256", material, salt, iterations, 32)
    x = int.from_bytes(_sha(salt + _sha(b":" + derived)), "big")
    base = (int.from_bytes(B_bytes, "big") - k * pow(G, x, N)) % N
    S = pow(base, a + u * x, N)
    K = _sha(S.to_bytes(max(1, (S.bit_length() + 7) // 8), "big"))
    group_hash = bytes(p ^ q for p, q in zip(_sha(n_bytes), _sha(g_pad)))
    M1 = _sha(group_hash + _sha(email.encode()) + salt + A_bytes + B_bytes + K)
    M2 = _sha(A_bytes + M1 + K)
    return M1, M2, K


def aes_cbc_decrypt(key, iv, data):
    # AES-256-CBC + PKCS7 through the system openssl: no extra Python dependency
    p = subprocess.run(["openssl", "enc", "-d", "-aes-256-cbc", "-K", key.hex(), "-iv", iv.hex()],
                       input=data, capture_output=True)
    if p.returncode != 0:
        raise RuntimeError("openssl decrypt failed: " + p.stderr.decode()[:200])
    return p.stdout


def parse_spd_session(clear):
    # the SPD is an XML <dict> fragment without a plist root (apple-auth's parse_grandslam_session)
    if clear.lstrip().startswith(b"<dict>"):
        clear = b'<?xml version="1.0" encoding="UTF-8"?><plist version="1.0">' + clear + b"</plist>"
    return plistlib.loads(clear)


def describe_session(session):
    # names, types and sizes only: adsid, tokens and sk are the account's secrets, and every
    # free-form string is PII (name, e-mail, phone) -- only an allowlist of scalars is shown
    scalars_ok = {"status-code", "authmode", "duration", "ut", "ageOfMajority", "underAge",
                  "appleIdSignInEnabled", "primaryEmailVetted", "passkeyPresent", "passkeyEligible"}
    parts = []
    for key in sorted(session):
        v = session[key]
        if key in ("adsid", "DsId", "GsIdmsToken", "idmsToken", "sk"):
            parts.append("%s=%s" % (key, "present" if v else "missing"))
        elif isinstance(v, bytes):
            parts.append("%s=<%d bytes>" % (key, len(v)))
        elif isinstance(v, dict):
            parts.append("%s={%s}" % (key, ", ".join(sorted(str(k) for k in v))))
        elif isinstance(v, str) and key not in scalars_ok:
            parts.append("%s=<str:%d>" % (key, len(v)))
        else:
            text = str(v)
            parts.append("%s=%s" % (key, text if len(text) <= 60 else text[:60] + "..."))
    return "; ".join(parts)


def srp_complete_stage(label, gs_url, hdrs, cpd, email, init_R, a, A_bytes, password):
    B, salt, iterations = init_R.get("B"), init_R.get("s"), init_R.get("i")
    scheme = init_R.get("sp", "s2k")
    if not (isinstance(B, bytes) and isinstance(salt, bytes) and isinstance(iterations, int)):
        print("  complete: challenge incomplete (i/s/B types %s/%s/%s)" %
              (type(iterations).__name__, type(salt).__name__, type(B).__name__))
        return None, None
    if os.environ.get("GSA_PROBE_BENC") == "raw":
        B_used = B
    else:
        B_used = int.from_bytes(B, "big").to_bytes(max(1, (int.from_bytes(B, "big").bit_length() + 7) // 8), "big")
    M1, M2, K = srp_proof(email, password, salt, B_used, iterations, scheme, a, A_bytes)
    cpd2 = dict(cpd)
    cpd2["X-Apple-I-Client-Time"] = now_utc()
    h = dict(hdrs)
    h["Content-Type"] = "text/x-xml-plist"
    h["Accept"] = "*/*"
    body = plistlib.dumps({"Header": {"Version": "1.0.1"},
                           "Request": {"M1": M1, "c": init_R.get("c"), "o": "complete",
                                       "u": email, "cpd": cpd2}}, fmt=plistlib.FMT_XML)
    st, raw, rh = http(gs_url, h, body, "POST")
    if st == 503:
        # Apple answered the HTML "Service Temporarily Unavailable" (seen live twice in a row after
        # several logins in minutes): wait and retry the same complete once before giving up
        print("  complete -> HTTP 503; retrying in 8 s")
        time.sleep(8)
        st, raw, rh = http(gs_url, h, body, "POST")
    cookies = [piece.split("=")[0].strip() for piece in rh.get("Set-Cookie", "").split(",") if "=" in piece]
    print("  SRP complete POST -> HTTP %d (%d bytes) set-cookie=%s" % (st, len(raw), cookies))
    try:
        resp = plistlib.loads(raw)
    except Exception as e:
        print("  complete unparseable: %r %r" % (e, raw[:200]))
        return None, None
    R = resp.get("Response", {}) or {}
    Status = R.get("Status", {}) or {}
    interesting = {k: Status[k] for k in ("ec", "hsc", "em", "au", "ed") if k in Status}
    print("  complete Response keys: %s" % sorted(R.keys()))
    print("  complete Status: %s" % interesting)
    au = Status.get("au")
    if Status.get("ec") != 0 or not isinstance(R.get("M2"), bytes):
        print("  => complete refused; nothing decrypted")
        return None, au
    if not hmac.compare_digest(R["M2"], M2):
        print("  => M2 mismatch: our proof was not accepted (try GSA_PROBE_BENC=raw|default)")
        return None, au
    print("  M2 verified (our proof was accepted)")
    pet = next((rh[k] for k in rh if k.lower() == "x-apple-pe-token"), None)
    if pet:
        # base64 "prefix:pet_token:expiry": never print the token itself
        pieces = pet.split(":")
        print("  X-Apple-PE-Token: present (prefix=%s expiry=%s)" %
              (pieces[0] if pieces else "?", pieces[-1] if len(pieces) > 2 else "?"))
    # ehmo/imsg docs/02: the GSA answers resync/reprovision through this response header too
    action = next((rh[k] for k in rh if k.lower() == "x-apple-i-md-action"), None)
    if action:
        print("  X-Apple-I-MD-Action: %s (resync=clock skew, reprovision=stale adi.pb)" % action)
    key = hmac.new(K, b"extra data key:", hashlib.sha256).digest()
    iv = hmac.new(K, b"extra data iv:", hashlib.sha256).digest()[:16]
    try:
        session = parse_spd_session(aes_cbc_decrypt(key, iv, R["spd"]))
    except Exception as e:
        print("  spd decrypt/parse failed: %s" % e)
        return None, au
    print("  session: %s" % describe_session(session))
    return session, au


def jar_names():
    return sorted({c.name for c in _JAR})


def probe_postdata_stage(hdrs, cpd, urls, session, gs_url):
    adsid, idms = session.get("adsid"), session.get("GsIdmsToken")
    if not (isinstance(adsid, str) and isinstance(idms, str)):
        print("  postdata: the session has no adsid/GsIdmsToken")
        return
    h = dict(hdrs)
    h["Content-Type"] = "text/x-xml-plist"
    h["Accept"] = "*/*"
    h["X-Apple-Identity-Token"] = b64((adsid + ":" + idms).encode())
    # the device reaches lookup/v2 BEFORE postdata (fp58/fp59/fp62 logs): do the same, and show
    # what the jar holds -- maybe postdata needs the state lookup leaves behind
    st, raw, rh = http(gs_url + "/lookup/v2/" + urllib.parse.quote(adsid, safe=""), h, None, "GET")
    try:
        r = plistlib.loads(raw)
        print("  lookup/v2/<adsid> -> HTTP %d (%d bytes) top=%s set-cookie=%s jar=%s" %
              (st, len(raw), sorted(r.keys()) if isinstance(r, dict) else type(r).__name__,
               [p.split("=")[0].strip() for p in rh.get("Set-Cookie", "").split(",") if "=" in p],
               jar_names()))
    except Exception:
        print("  lookup/v2/<adsid> -> HTTP %d (%d bytes) not a plist" % (st, len(raw)))
    url = urls.get("postData") or "https://gsas.apple.com/grandslam/GsService2/postdata"
    # hagezi/dns-blocklists#3255 has the REAL akd capture (gsas CNAMEs to ma-gsa-hb-prod: this is
    # the periodic device HEARTBEAT, every ~2-3 days -- why no public client implements it). It
    # shows the server reads the ADSID from two base64 headers, not the body (-80016 when absent):
    #   X-Apple-I-UrlSwitch-Info: base64(adsid:...)   X-Apple-HB-Token: base64(adsid:hb_token)
    # with hb_token = spd t[com.apple.gs.idms.hb].token, plus the plain anisette headers and NO
    # identity token. Body carries device data (sn; imei/iccid/phone on a modem device).
    empty = {"Header": {"Version": "1.0.1"}, "Request": {}}
    no_token = {k: v for k, v in h.items() if k.lower() != "x-apple-identity-token"}
    hb_tok = ((session.get("t") or {}).get("com.apple.gs.idms.hb") or {}).get("token")
    hb_hdr = b64((adsid + ":" + hb_tok).encode()) if isinstance(hb_tok, str) else None
    urlswitch_idms = b64((adsid + ":" + idms).encode())
    urlswitch_hb = hb_hdr
    urlswitch_plain = b64(adsid.encode())
    claimed_body = {"Header": {}, "Request": {"cpd": {"bootstrap": True, "icscrec": True,
                    "pbe": False, "prkgen": True, "svct": "iCloud"},
                    "sn": h.get("X-Apple-I-SRL-NO", "")}}
    # fairplay-79: the DEVICE's postdata carries X-Apple-HB-Token, X-Apple-I-MD-LU, SRL-NO,
    # Client-Info, Device-Id, UrlSwitch-Info -- but NOT X-Apple-I-MD / MD-M / MD-RINFO (the
    # anisette OTP/MID/rinfo). Its first reply was 200 with Content-Length 0, not interval.
    # Does dropping the three MD headers turn hb+ptkn's 200/interval into 200/empty?
    dev_hdrs = {k: v for k, v in no_token.items()
                if k not in ("X-Apple-I-MD", "X-Apple-I-MD-M", "X-Apple-I-MD-RINFO")}
    hdr_serial = next((v for k, v in h.items() if k == "X-Apple-I-SRL-NO"), "")
    no_adsid = {k: v for k, v in dev_hdrs.items() if k.lower() != "x-apple-adsid"}
    experiments = [
        # exact DEVICE shape: UrlSwitch-Info + HB-Token + md headers + ptkn (+ sn in the body)
        ("device shape hb+urlswitch+md+ptkn", no_token,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms},
         {"Header": {}, "Request": {"ptkn": "AB" * 32, "sn": "MISMATCH00000"}}),
        # fairplay-84 (device, fairplay-75b): forcing the three MD headers onto the exact device
        # request did NOT fix the empty 200 -- the earlier "device shape hb+urlswitch+md+ptkn" only
        # ever paired MD-present headers with a MINIMAL 2-key body, never the device's own full
        # 17-key body (cdpStatus...ut) it actually sends alongside ptkn. These two isolate the body
        # itself, now with MD present in both: one with the device's native (mismatched) serial,
        # one with the header's own serial, to tell body-shape and sn apart.
        ("full device body (18 keys) + MD present + native sn", no_token,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms},
         {"Header": {},
          "Request": {"cdpStatus": 0, "circleStatus": 0, "clbg": 0, "clcg": 0, "clhs": 0,
                       "dc": 0, "dec": 0, "dn": 0, "event": 0, "loc": 0, "otStatus": 0,
                       "prkgen": 0, "prtn": 0, "rep": 0, "services": 0,
                       "sn": "MISMATCH00000", "ut": 0, "ptkn": "AB" * 32}}),
        ("full device body (18 keys) + MD present + header's own sn", no_token,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms},
         {"Header": {},
          "Request": {"cdpStatus": 0, "circleStatus": 0, "clbg": 0, "clcg": 0, "clhs": 0,
                       "dc": 0, "dec": 0, "dn": 0, "event": 0, "loc": 0, "otStatus": 0,
                       "prkgen": 0, "prtn": 0, "rep": 0, "services": 0,
                       "sn": hdr_serial, "ut": 0, "ptkn": "AB" * 32}}),
        # fairplay-82: the device's FIRST postdata carries NO cfuids/noptkn, but 17 fields; the
        # second adds cfuids+noptkn and answers interval. Reproduce the first body: all the
        # device keys (with the native sn != header SRL-NO) and no cfuids/noptkn.
        ("first-body replica (no cfuids/noptkn, native sn)", dev_hdrs,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms},
         {"Header": {},
          "Request": {"cdpStatus": 0, "circleStatus": 0, "clbg": 0, "clcg": 0, "clhs": 0,
                       "dc": 0, "dec": 0, "dn": 0, "event": 0, "loc": 0, "otStatus": 0,
                       "prkgen": 0, "prtn": 0, "rep": 0, "services": 0,
                       "sn": "MISMATCH00000", "ut": 0, "ptkn": "AB" * 32}}),
        ("device shape without sn mismatch", no_token,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms},
         {"Header": {}, "Request": {"ptkn": "AB" * 32, "sn": hdr_serial}}),
        ("hb+ptkn WITH md headers (host pass)", no_token, {"X-Apple-HB-Token": hb_hdr},
         {"Header": {}, "Request": {"ptkn": "AB" * 32}}),
        ("hb+ptkn WITHOUT md headers (device shape)", dev_hdrs, {"X-Apple-HB-Token": hb_hdr},
         {"Header": {}, "Request": {"ptkn": "AB" * 32}}),
        ("hb+ptkn WITHOUT md/ADSID (device shape)", no_adsid, {"X-Apple-HB-Token": hb_hdr},
         {"Header": {}, "Request": {"ptkn": "AB" * 32}}),
        ("hb+urlswitch(idms)", no_token,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms}, empty),
        ("urlswitch(idms) only", no_token, {"X-Apple-I-UrlSwitch-Info": urlswitch_idms}, empty),
        ("hb only", no_token,
         {"X-Apple-HB-Token": hb_hdr} if hb_hdr else {}, empty),
        ("urlswitch=hb both", no_token,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_hb}
         if hb_hdr else {}, empty),
        ("urlswitch=adsid plain", no_token, {"X-Apple-I-UrlSwitch-Info": urlswitch_plain}, empty),
        ("hb+urlswitch+claimed body", no_token,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms}, claimed_body),
        # kitchen sink: the identity token too (in case the check-in wants the whole set)
        ("hb+urlswitch+idtoken", h,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms}, empty),
        # mismatch probe: the real capture has sn == X-Apple-I-SRL-NO; a divergent body serial
        # should be rejected if the server cross-checks them (the suspected device-side failure)
        ("hb+urlswitch+sn mismatch", no_token,
         {"X-Apple-HB-Token": hb_hdr, "X-Apple-I-UrlSwitch-Info": urlswitch_idms},
         {"Header": {}, "Request": {"sn": "MISMATCH00000"}}),
        # run6 moved the error to -800012 "Push token is invalid." as soon as X-Apple-HB-Token
        # was present: the check-in now wants ptkn (the real capture carries a64-hex APNs token).
        ("hb+ptkn fake64", no_token, {"X-Apple-HB-Token": hb_hdr},
         {"Header": {}, "Request": {"ptkn": "AB" * 32}}),
        ("hb+ptkn fake64+sn", no_token, {"X-Apple-HB-Token": hb_hdr},
         {"Header": {}, "Request": {"ptkn": "AB" * 32,
                                     "sn": h.get("X-Apple-I-SRL-NO", "")}}),
        ("hb+ptkn lower+claimed", no_token, {"X-Apple-HB-Token": hb_hdr},
         {"Header": {}, "Request": {"ptkn": ("ab" * 32),
                                     "sn": h.get("X-Apple-I-SRL-NO", ""),
                                     "cpd": {"bootstrap": True, "icscrec": True,
                                             "pbe": False, "prkgen": True, "svct": "iCloud"}}}),
        ("token control", h, {}, empty),
    ]
    if hb_hdr is None:
        print("  WARNING: spd has no com.apple.gs.idms.hb token; hb experiments degraded")
    for name, base_h, extra, payload in experiments:
        hh = dict(base_h)
        hh.update(extra)
        st, raw, rh = http(url, hh, plistlib.dumps(payload, fmt=plistlib.FMT_XML), "POST")
        line = "  postdata [%s] -> HTTP %d (%d bytes)" % (name, st, len(raw))
        try:
            r = plistlib.loads(raw)
            R = r.get("Response") if isinstance(r, dict) else None
            if isinstance(R, dict):
                St = R.get("Status") or {}
                line += " Response keys=%s Status={%s}" % (
                    sorted(R.keys()),
                    ", ".join("%s=%r" % (k, St[k]) for k in ("ec", "hsc", "em", "au") if k in St))
            elif isinstance(r, dict):
                # a top-level {ec, em} IS the answer: show the code and Apple's message
                line += " top={%s}" % ", ".join("%s=%r" % (k, r[k]) for k in sorted(r))
            else:
                line += " top=%s" % type(r).__name__
        except Exception:
            line += " body=[%s]" % raw[:160].decode("utf-8", "replace").replace("\n", " ")
        line += " resp-h=[%s]" % ", ".join(sorted(rh))
        if rh.get("WWW-Authenticate"):
            line += " www-auth=%r" % rh["WWW-Authenticate"][:200]
        print(line)
    print("  jar after postdata: %s" % jar_names())


def probe_native_auth_stage(hdrs, cpd, session, email, password):
    """fairplay-85 (device, fairplay-75b log): gsas.../postdata now answers {interval:...} (the
    fairplay-84 body-stripping fix works), but the App Store login still fails right after --
    "Unknown dialog from error: (null)" / "Encountered an unrecognized authentication failure."
    This message follows accountsd's own POST auth.itunes.apple.com/auth/v1/native (password
    sign-in to the STORE, separate from the AuthKit/GSA identity flow we had been chasing): our
    on-device capture hook cannot read its reply ("AMSURLDelegateProxy has no URLSession methods"),
    so replay it here, off-device, where the real HTTP response is visible. Fields/headers are the
    device's own capture (fairplay-85 log line 276): appleId, createSession, credentialSource,
    deviceOffersCheck, guid, isSilentAuthentication, password, passwordSettings, rmp, serialNumber;
    X-Apple-ADSID, X-Apple-Client-Application, X-Apple-I-Client-Time, X-Apple-I-Locale, X-Apple-I-MD
    (+-M/-RINFO), X-Apple-I-TimeZone, X-Apple-Ignore-Account-Conversion, X-Apple-Store-Front,
    X-Apple-Tz, X-DSID. The password never appears in any printed line."""
    adsid = session.get("adsid")
    dsid = session.get("DsPrsId")
    if not (isinstance(adsid, str) and dsid):
        print("  native: the session has no adsid/DsPrsId")
        return
    h = {k: v for k, v in hdrs.items() if k.lower() not in ("x-apple-identity-token",)}
    h["Content-Type"] = "application/x-www-form-urlencoded"
    h["Accept"] = "*/*"
    h["X-Apple-ADSID"] = adsid
    h["X-DSID"] = str(dsid)
    h["X-Apple-Client-Application"] = "Software"
    h["X-Apple-I-Client-Time"] = now_utc()
    h["X-Apple-I-Locale"] = "en_US"
    h["X-Apple-I-TimeZone"] = "UTC"
    h["X-Apple-Tz"] = "0"
    h["X-Apple-Ignore-Account-Conversion"] = "true"
    devid = h.get("X-Mme-Device-Id", str(uuid.uuid4()).upper())
    serial = h.get("X-Apple-I-SRL-NO", "")
    url = "https://auth.itunes.apple.com/auth/v1/native"
    # fairplay-86/87 (host): 30+ variants of body encoding, Authorization, User-Agent, storefront
    # and guid all answered BYTE-IDENTICAL empty 200s with the same Daiquiri edge headers -- not a
    # client-identity or body-shape problem. fairplay-88/89: majd/ipatool#522/#525 point at a
    # missing SAP-200 "X-Apple-ActionSignature" header instead; see below.
    # fairplay-93 (NamiOS swfp.md L4/L8, relayed by the maintainer): what actually distinguishes a
    # native-auth call that gets X-Apple-AMD-Action: SP from one the edge drops silently is the
    # SHIM, not the SAP signature alone: a consistent 6-byte-hex deviceGUID (the same shape as this
    # fork's store_guid in identity.json) across the body's "guid", AMSDevice.deviceGUID and the
    # store-AMD identity; a real Store AMD pair (X-Apple-AMD/-AMD-M, type 2, separate from the
    # AuthKit MD) on the request; and a Configurator-style User-Agent. A mismatched/too-long
    # hardware id (the AuthKit UDID, 25+ chars) makes the edge answer empty in a few ms with a
    # 1-hour Retry-After instead. Provision a REAL Store AMD pair with the same guid via
    # GSA_PROBE_STORE_AMD_HELPER (core/tools/store-amd-probe.mm, online, no device/account).
    guid = devid.replace("-", "").upper()[:12]
    amd_helper = os.environ.get("GSA_PROBE_STORE_AMD_HELPER", "/private/tmp/store-amd-probe")
    if os.path.exists(amd_helper):
        try:
            result = subprocess.run([amd_helper, guid], stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, timeout=40)
            out = result.stdout.decode()
            amd = dict(line.split("=", 1) for line in out.splitlines() if "=" in line)
            if result.returncode == 0 and amd.get("AMD") and amd.get("AMD_M"):
                h["X-Apple-AMD"] = amd["AMD"]
                h["X-Apple-AMD-M"] = amd["AMD_M"]
                print("  native auth: store-amd-probe provisioned a real AMD pair (guid=%s)" % guid)
            else:
                print("  native auth: store-amd-probe failed: %s" %
                      result.stderr.decode(errors="replace").strip().splitlines()[-1:])
        except Exception as exc:
            print("  native auth: store-amd-probe error: %s" % exc)
    else:
        print("  native auth: no GSA_PROBE_STORE_AMD_HELPER at %s -- no X-Apple-AMD" % amd_helper)
    h["User-Agent"] = "Configurator/2.21"
    h["X-Apple-Store-Front"] = "143503-2,29"
    h["X-Set-Apple-Store-Front"] = "143503-2,29"
    h["Content-Type"] = "text/x-xml-plist"
    body = plistlib.dumps({
        "appleId": email, "password": password, "createSession": True,
        "credentialSource": "local", "deviceOffersCheck": True, "guid": guid,
        "isSilentAuthentication": False, "rmp": 0, "serialNumber": serial,
        "passwordSettings": {"free": True, "paid": True},
    }, fmt=plistlib.FMT_XML)

    # fairplay-107 (host): the ipatool reference login (pkg/appstore/appstore_login.go
    # loginRequest) reached the 2FA step against this same account, where every probe
    # variant above got an empty 200. Its body/headers differ in exactly these ways:
    # body keys {appleId, attempt:"1", guid, password, rmp:"0", why:"signIn"} (no
    # createSession/credentialSource/deviceOffersCheck/isSilentAuthentication/
    # serialNumber/passwordSettings), Content-Type application/x-apple-plist, and the
    # Configurator UA with the macOS 27.0.1 suffix. Add that exact shape here, signed by
    # both signers below, to isolate wire-shape from signer implementation.
    body_ipatool = plistlib.dumps({
        "appleId": email, "attempt": "1", "guid": guid, "password": password,
        "rmp": "0", "why": "signIn",
    }, fmt=plistlib.FMT_XML)

    # fairplay-89 (host): majd/ipatool#522/#525 -- auth/v1/native (and the legacy MZFinance
    # authenticate it replaced) now requires a SAP-200 "X-Apple-ActionSignature" header, a
    # signature over the exact serialized body. This fork's apple-auth SapSession engine already
    # does that protocol in pure software (confirmed live against Apple in
    # core/tools/sap-online-host-test.sh); sign the real body with it here via the
    # GSA_PROBE_SAP_SIGNER helper (core/tools/sap-sign-probe.cpp) and compare signed vs. unsigned.
    signer = os.environ.get("GSA_PROBE_SAP_SIGNER", "/private/tmp/sap-sign-probe")
    signature_b64 = None
    if os.path.exists(signer):
        try:
            result = subprocess.run([signer], input=body, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, timeout=40)
            if result.returncode == 0 and result.stdout:
                signature_b64 = result.stdout.decode()
                print("  native auth: sap-sign-probe signed the body (%d bytes -> %d b64 chars)" %
                      (len(body), len(signature_b64)))
            else:
                print("  native auth: sap-sign-probe failed: %s" %
                      result.stderr.decode(errors="replace").strip().splitlines()[-1:])
        except Exception as exc:
            print("  native auth: sap-sign-probe error: %s" % exc)
    else:
        print("  native auth: no GSA_PROBE_SAP_SIGNER at %s -- skipping signed attempt" % signer)

    # fairplay-106 (host): A/B signer comparison ordered by the maintainer. The apple-auth
    # signature above reimplements SAP-200 with no hardware binding (SapSession takes only
    # cert/platform/entropy); ipatool's internal/sap runs Apple's own CommerceKit/CommerceCore/
    # CoreFP under Unicorn and binds the 6-byte hardware ID into Initialize/Exchange. Same body,
    # same guid identity, same endpoint -- only the signer differs. SAP signatures carry a random
    # nonce, so compare the SERVER RESPONSE, not the bytes. Helper: GSA_PROBE_IPATOOL_SIGNER
    # (cmd/sapsigner built inside the ipatool module; args: hardware-hex, body on stdin).
    ipatool_signature_b64 = None
    ipatool_signer = os.environ.get("GSA_PROBE_IPATOOL_SIGNER", "/private/tmp/ipatool-sap-signer")
    if os.path.exists(ipatool_signer):
        try:
            result = subprocess.run([ipatool_signer, guid], input=body, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, timeout=300)
            if result.returncode == 0 and result.stdout:
                ipatool_signature_b64 = result.stdout.decode().strip()
                print("  native auth: ipatool-sap-signer signed the body (%d bytes -> %d b64 chars, hardware=%s)" %
                      (len(body), len(ipatool_signature_b64), guid))
            else:
                print("  native auth: ipatool-sap-signer failed: %s" %
                      result.stderr.decode(errors="replace").strip().splitlines()[-1:])
        except Exception as exc:
            print("  native auth: ipatool-sap-signer error: %s" % exc)
    else:
        print("  native auth: no GSA_PROBE_IPATOOL_SIGNER at %s -- skipping ipatool-signed attempt" % ipatool_signer)

    # fairplay-99 (host): a pasted, independently-verified GitHub commit (UniXNU/AppleAuthStore
    # @5dcd67f, compat/AppleAuthStoreCompat.mm:6013-6095, fetched and read here before acting on
    # it) rewrites this exact POST to /auth/v1/native/fast for accountsd with loopback anisette
    # active, keeping every header and the body verbatim -- no SAP signature, no extra identity.
    # Worth a host-only try before anything else: same body/headers, just the path changed.
    # fairplay-107: sign the ipatool-shaped body with both signers (same wire shape as the
    # reference client that reached the 2FA step) and send it with the full Configurator UA.
    def _sign_with(helper, args, payload):
        try:
            r = subprocess.run([helper] + args, input=payload, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, timeout=300)
            return r.stdout.decode().strip() if r.returncode == 0 and r.stdout else None
        except Exception:
            return None
    sig_ipatoolshape_ours = _sign_with(signer, [], body_ipatool) if os.path.exists(signer) else None
    sig_ipatoolshape_real = _sign_with(ipatool_signer, [guid], body_ipatool) if os.path.exists(ipatool_signer) else None
    ipatool_shape_headers = dict(h)
    ipatool_shape_headers["Content-Type"] = "application/x-apple-plist"
    ipatool_shape_headers["User-Agent"] = "Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6"
    attempts = [("unsigned", url, {}, 1),
                ("signed", url, {"X-Apple-ActionSignature": signature_b64} if signature_b64 else None, 1),
                ("ipatool-shape unsigned", url, {}, 1, body_ipatool, ipatool_shape_headers),
                ("ipatool-shape signed [apple-auth]", url, {"X-Apple-ActionSignature": sig_ipatoolshape_ours} if sig_ipatoolshape_ours else None, 1, body_ipatool, ipatool_shape_headers),
                ("ipatool-shape signed [ipatool]", url, {"X-Apple-ActionSignature": sig_ipatoolshape_real} if sig_ipatoolshape_real else None, 1, body_ipatool, ipatool_shape_headers),
                # fairplay-106: identical request, only the signer differs (real Apple code
                # under Unicorn, hardware-bound session vs apple-auth reimplementation).
                ("signed [ipatool]", url, {"X-Apple-ActionSignature": ipatool_signature_b64} if ipatool_signature_b64 else None, 1),
                # fairplay-101: /fast answers a DIFFERENT, varying status each run (400 with
                # Content-Type text/xml, 204, 302 -- seen across three runs, routed to a distinct
                # commerce pod, x-daiquiri-instance ending "-sketchy-int-001-st" on the 400, not the
                # usual "-l7services-int-003-st") -- the same probabilistic-gate pattern fairplay-92
                # found on mzfinance, but on a backend that is clearly reachable and different.
                # Retry it, like mzfinance, to see if a real body ever comes through.
                ("unsigned /fast", url + "/fast", {}, 3),
                ("signed /fast", url + "/fast",
                 {"X-Apple-ActionSignature": signature_b64} if signature_b64 else None, 3),
                # fairplay-102: two independent sources read after fairplay-101 (majd/ipatool#485,
                # a real closed issue -- k1rp14's comment says the endpoint needs a TRAILING SLASH,
                # "/auth/v1/native/fast/", without which they got 301/403; and tiann/iauth's real
                # compatibility.md, which independently describes the same rewrite with the same
                # trailing slash) converge on a detail we were missing: "/fast" alone, no slash.
                # Cheap to test before anything else.
                ("unsigned /fast/", url + "/fast/", {}, 3),
                ("signed /fast/", url + "/fast/",
                 {"X-Apple-ActionSignature": signature_b64} if signature_b64 else None, 3)]
    for attempt_spec in attempts:
        label, target_url, extra_headers, tries = attempt_spec[:4]
        req_body = attempt_spec[4] if len(attempt_spec) > 4 else body
        base_h = attempt_spec[5] if len(attempt_spec) > 5 else h
        if extra_headers is None:
            continue
        h2 = dict(base_h)
        h2.update(extra_headers)
        for attempt_no in range(1, tries + 1):
            this_label = label if tries == 1 else "%s try %d" % (label, attempt_no)
            # fairplay-100: "signed /fast" came back 302 (not 404/200-empty) -- the first real
            # response difference on this endpoint in dozens of tries. http_post_keep_method()
            # follows it without degrading the POST into a GET, the fairplay-91 fix for mzfinance.
            st, raw, rh, final_url = http_post_keep_method(target_url, h2, req_body)
            rh_lower = {str(k).lower(): v for k, v in rh.items()}
            line = "  native auth [%s] -> HTTP %d (%d bytes) url=%s amd-action=%s retry-after=%s" % (
                this_label, st, len(raw), final_url, rh_lower.get("x-apple-amd-action"), rh_lower.get("Retry-After", rh.get("Retry-After")))
            if raw:
                try:
                    r = plistlib.loads(raw)
                except Exception:
                    r = None
                if isinstance(r, dict):
                    fail = (r.get("failureType"), r.get("customerMessage"))
                    line += " top=%s failureType=%s customerMessage=%s" % (
                        sorted(r.keys()), fail[0], fail[1])
                    # fairplay-110: dump the full body on the SM action (small, no secrets:
                    # m-allowed/pings/customerMessage) so the next provisioning step is visible.
                    if "SM" in str(r.get("customerMessage") or ""):
                        line += " body-full=%r" % (r,)
                else:
                    line += " body (first 200): %r" % raw[:200]
            line += " resp-h=[%s]" % ", ".join("%s=%r" % (k, rh[k]) for k in sorted(rh))
            print(line)
            if st not in (200, 204, 301, 302, 400, 403, 404, 503):
                break
            if attempt_no < tries:
                time.sleep(3)
        # fairplay-93/104: a real client gets X-Apple-AMD-Action: SP, then POSTs (not GETs)
        # auth/v1/otp/1.5/finish with a plist body {guid, clientData} before the server answers
        # the POST for real (st=0, ~2688 B) -- confirmed on-device in fairplay-98's own capture of
        # amsaccountsd's real store-AMD provisioning, which hits this exact endpoint with those
        # exact two keys. The old GET-with-no-body here never matched that shape; fixed even though
        # our account never gets offered SP in the first place (see FAIRPLAY-APPSTORE.md fairplay-98).
        # fairplay-110: the action header arrives lowercase (x-apple-amd-action) and the
        # challenge in x-apple-amd-data; SM is the same provisioning family as SP.
        # fairplay-116 (host): RP (validated chain, fairplay-115): re-provision -- drop the
        # AuthKit I-MD headers and retry the same signed body once; SP then arrives.
        if rh_lower.get("x-apple-amd-action") == "RP":
            h_rp = {k: v for k, v in h2.items() if k.lower() not in (
                "x-apple-i-md", "x-apple-i-md-m", "x-apple-i-md-rinfo")}
            st_rp, raw_rp, rh_rp = http(url, h_rp, req_body, "POST")
            low_rp = {str(k).lower(): v for k, v in rh_rp.items()}
            print("  native auth [%s]: RP -> retry without I-MD* -> HTTP %d (%d bytes) amd-action=%s" %
                  (label, st_rp, len(raw_rp), low_rp.get("x-apple-amd-action")))
            # feed the SP that follows into the provisioning handling below
            rh = rh_rp
            rh_lower = low_rp
        if rh_lower.get("x-apple-amd-action") in ("SP", "SM"):
            amd_data = rh_lower.get("x-apple-amd-data") or ""
            print("  native auth [%s]: amd-action=%s data=%d chars" % (label, rh_lower.get("x-apple-amd-action"), len(amd_data)))
            # fairplay-111: the raw finish (echoing the challenge as clientData) is HTTP 500
            # (fairplay-110); the clientData must come from a real ADI ProvisioningSession
            # over this challenge. native-provision-probe (core/tools/native-provision-probe.mm)
            # does begin->POST otp/1.5/finish->finish and prints the fresh AMD pair; retry the
            # native POST with it (re-signed, since the body is unchanged only the headers move).
            prov_helper = os.environ.get("GSA_PROBE_NATIVE_PROVISION_HELPER", "/private/tmp/native-provision-probe")
            prov_env = dict(os.environ)
            prov_env.setdefault("GSA_PROBE_NATIVE_STATE_DIR", "/private/tmp/gsa-probe-native-state")
            fresh_amd = None
            if os.path.exists(prov_helper):
                try:
                    pres = subprocess.run([prov_helper, guid, amd_data], stdout=subprocess.PIPE,
                                           stderr=subprocess.PIPE, timeout=120, env=prov_env)
                    pout = pres.stdout.decode()
                    pd = dict(line.split("=", 1) for line in pout.splitlines() if "=" in line)
                    if pres.returncode == 0 and pd.get("AMD") and pd.get("AMD_M"):
                        fresh_amd = pd
                        print("  native auth [%s]: obtained AMD pair via helper (amd=%d chars, amd_m=%d chars)" %
                              (label, len(pd["AMD"]), len(pd["AMD_M"])))
                    else:
                        print("  native auth [%s]: provision helper failed rc=%d: %s" %
                              (label, pres.returncode, pres.stderr.decode(errors="replace").strip().splitlines()[-1:]))
                except Exception as exc:
                    print("  native auth [%s]: provision helper error: %s" % (label, exc))
            else:
                print("  native auth [%s]: no GSA_PROBE_NATIVE_PROVISION_HELPER at %s" % (label, prov_helper))
            if fresh_amd:
                h3 = dict(h2)
                h3["X-Apple-AMD"] = fresh_amd["AMD"]
                h3["X-Apple-AMD-M"] = fresh_amd["AMD_M"]
                st3, raw3, rh3 = http(url, h3, req_body, "POST")
                extra = ""
                try:
                    r3 = plistlib.loads(raw3)
                    if isinstance(r3, dict):
                        extra = " top=%s failureType=%s customerMessage=%s" % (
                            sorted(r3.keys()), r3.get("failureType"), r3.get("customerMessage"))
                except Exception:
                    extra = " body=%r" % raw3[:160]
                print("  native auth [%s]: retry after provisioning -> HTTP %d (%d bytes)%s" %
                      (label, st3, len(raw3), extra))
                # fairplay-107/110: after provisioning the next native answer is the 2FA step
                # (ErrAuthCodeRequired on the reference client). If the body asks for a code and
                # no code was supplied yet, a fresh GSA_PROBE_2FA_CODE retry is the step-3 flow;
                # log the ask explicitly so the maintainer knows when to send the code.
                # fairplay-116: MZFinance.BadLogin.Configurator_message after provisioning is
                # the server's "2FA required" signal (fairplay-115), not a credential failure.
                # With GSA_PROBE_2FA_CODE present (maintainer-supplied, at trigger time only),
                # retry once in this same session with password+code, re-signed.
                if extra and "BadLogin" in extra:
                    print("  native auth [%s]: 2FA required (BadLogin after provisioning)" % label)
                    code_2fa = os.environ.get("GSA_PROBE_2FA_CODE", "")
                    if code_2fa:
                        body_2fa = plistlib.dumps({
                            "appleId": email, "attempt": "1", "guid": guid,
                            "password": password + code_2fa, "rmp": "0", "why": "signIn",
                        }, fmt=plistlib.FMT_XML)
                        sig_2fa = (_sign_with(signer, [], body_2fa) if os.path.exists(signer) else None) or (
                            _sign_with(ipatool_signer, [guid], body_2fa) if os.path.exists(ipatool_signer) else None)
                        h4 = dict(h3)
                        if sig_2fa:
                            h4["X-Apple-ActionSignature"] = sig_2fa
                        st4, raw4, rh4 = http(url, h4, body_2fa, "POST")
                        low4 = {str(k).lower(): v for k, v in rh4.items()}
                        has_token = False
                        extra4 = ""
                        try:
                            r4 = plistlib.loads(raw4)
                            if isinstance(r4, dict):
                                has_token = bool(r4.get("passwordToken"))
                                extra4 = " top=%s customerMessage=%s passwordToken_present=%s" % (
                                    sorted(r4.keys()), r4.get("customerMessage"), has_token)
                        except Exception:
                            extra4 = " bytes=%d" % len(raw4)
                        print("  native auth [%s]: 2FA retry -> HTTP %d (%d bytes) amd-action=%s%s" %
                              (label, st4, len(raw4), low4.get("x-apple-amd-action"), extra4))
                elif raw3 and b"Configurator" in raw3:
                    print("  native auth [%s]: server is asking for the 2FA step -- supply the code now" % label)

    # fairplay-123 (host): dedicated reproduction of the VALIDATED chain (fairplay-115), in one
    # continuous session of its own. Divergences this fixes vs the generic attempts above:
    # (a) body is the full 11-field shape, re-signed on EVERY attempt (fresh SAP session per
    # attempt like the reference; a reused signature over a changed header set is not the same);
    # (b) the authenticated attempt carries only the final minimal header set from the wirelog
    # (Accept-Encoding/Language, ActionSignature, Amd/-M, Client-Application, Tz -- no session
    # excess, no I-MD/Lu/Rinfo/Srl-No/TimeZone/Locale/Client-Time, no ADSID/DSID/Cookie);
    # (c) RP (with stale AMD) -> SP (Md-Lu only, plus Client-Time/Srl-No) -> finish -> retry.
    # Runs by default in this stage; GSA_PROBE_VALIDATED_CHAIN=0 skips it. No 2FA code is read
    # until the server actually asks (BadLogin), and then only from GSA_PROBE_2FA_CODE.
    if os.environ.get("GSA_PROBE_VALIDATED_CHAIN", "1") == "1":
        jar_vc = cookiejar.CookieJar()
        opener_vc = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(jar_vc), _NoRedirect())
        def vc_post(u, hdrs, body_bytes):
            req = urllib.request.Request(u, data=body_bytes, headers=hdrs, method="POST")
            try:
                with opener_vc.open(req, timeout=30) as r:
                    return r.status, r.read(), dict(r.headers)
            except urllib.error.HTTPError as e:
                return e.code, e.read(), dict(e.headers)
        def vc_body(pw):
            return plistlib.dumps({
                "appleId": email, "attempt": "1", "createSession": True,
                "credentialSource": 0, "deviceOffersCheck": "true", "guid": guid,
                "isSilentAuthentication": False, "password": pw,
                "passwordSettings": {"free": "always", "paid": "always"},
                "rmp": "0", "why": "signIn",
            }, fmt=plistlib.FMT_XML)
        # fairplay-127e: signer selection for THIS chain only (GSA_PROBE_CHAIN_SIGNER):
        # 'apple-auth' (default, vendored reimplementation, same as the device) or 'ipatool'
        # (real Apple CommerceKit/CommerceCore/CoreFP under Unicorn via GSA_PROBE_IPATOOL_SIGNER).
        # Everything else -- body, headers, endpoint, AMD mint -- stays identical, so a pass/fail
        # flip isolates the SAP signer implementation. NOTE: ipatool_signer creates a FRESH SAP
        # session per call (subprocess per attempt), like apple-auth here; a truly continuous
        # session would need a persistent signer process, not tested by this switch.
        chain_signer_mode = os.environ.get("GSA_PROBE_CHAIN_SIGNER", "apple-auth")
        if chain_signer_mode == "ipatool":
            print("  validated-chain: signer=ipatool (%s)" % ("present" if os.path.exists(ipatool_signer) else "MISSING -- falling back to apple-auth"))
        # fairplay-127f: continuous apple-auth SAP session (signer --serve): ONE subprocess for
        # the whole chain, setup once, sign per attempt over a line protocol. Started lazily on
        # first use; closed at the end of the chain block. Falls back to per-call signing on error.
        _vc_serve = {"proc": None, "ready": False, "stderr_lines": []}
        def _vc_serve_drain(proc):
            # fairplay-127f (re-review ALTA): drain stderr continuously so the pipe never fills;
            # lines are only kept in memory (never printed -- may contain curl diagnostics).
            try:
                for _line in proc.stderr:
                    _vc_serve["stderr_lines"].append(_line)
            except Exception:
                pass
        def _vc_readline_timeout(stream, timeout_s):
            # select()-bounded readline for the continuous signer's stdout (text mode buffered
            # reader: select on the raw fd, then readline once data is ready).
            fd = stream.fileno()
            r, _, _ = select.select([fd], [], [], timeout_s)
            if not r:
                return None
            return stream.readline()
        def _vc_sign_continuous(body_bytes):
            try:
                if _vc_serve["proc"] is None:
                    _vc_serve["proc"] = subprocess.Popen([signer, "--serve"], stdin=subprocess.PIPE,
                                                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1)
                    print("  validated-chain: continuous SAP signer started")
                    t = threading.Thread(target=_vc_serve_drain, args=(_vc_serve["proc"],), daemon=True)
                    t.start()
                    # wait for READY (setup includes 2 curls, up to ~80s) before first write
                    deadline = time.time() + 90
                    ready = False
                    while time.time() < deadline:
                        if any("READY" in ln for ln in _vc_serve["stderr_lines"]):
                            ready = True; break
                        if _vc_serve["proc"].poll() is not None:
                            break
                        time.sleep(0.2)
                    _vc_serve["ready"] = ready
                    if not ready:
                        print("  validated-chain: continuous signer not READY in 90s -- falling back to per-call")
                        _vc_close_signer()
                        return _sign_with(signer, [], body_bytes) if os.path.exists(signer) else None
                    print("  validated-chain: continuous SAP session ready")
                p = _vc_serve["proc"]
                p.stdin.write(base64.b64encode(body_bytes).decode() + "\n"); p.stdin.flush()
                out_line = _vc_readline_timeout(p.stdout, 45)
                if out_line is None:
                    print("  validated-chain: continuous signer timeout/EOF -- falling back to per-call")
                    _vc_close_signer()
                    return _sign_with(signer, [], body_bytes) if os.path.exists(signer) else None
                if not out_line:
                    print("  validated-chain: continuous signer EOF -- falling back to per-call")
                    _vc_serve["proc"] = None
                    return _sign_with(signer, [], body_bytes) if os.path.exists(signer) else None
                sig = out_line.strip()
                return sig or None
            except Exception as exc:
                print("  validated-chain: continuous signer error: %s" % exc)
                _vc_serve["proc"] = None
                return _sign_with(signer, [], body_bytes) if os.path.exists(signer) else None
        def _vc_close_signer():
            p = _vc_serve.get("proc")
            if p is not None:
                try:
                    p.stdin.close(); p.wait(timeout=10)
                except Exception:
                    try: p.kill()
                    except Exception: pass
                _vc_serve["proc"] = None
        # fairplay-127f (re-review MÉDIA-1): guarantee the continuous signer is reaped even if
        # the chain block raises (URLError etc.) before its explicit close at the block end.
        atexit.register(_vc_close_signer)
        def vc_sign(body_bytes):
            if chain_signer_mode == "ipatool" and os.path.exists(ipatool_signer):
                return _sign_with(ipatool_signer, [guid], body_bytes)
            if chain_signer_mode == "apple-auth-continuous":
                return _vc_sign_continuous(body_bytes)
            return _sign_with(signer, [], body_bytes) if os.path.exists(signer) else None
        def vc_headers(extra=None, amd_pair=None, minimal_final=False):
            hh = {
                "Content-Type": "application/x-apple-plist",
                "User-Agent": "Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6",
                "Accept-Encoding": "br, gzip, deflate",
                "Accept-Language": "en",
                "X-Apple-Client-Application": "me.majd.ipatool",
                "X-Apple-Tz": "0",
            }
            if not minimal_final:
                # attempts 1-2 of the validated wire: client-time/locale/timezone/srl-no/Md-Lu(+Rinfo)
                hh["X-Apple-I-Client-Time"] = now_utc()
                hh["X-Apple-Locale"] = "en_US"
                hh["X-Apple-I-TimeZone"] = "Local"
                hh["X-Apple-I-Srl-No"] = "0"
                lu = h.get("X-Apple-I-MD-LU") or h.get("X-Apple-I-MD")  # AuthKit machine hash if present
                if lu: hh["X-Apple-I-Md-Lu"] = lu
            if amd_pair:
                hh["X-Apple-Amd"] = amd_pair["AMD"]
                hh["X-Apple-Amd-M"] = amd_pair["AMD_M"]
            if extra: hh.update(extra)
            return hh
        def vc_attempt(label_vc, pw, headers_vc):
            b = vc_body(pw)
            sig = vc_sign(b)
            if sig: headers_vc = dict(headers_vc); headers_vc["X-Apple-ActionSignature"] = sig
            st_vc, raw_vc, rh_vc = vc_post(url, headers_vc, b)
            low_vc = {str(k).lower(): v for k, v in rh_vc.items()}
            cm = None
            try:
                d_vc = plistlib.loads(raw_vc)
                if isinstance(d_vc, dict): cm = d_vc.get("customerMessage")
            except Exception:
                pass
            print("  validated-chain:%s -> HTTP %d (%d bytes) amd-action=%s customerMessage=%s" %
                  (label_vc, st_vc, len(raw_vc), low_vc.get("x-apple-amd-action"), cm))
            return st_vc, raw_vc, rh_vc, low_vc, cm
        # stale AMD pair (from the store-amd-probe above, already in h) for attempt 1 -> RP
        stale_pair = None
        if h.get("X-Apple-AMD") and h.get("X-Apple-AMD-M"):
            stale_pair = {"AMD": h["X-Apple-AMD"], "AMD_M": h["X-Apple-AMD-M"]}
        head1 = vc_headers(amd_pair=stale_pair)
        # validated attempt 1 also carried Md-Rinfo; include it when available
        rinfo_v = h.get("X-Apple-I-MD-RINFO")
        if rinfo_v: head1["X-Apple-I-Md-Rinfo"] = rinfo_v
        _, _, _, low1, cm1 = vc_attempt("1-rp?", password, head1)
        if low1.get("x-apple-amd-action") == "RP" or (cm1 and "RP" in str(cm1)):
            head2 = vc_headers()  # Lu+Client-Time+Srl-No, no Amd stale (SP)
            _, _, _, low2, cm2 = vc_attempt("2-sp?", password, head2)
        elif low1.get("x-apple-amd-action") == "SM" or (cm1 and "SM" in str(cm1)):
            # fairplay-127b (host run): SM as the FIRST answer (no usable stale profile in this
            # state dir) -- retry clean (no Amd, Lu only) to earn the SP 347B challenge, instead
            # of feeding a 32B sync SIM to the provisioning helper with no persisted profile.
            print("  validated-chain: SM first -- retrying clean for SP")
            head2 = vc_headers()
            _, _, _, low2, cm2 = vc_attempt("2-sp?", password, head2)
        else:
            low2, cm2 = low1, cm1
        if low2.get("x-apple-amd-action") == "SP" or (cm2 and "SP" in str(cm2)):
            challenge_vc = low2.get("x-apple-amd-data") or ""
            # fairplay-129: optionally save the public SP challenge for the offline ADI vector
            # comparison (347B server nonce -- no account material in it). Off by default.
            _sp_capture = os.environ.get("GSA_PROBE_CAPTURE_SP", "")
            if _sp_capture and challenge_vc:
                try:
                    _raw = base64.b64decode(challenge_vc)
                    if len(_raw) == 347:
                        fd_cap = os.open(_sp_capture, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
                        os.write(fd_cap, challenge_vc.encode()); os.close(fd_cap)
                        print("  validated-chain: SP challenge captured (%d bytes) to %s" % (len(_raw), _sp_capture))
                except Exception:
                    pass
            prov_helper_vc = os.environ.get("GSA_PROBE_NATIVE_PROVISION_HELPER", "/private/tmp/native-provision-probe")
            prov_env_vc = dict(os.environ); prov_env_vc.setdefault("GSA_PROBE_NATIVE_STATE_DIR", "/private/tmp/gsa-probe-native-state")
            # fairplay-131: HW20 test state must not mix with the GUID6 profile; suffix the dir.
            if os.environ.get("GSA_PROBE_HW20") == "1":
                prov_env_vc["GSA_PROBE_NATIVE_STATE_DIR"] = prov_env_vc["GSA_PROBE_NATIVE_STATE_DIR"] + "-hw20"
                print("  validated-chain: HW20=1 (persisted 20-byte hardware, clean state dir)")
            # fairplay-127c: identity headers for the helper's finish (ipatool copies identity
            # minus I-MD/-M/-RINFO onto the finish POST). Values stay in env only, never printed.
            for _hn in ("X-Apple-I-MD-LU", "X-Mme-Device-Id", "X-MME-CLIENT-INFO", "X-Apple-I-Client-Time", "X-Apple-I-SRL-NO", "X-Apple-Locale", "X-Apple-I-TimeZone"):
                _hv = h.get(_hn) or h.get(_hn.title()) or h.get(_hn.upper())
                if _hv: prov_env_vc["GSA_PROBE_NATIVE_FINISH_" + _hn.upper()] = str(_hv)
            # fairplay-128: GSA_PROBE_CHAIN_ADI=real swaps ONLY the ADI implementation (provision +
            # mint) to the real-Apple helper (cmd/adihelper, Unicorn); signer/session/body/headers
            # stay identical, so this isolates apple_auth::adi vs real CoreADI. State is kept in a
            # SEPARATE dir (adi-state.json) so the two implementations never share a profile.
            chain_adi_real = os.environ.get("GSA_PROBE_CHAIN_ADI", "") == "real"
            adi_helper_vc = os.environ.get("GSA_PROBE_ADI_HELPER", "/private/tmp/ipatool-adihelper")
            if chain_adi_real:
                prov_env_vc["GSA_PROBE_NATIVE_STATE_DIR"] = prov_env_vc.get("GSA_PROBE_NATIVE_STATE_DIR", "/private/tmp/gsa-probe-native-state") + "-real"
                print("  validated-chain: ADI=real (%s)" % ("present" if os.path.exists(adi_helper_vc) else "MISSING -- falling back to apple-auth ADI"))
            # fairplay-130: GSA_PROBE_CHAIN_TRANSPORT=single runs the finish POST on THIS chain's
            # continuous opener (same jar/session as the native attempts) instead of the helper's
            # own ephemeral session: begin (crypto only) -> vc_post(finish) -> finish (crypto only).
            chain_single = os.environ.get("GSA_PROBE_CHAIN_TRANSPORT", "") == "single" and not chain_adi_real and os.environ.get("GSA_PROBE_CROSS_B", "") != "1"
            # fairplay-134 cell B: GSA_PROBE_CROSS_B=1 -- REAL generation (adihelper start-real
            # CPIM) x OUR finish (finish-external on the decrypted real body). Isolates whether
            # our consumption/presentation is at fault. Falls through to normal paths on failure.
            chain_cross_b = os.environ.get("GSA_PROBE_CROSS_B", "") == "1" and not chain_adi_real
            if os.environ.get("GSA_PROBE_CROSS_B", "") == "1" and chain_adi_real:
                print("  validated-chain: CROSS-B ignored (incompatible with GSA_PROBE_CHAIN_ADI=real)")
            fresh_vc = None
            if challenge_vc and chain_cross_b and os.path.exists(adi_helper_vc) and os.path.exists(prov_helper_vc):
                _td = "/private/tmp/cross-b-" + guid
                _sp_f = os.path.join(_td, "sp.b64"); _cp_f = os.path.join(_td, "cpim.b64"); _bd_f = os.path.join(_td, "body.b64")
                try:
                    print("  validated-chain: CROSS-B (real start x our finish)")
                    sr = subprocess.run([adi_helper_vc, "start-real", guid, challenge_vc],
                                        stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=300, env=prov_env_vc)
                    sd = dict(_l.split("=", 1) for _l in sr.stdout.decode().splitlines() if "=" in _l)
                    if sr.returncode == 0 and sd.get("CPIM"):
                        body_extract = os.environ.get("GSA_PROBE_BODY_EXTRACT", "/private/tmp/body-extract-probe")
                        os.makedirs(_td, mode=0o700, exist_ok=True)
                        try: os.chmod(_td, 0o700)
                        except Exception: pass
                        for _p, _v in ((_sp_f, challenge_vc), (_cp_f, sd["CPIM"])):
                            try: os.unlink(_p)
                            except FileNotFoundError: pass
                            fd_x = os.open(_p, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600); os.write(fd_x, _v.encode()); os.close(fd_x)
                        be = subprocess.run([body_extract, _sp_f, _cp_f, _bd_f], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
                        if be.returncode == 0:
                            try: os.chmod(_bd_f, 0o600)
                            except Exception: pass
                            # kbsync exactly as the validated chain builds it (GUID6, dsid ^0)
                            kb = subprocess.run([prov_helper_vc, "begin", guid, challenge_vc], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60, env=prov_env_vc)
                            kbd = dict(_l.split("=", 1) for _l in kb.stdout.decode().splitlines() if "=" in _l)
                            kbsync_b = kbd.get("KBSYNC", "")
                            if kb.returncode != 0 or not kbsync_b:
                                print("  validated-chain: CROSS-B begin(KBSYNC) failed rc=%d" % kb.returncode)
                                raise RuntimeError("cross-b kbsync")
                            fin_body = plistlib.dumps({"clientData": sd["CPIM"], "kbsync": kbsync_b}, fmt=plistlib.FMT_XML)
                            fin_hdrs = {"User-Agent": "Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6",
                                        "Content-Type": "application/x-apple-plist", "Accept": "*/*", "Connection": "close"}
                            for _hn in ("X-Apple-I-MD-LU", "X-Mme-Device-Id", "X-Mme-Client-Info", "X-Apple-I-Client-Time", "X-Apple-I-Srl-No", "X-Apple-Locale", "X-Apple-I-TimeZone"):
                                _hv4 = prov_env_vc.get("GSA_PROBE_NATIVE_FINISH_" + _hn.upper())
                                if _hv4: fin_hdrs[_hn] = _hv4
                            st_f2, raw_f2, _rh2 = vc_post("https://auth.itunes.apple.com/auth/v1/otp/1.5/finish", fin_hdrs, fin_body)
                            try:
                                df2 = plistlib.loads(raw_f2)
                                fin2 = df2.get("Response") if isinstance(df2, dict) else None
                                if not isinstance(fin2, dict): fin2 = df2 if isinstance(df2, dict) else {}
                                if st_f2 == 200 and fin2.get("settingInfo") and fin2.get("transportKey"):
                                    stdin2 = "SETTINGINFO=" + str(fin2["settingInfo"]) + chr(10) + "TRANSPORTKEY=" + str(fin2["transportKey"]) + chr(10)
                                    pf2 = subprocess.run([prov_helper_vc, "finish-external", guid, _sp_f, _bd_f], input=stdin2.encode(),
                                                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60, env=prov_env_vc)
                                    pdf2 = dict(_l.split("=", 1) for _l in pf2.stdout.decode().splitlines() if "=" in _l)
                                    if pf2.returncode == 0 and pdf2.get("AMD") and pdf2.get("AMD_M"):
                                        fresh_vc = pdf2
                                        print("  validated-chain: CROSS-B provisioned (real start x our finish, amd=%d, amd_m=%d chars)" % (len(pdf2["AMD"]), len(pdf2["AMD_M"])))
                                    else:
                                        print("  validated-chain: CROSS-B finish-external failed rc=%d" % pf2.returncode)
                                else:
                                    print("  validated-chain: CROSS-B finish POST failed (HTTP %d, %d bytes)" % (st_f2, len(raw_f2)))
                            except Exception as exc2:
                                print("  validated-chain: CROSS-B finish parse error: %s" % type(exc2).__name__)
                        else:
                            print("  validated-chain: CROSS-B body extract failed rc=%d" % be.returncode)
                    else:
                        print("  validated-chain: CROSS-B start-real failed rc=%d" % sr.returncode)
                except Exception as exc3:
                    print("  validated-chain: CROSS-B error: %s" % type(exc3).__name__)
                finally:
                    for _p in (_sp_f, _cp_f, _bd_f):
                        try: os.unlink(_p)
                        except Exception: pass
            if challenge_vc and chain_single and os.path.exists(prov_helper_vc):
                try:
                    pb = subprocess.run([prov_helper_vc, "begin", guid, challenge_vc],
                                        stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60, env=prov_env_vc)
                    bd = dict(_l.split("=", 1) for _l in pb.stdout.decode().splitlines() if "=" in _l)
                    if pb.returncode == 0 and bd.get("CLIENTDATA") and bd.get("KBSYNC"):
                        fin_body = plistlib.dumps({"clientData": bd["CLIENTDATA"], "kbsync": bd["KBSYNC"]}, fmt=plistlib.FMT_XML)
                        fin_hdrs = {"User-Agent": "Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6",
                                    "Content-Type": "application/x-apple-plist", "Accept": "*/*", "Connection": "close"}
                        for _hn in ("X-Apple-I-MD-LU", "X-Mme-Device-Id", "X-Mme-Client-Info", "X-Apple-I-Client-Time", "X-Apple-I-Srl-No", "X-Apple-Locale", "X-Apple-I-TimeZone"):
                            _hv3 = prov_env_vc.get("GSA_PROBE_NATIVE_FINISH_" + _hn.upper())
                            if _hv3: fin_hdrs[_hn] = _hv3
                        st_f, raw_f, _rh_f = vc_post("https://auth.itunes.apple.com/auth/v1/otp/1.5/finish", fin_hdrs, fin_body)
                        fin_ok = False
                        try:
                            df = plistlib.loads(raw_f)
                            fin = df.get("Response") if isinstance(df, dict) else None
                            if not isinstance(fin, dict): fin = df if isinstance(df, dict) else {}
                            if st_f == 200 and fin.get("settingInfo") and fin.get("transportKey"):
                                stdin_txt = "SETTINGINFO=" + str(fin["settingInfo"]) + "\nTRANSPORTKEY=" + str(fin["transportKey"]) + "\n"
                                pf = subprocess.run([prov_helper_vc, "finish", guid, "x"], input=stdin_txt.encode(),
                                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60, env=prov_env_vc)
                                pdf = dict(_l.split("=", 1) for _l in pf.stdout.decode().splitlines() if "=" in _l)
                                if pf.returncode == 0 and pdf.get("AMD") and pdf.get("AMD_M"):
                                    fresh_vc = pdf; fin_ok = True
                                    print("  validated-chain: provisioned via single-session finish (amd=%d, amd_m=%d chars)" % (len(pdf["AMD"]), len(pdf["AMD_M"])))
                                else:
                                    print("  validated-chain: single-session finish crypto failed rc=%d" % pf.returncode)
                        except Exception as exc:
                            print("  validated-chain: single-session finish parse error: %s" % exc)
                        if not fin_ok:
                            print("  validated-chain: single-session finish failed (HTTP %d, %d bytes)" % (st_f, len(raw_f)))
                    else:
                        print("  validated-chain: begin failed rc=%d %s" % (pb.returncode, pb.stderr.decode(errors="replace").strip().splitlines()[-1:]))
                except Exception as exc:
                    print("  validated-chain: single-session error: %s" % exc)
            if fresh_vc is None and challenge_vc and chain_adi_real and os.path.exists(adi_helper_vc):
                # identity headers for the real finish: KEY=VALUE file (0600, deleted after; values never printed)
                env_path = None
                try:
                    import tempfile as _tf
                    fd_env, env_path = _tf.mkstemp(prefix="adi-finish-env-", dir="/private/tmp")
                    with os.fdopen(fd_env, "w") as ef:
                        for _hn in ("X-Apple-I-MD-LU", "X-Mme-Device-Id", "X-Mme-Client-Info", "X-Apple-I-Client-Time", "X-Apple-I-Srl-No", "X-Apple-Locale", "X-Apple-I-TimeZone"):
                            _hv2 = prov_env_vc.get("GSA_PROBE_NATIVE_FINISH_" + _hn.upper())
                            if _hv2: ef.write(_hn.upper() + "=" + str(_hv2) + "\n")
                    os.chmod(env_path, 0o600)
                    pres = subprocess.run([adi_helper_vc, "provision", guid, challenge_vc,
                                           "https://auth.itunes.apple.com/auth/v1/otp/1.5/finish", env_path],
                                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=300, env=prov_env_vc)
                    pd = dict(line.split("=", 1) for line in pres.stdout.decode().splitlines() if "=" in line)
                    if pres.returncode == 0 and pd.get("AMD") and pd.get("AMD_M"):
                        fresh_vc = pd
                        print("  validated-chain: provisioned via REAL ADI (amd=%d, amd_m=%d chars)" % (len(pd["AMD"]), len(pd["AMD_M"])))
                    else:
                        print("  validated-chain: REAL ADI helper failed rc=%d %s" % (pres.returncode, pres.stderr.decode(errors="replace").strip().splitlines()[-1:]))
                except Exception as exc:
                    print("  validated-chain: REAL ADI helper error: %s" % exc)
                finally:
                    if env_path:
                        try: os.unlink(env_path)
                        except Exception: pass
            elif fresh_vc is None and challenge_vc and os.path.exists(prov_helper_vc):
                try:
                    pres = subprocess.run([prov_helper_vc, guid, challenge_vc], stdout=subprocess.PIPE,
                                           stderr=subprocess.PIPE, timeout=120, env=prov_env_vc)
                    pd = dict(line.split("=", 1) for line in pres.stdout.decode().splitlines() if "=" in line)
                    if pres.returncode == 0 and pd.get("AMD") and pd.get("AMD_M"):
                        fresh_vc = pd
                        print("  validated-chain: provisioned via helper (amd=%d, amd_m=%d chars)" % (len(pd["AMD"]), len(pd["AMD_M"])))
                    else:
                        print("  validated-chain: helper failed rc=%d %s" % (pres.returncode, pres.stderr.decode(errors="replace").strip().splitlines()[-1:]))
                except Exception as exc:
                    print("  validated-chain: helper error: %s" % exc)
            # fairplay-127 (host): mint the AMD pair LIVE at send time (headers-only from the
            # persisted profile) instead of reusing the finish-time pair -- the vphone pattern:
            # pair borrowed at the moment of the attempt. Falls back to the finish pair if the
            # helper/state is unavailable. Same continuous opener (jar_vc) throughout.
            authed_pair = fresh_vc
            if chain_adi_real and os.path.exists(adi_helper_vc):
                try:
                    pres2 = subprocess.run([adi_helper_vc, "headers", guid], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=180, env=prov_env_vc)
                    pd2 = dict(line.split("=", 1) for line in pres2.stdout.decode().splitlines() if "=" in line)
                    if pres2.returncode == 0 and pd2.get("AMD") and pd2.get("AMD_M"):
                        authed_pair = pd2
                        print("  validated-chain: fresh REAL-ADI pair minted at send time (amd=%d, amd_m=%d chars)" % (len(pd2["AMD"]), len(pd2["AMD_M"])))
                except Exception:
                    pass
            elif os.path.exists(prov_helper_vc):
                try:
                    pres2 = subprocess.run([prov_helper_vc, guid, "headers-only"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30, env=prov_env_vc)
                    pd2 = dict(line.split("=", 1) for line in pres2.stdout.decode().splitlines() if "=" in line)
                    if pres2.returncode == 0 and pd2.get("AMD") and pd2.get("AMD_M"):
                        authed_pair = pd2
                        print("  validated-chain: fresh AMD pair minted at send time (amd=%d, amd_m=%d chars)" % (len(pd2["AMD"]), len(pd2["AMD_M"])))
                except Exception:
                    pass
            if authed_pair:
                _, raw3_vc, _, low3, cm3 = vc_attempt("3-authed", password, vc_headers(amd_pair=authed_pair, minimal_final=True))
                if cm3 and "BadLogin" in str(cm3):
                    # fairplay-128b (host runs): the code belongs to THIS server challenge, so it
                    # must be asked NOW, in this same run, and the AMD pair reminted at resend
                    # time (the 3-authed pair may be near its 30s OTP edge by now). Env code is
                    # still accepted as a pre-seeded value. Up to 2 attempts: a BadLogin after a
                    # code usually means THAT code was for a previous challenge -- the server
                    # has issued a new one, so ask again instead of declaring failure.
                    print("  validated-chain: 2FA required (BadLogin) -- enter the NEW 6-digit code now")
                    _pair4 = authed_pair
                    for _try4 in (1, 2):
                        code_vc = os.environ.get("GSA_PROBE_2FA_CODE", "")
                        if code_vc:
                            # consumed: a retry must ask again (a fresh BadLogin means a NEW code)
                            os.environ.pop("GSA_PROBE_2FA_CODE", None)
                        if not code_vc:
                            try:
                                import getpass as _gp
                                code_vc = _gp.getpass("  codigo 2FA (oculto): ").strip()
                            except Exception:
                                code_vc = ""
                        if not (len(code_vc) == 6 and code_vc.isdigit()):
                            print("  validated-chain: no valid code entered -- stopping 2FA retry")
                            break
                        # remint at send time (ADI real or apple-auth headers-only)
                        if chain_adi_real and os.path.exists(adi_helper_vc):
                            try:
                                _pr = subprocess.run([adi_helper_vc, "headers", guid], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=180, env=prov_env_vc)
                                _pd = dict(_l.split("=", 1) for _l in _pr.stdout.decode().splitlines() if "=" in _l)
                                if _pr.returncode == 0 and _pd.get("AMD") and _pd.get("AMD_M"):
                                    _pair4 = _pd
                                    print("  validated-chain: REAL-ADI pair reminted for 2FA retry")
                            except Exception:
                                pass
                        elif os.path.exists(prov_helper_vc):
                            try:
                                _pr = subprocess.run([prov_helper_vc, guid, "headers-only"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30, env=prov_env_vc)
                                _pd = dict(_l.split("=", 1) for _l in _pr.stdout.decode().splitlines() if "=" in _l)
                                if _pr.returncode == 0 and _pd.get("AMD") and _pd.get("AMD_M"):
                                    _pair4 = _pd
                            except Exception:
                                pass
                        _, raw4_vc, _, low4, cm4 = vc_attempt("4-2fa", password + code_vc, vc_headers(amd_pair=_pair4, minimal_final=True))
                        has_token_vc = False
                        keys4 = []
                        enc4 = ""
                        try:
                            plain4 = raw4_vc
                            if raw4_vc[:2] == b"\x1f\x8b":
                                enc4 = "gzip"
                                plain4 = gzip.decompress(raw4_vc)
                            d4 = plistlib.loads(plain4)
                            if isinstance(d4, dict):
                                keys4 = sorted(str(k) for k in d4.keys())
                                has_token_vc = bool(d4.get("passwordToken"))
                        except Exception:
                            pass
                        print("  validated-chain: 2FA retry %d done, passwordToken_present=%s (bytes=%d, encoding=%s, top_keys=%s)" % (_try4, has_token_vc, len(raw4_vc), enc4 or "identity", ",".join(keys4)))
                        if has_token_vc:
                            break
                        if not (cm4 and "BadLogin" in str(cm4)):
                            break
                        print("  validated-chain: still BadLogin -- server issued a NEW code; enter it")
                elif cm3 and "SM" in str(cm3):
                    print("  validated-chain: still SM after finish -- divergence remains (see doc)")
        _vc_close_signer()

    # fairplay-90 (host): majd/ipatool#525 does NOT sign auth/v1/native at all -- it dropped that
    # endpoint entirely ("shouldRetryWithLegacyAuthenticate" removed) and signs only the legacy
    # buy.itunes.apple.com/WebObjects/MZFinance.woa/wa/authenticate POST. Try that endpoint/body
    # shape instead, signed the same way, in case auth/v1/native is simply retired/edge-blocked
    # and MZFinance is still the one a signed client is expected to use.
    # fairplay-95 (host, reading the real ipatool source at pkg/appstore/appstore_{login,bag}.go,
    # internal/storeauth/anisette.go, constants.go, via majd/ipatool@HEAD): three concrete diffs
    # from what we had been sending -- (1) the endpoint is NOT a hardcoded literal; ipatool fetches
    # the live bag (init.itunes.apple.com/bag.xml?ix=6) and uses its "authenticateAccount" URL,
    # and when that host is buy.itunes.apple.com it force-rewrites the PATH to
    # "/WebObjects/MZFinance.woa/wa/authenticate/" (note the trailing slash we were missing);
    # (2) the real request carries a much SMALLER header set than our on-device capture suggested
    # -- no X-Apple-ADSID/X-DSID/X-Apple-Client-Application/X-Apple-Ignore-Account-Conversion/
    # X-Apple-Tz at all, and X-Apple-I-SRL-NO is the literal string "0", not a real serial; X-Apple-
    # AMD/-AMD-M are just X-Apple-I-MD/-MD-M (the SAME AuthKit Anisette headers we already have)
    # renamed, confirming the "separate store ADI profile" theory from fairplay-93 was wrong --
    # ipatool has no such thing; (3) the real User-Agent is the full string
    # "Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6", and "attempt"
    # in the body is the STRING "1", not an integer. Matching all three here, faithfully, before
    # trying anything else.
    bag_auth_url = "https://buy.itunes.apple.com/WebObjects/MZFinance.woa/wa/authenticate/"
    try:
        bag_reply = http("https://init.itunes.apple.com/bag.xml?ix=6",
                          {"Accept": "application/xml", "User-Agent":
                           "Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6"},
                          None, "GET")
        bag_status, bag_raw, _ = bag_reply
        bag_data = plistlib.loads(bag_raw) if bag_raw else None
        bag_url_bag = (bag_data or {}).get("urlBag") or bag_data or {}
        bag_endpoint = bag_url_bag.get("authenticateAccount") or (bag_data or {}).get("authenticateAccount")
        if isinstance(bag_endpoint, str) and bag_endpoint:
            parsed = urllib.parse.urlparse(bag_endpoint)
            if parsed.hostname and parsed.hostname.lower().endswith("buy.itunes.apple.com"):
                bag_endpoint = urllib.parse.urlunparse(parsed._replace(
                    path="/WebObjects/MZFinance.woa/wa/authenticate/"))
            bag_auth_url = bag_endpoint
        print("  mzfinance: bag HTTP %d, authenticateAccount=%s" % (bag_status, bag_auth_url))
    except Exception as exc:
        print("  mzfinance: bag fetch error: %s -- falling back to the literal endpoint" % exc)
    mz_url = bag_auth_url
    mz_body = plistlib.dumps({
        "appleId": email, "attempt": "1", "guid": guid, "password": password,
        "rmp": "0", "why": "signIn",
    }, fmt=plistlib.FMT_XML)
    mz_signature_b64 = None
    if os.path.exists(signer):
        try:
            result = subprocess.run([signer], input=mz_body, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, timeout=40)
            if result.returncode == 0 and result.stdout:
                mz_signature_b64 = result.stdout.decode()
        except Exception as exc:
            print("  mzfinance: sap-sign-probe error: %s" % exc)
    # fairplay-95: the minimal header set ipatool actually sends (anisette.go's anisetteHeaders(),
    # copied verbatim into loginRequest() except X-Apple-I-MD/-MD-M -> X-Apple-AMD/-AMD-M).
    mz_headers_base = {
        "Content-Type": "application/x-apple-plist",
        "User-Agent": "Configurator/2.21 (Macintosh; OS X 27.0.1; 26A434) AppleWebKit/0625.2.5.11.6",
        "X-Apple-I-Client-Time": now_utc(),
        "X-Apple-I-MD-RINFO": h.get("X-Apple-I-MD-RINFO", ""),
        "X-Apple-I-MD-LU": h.get("X-Apple-I-MD-LU", ""),
        "X-Apple-I-SRL-NO": "0",
        "X-Apple-I-TimeZone": "UTC",
        "X-Apple-Locale": "en_US",
        "X-Mme-Device-Id": devid,
        "X-MMe-Client-Info": h.get("X-MMe-Client-Info", ""),
    }
    if h.get("X-Apple-I-MD"):
        mz_headers_base["X-Apple-AMD"] = h["X-Apple-I-MD"]
    if h.get("X-Apple-I-MD-M"):
        mz_headers_base["X-Apple-AMD-M"] = h["X-Apple-I-MD-M"]
    if h.get("X-Apple-Store-Front"):
        mz_headers_base["X-Apple-Store-Front"] = h["X-Apple-Store-Front"]
    # fairplay-92 (ipatool#513/#530): the same signed request gets 204/403/404/301 on one try and
    # a real plist on another -- users report this is a probabilistic server-side gate, not
    # something the client controls, and ipatool itself retries up to 3 times. Do the same here,
    # signed, before giving up; "unsigned" is still tried once first for the side-by-side record.
    attempts = [("unsigned", {})]
    if mz_signature_b64:
        attempts += [("signed try %d" % (i + 1), {"X-Apple-ActionSignature": mz_signature_b64})
                     for i in range(3)]
    for label, extra_headers in attempts:
        h3 = dict(mz_headers_base)
        h3.update(extra_headers)
        st, raw, rh, final_url = http_post_keep_method(mz_url, h3, mz_body)
        line = "  mzfinance authenticate [%s] -> HTTP %d (%d bytes) url=%s" % (label, st, len(raw), final_url)
        if raw:
            try:
                r = plistlib.loads(raw)
            except Exception:
                r = None
            if isinstance(r, dict):
                line += " top=%s" % sorted(r.keys())
            else:
                line += " body (first 200): %r" % raw[:200]
        print(line)
        if st not in (204, 403, 404, 301, 302, 503):
            break
        time.sleep(3)


def probe_mme_stage(hdrs, cpd, session, email):
    """fairplay-72 / P5: the MobileMe delegate login on this host (ehmo/imsg docs05).
    v1 iosbuddy/loginDelegates does NOT need the NAC stamp (optional there); v2 signin/v2/login
    does (X-Mme-Nas-Qualify, 597B v7) and is expected to 400 without it -- the x-apple-reason-code
    says exactly what the server wants. Secrets (PET, tokens) are read but never printed."""
    adsid = session.get("adsid")
    pet = ((session.get("t") or {}).get("com.apple.gs.idms.pet") or {}).get("token")
    if not (isinstance(adsid, str) and isinstance(pet, str)):
        print("  mme: the session has no adsid/com.apple.gs.idms.pet token")
        return
    device = hdrs.get("X-Mme-Device-Id", "")
    # the device's own v2 body carries com.apple.gamecenter too (captured req-keys); mirror it
    delegates = {"com.apple.mobileme": {},
                 "com.apple.private.ids": {"protocol-version": "4"},
                 "com.apple.gamecenter": {}}

    def mme_headers(content_type):
        h = dict(hdrs)
        h["Content-Type"] = content_type
        h["Accept"] = "*/*"
        h["Authorization"] = "Basic " + b64((email + ":" + pet).encode())
        h["X-Apple-ADSID"] = adsid
        return h

    def show(label, st, raw, rh):
        reason = next((rh[k] for k in rh if k.lower() == "x-apple-reason-code"), None)
        print("  %s -> HTTP %d reason=%s (%d bytes)" % (label, st, reason, len(raw)))
        try:
            r = plistlib.loads(raw)
        except Exception:
            print("    not a plist: [%s]" % raw[:260].decode("utf-8", "replace").replace("\n", " "))
            return None
        if not isinstance(r, dict):
            print("    top=%s" % type(r).__name__)
            return None
        print("    top=%s" % sorted(r.keys()))
        # fairplay-82: the 409's Header dictionary carries the server's opaque error ids
        hdr = r.get("Header")
        if isinstance(hdr, dict):
            print("    Header={%s}" % ", ".join("%s=%r" % (k, str(v)[:80]) for k, v in sorted(hdr.items())))
        # Apple's error dialogs carry the reason in these fields (text, no account data)
        for k in ("ErrorID", "DialogType", "localizedError", "description", "Body"):
            v = r.get(k)
            if v is not None:
                print("    %s=%s" % (k, str(v)[:300]))
        return r

    # v1: Basic email:PET, no NAC required (imsg docs05 table: stamp optional on v1)
    v1_url = "https://setup.icloud.com/setup/iosbuddy/loginDelegates"
    v1_body = plistlib.dumps({"apple-id": email, "client-id": device,
                              "delegates": delegates, "password": pet},
                             fmt=plistlib.FMT_XML)
    st, raw, rh = http(v1_url, mme_headers("application/x-plist"), v1_body, "POST")
    r = show("mme v1 loginDelegates", st, raw, rh)
    mme_token = None
    dsid = None
    if isinstance(r, dict):
        dsid = r.get("dsid")  # top level, not inside the delegate (live finding)
        print("    dsid present=%s" % (dsid is not None))
        dels = r.get("delegates")
        if isinstance(dels, dict):
            for name in sorted(dels):
                d = dels[name]
                if not isinstance(d, dict):
                    continue
                sd = d.get("service-data") or d.get("serviceData") or {}
                keys = sorted(sd.keys()) if isinstance(sd, dict) else []
                print("    %s status=%s data-keys=%s" % (name, d.get("status"), keys))
                if isinstance(sd, dict) and name == "com.apple.mobileme":
                    tokens = sd.get("tokens") or {}
                    if isinstance(tokens, dict):
                        print("      token-keys=%s" % sorted(tokens.keys()))
                        for k, v in tokens.items():
                            if "mme" in str(k).lower():
                                mme_token = v if isinstance(v, str) else (
                                    v.get("token") if isinstance(v, dict) and isinstance(v.get("token"), str) else None)
                                print("      %s type=%s" % (k, "str:%d" % len(v) if isinstance(v, str) else type(v).__name__))
                if isinstance(sd, dict) and name == "com.apple.private.ids":
                    for k in ("auth-token", "profile-id", "realm-user-id"):
                        v = sd.get(k)
                        if v is not None:
                            print("      %s present (%d chars)" % (k, len(str(v))))
    # v2: the device's path -- needs X-Mme-Nas-Qualify; expect 400 + reason-code here
    v2_url = "https://setup.icloud.com/setup/signin/v2/login"
    v2_body = plistlib.dumps({"protocolVersion": "1.0",
                              "userInfo": {"client-id": device, "language": "en-US",
                                           "timezone": "UTC"},
                              "delegates": delegates}, fmt=plistlib.FMT_XML)
    st, raw, rh = http(v2_url, mme_headers("application/x-plist"), v2_body, "POST")
    r2 = show("mme v2 signin/v2/login (no NAC stamp)", st, raw, rh)
    # same request with a garbage 597-byte stamp: a DIFFERENT reason means the server parses it
    # (so the device's missing qualify/cert is the blocker); the SAME reason means something else
    h2 = mme_headers("application/x-plist")
    h2["X-Mme-Nas-Qualify"] = b64(b"\x02" + os.urandom(596))
    st, raw, rh = http(v2_url, h2, v2_body, "POST")
    show("mme v2 with dummy597B stamp", st, raw, rh)
    # fairplay-80: the REAL v7 stamp from the apple-nac helper (Apache-2.0 crate of ehmo/imsg).
    # The helper mints the 597+ byte stamp for the exact client_info; immg docs05: header value =
    # base64(validation_data_v7), and the client_info inside the stamp must equal the
    # X-MMe-Client-Info header sent. Expected here: HTTP 200 (not 409 ICLOUD_UNSUPPORTED_DEVICE).
    helper = os.environ.get("GSA_PROBE_NAC_HELPER", "")
    if helper:
        ci = hdrs.get("X-MMe-Client-Info", "")
        p = subprocess.run([helper, ci], capture_output=True, text=True, timeout=120)
        sys.stderr.write(p.stderr[-800:])
        stamp = next((ln.split("=", 1)[1] for ln in p.stdout.splitlines()
                      if ln.startswith("NAC_V7_B64=")), None)
        if not stamp:
            print("  mme v2 with real NAC stamp: helper produced no stamp (rc=%d)" % p.returncode)
        else:
            h3 = mme_headers("application/x-plist")
            h3["X-Mme-Nas-Qualify"] = stamp
            st, raw, rh = http(v2_url, h3, v2_body, "POST")
            r3 = show("mme v2 with REAL NAC v7 stamp", st, raw, rh)
            if isinstance(r3, dict):
                dels = r3.get("delegates")
                if isinstance(dels, dict):
                    for name in sorted(dels):
                        d = dels[name]
                        if isinstance(d, dict):
                            print("    delegate %s status=%s" % (name, d.get("status")))
                    sd = (dels.get("com.apple.mobileme") or {}).get("service-data") or {}
                    if isinstance(sd, dict):
                        toks = sd.get("tokens") or {}
                        print("    mobileme token-keys=%s" % sorted(toks.keys()) if isinstance(toks, dict) else "")
            print("  [mme] stamp len=%d b64=%d chars" % (len(base64.b64decode(stamp)), len(stamp)))
            # hypothesis: v2 also wants the modern macOS/AOSKit client-info (imsg docs05) rather
            # than the Mac OS X;10.12.6/AuthKit identity; mint the stamp for that string and send it
            modern = os.environ.get("GSA_PROBE_MODERN_CI",
                "<MacBookPro13,3> <macOS;26.5.2;25F84> <com.apple.AOSKit/282 (com.apple.accountsd/113)>")
            p2 = subprocess.run([helper, modern], capture_output=True, text=True, timeout=120)
            stamp2 = next((ln.split("=", 1)[1] for ln in p2.stdout.splitlines()
                           if ln.startswith("NAC_V7_B64=")), None)
            if stamp2:
                h4 = mme_headers("application/x-plist")
                h4["X-MMe-Client-Info"] = modern
                h4["X-Mme-Nas-Qualify"] = stamp2
                st, raw, rh = http(v2_url, h4, v2_body, "POST")
                r4 = show("mme v2 REAL stamp + modern CI (%s chars)" % len(modern), st, raw, rh)
                if isinstance(r4, dict):
                    dels = r4.get("delegates")
                    if isinstance(dels, dict):
                        for name in sorted(dels):
                            d = dels[name]
                            if isinstance(d, dict):
                                print("    delegate %s status=%s" % (name, d.get("status")))
    if isinstance(r2, dict) and mme_token is None:
        dels = r2.get("delegates")
        if isinstance(dels, dict):
            sd = (dels.get("com.apple.mobileme") or {}).get("service-data") or {}
            if isinstance(sd, dict):
                mme_token = (sd.get("tokens") or {}).get("mmeAuthToken")
                dsid = sd.get("dsPrsID") or dsid
    # account settings: Basic dsid:mmeAuthToken (imsg docs05 step4)
    if isinstance(mme_token, str) and dsid is not None:
        url = "https://setup.icloud.com/setup/get_account_settings"
        empty = plistlib.dumps({}, fmt=plistlib.FMT_XML)
        attempts = []
        h = dict(hdrs)
        h["Content-Type"] = "application/x-plist"
        h["Authorization"] = "Basic " + b64((str(dsid) + ":" + mme_token).encode())
        attempts.append(("dsid:mmeAuthToken", h))
        h2 = dict(h)
        h2["X-Apple-ADSID"] = adsid
        attempts.append(("dsid:mme + ADSID hdr", h2))
        h3 = dict(hdrs)
        h3["Content-Type"] = "application/x-plist"
        h3["Authorization"] = "Basic " + b64((email + ":" + pet).encode())
        attempts.append(("email:pet", h3))
        done = False
        for name, hh in attempts:
            st, raw, rh = http(url, hh, empty, "POST")
            r3 = show("mme get_account_settings [%s]" % name, st, raw, rh)
            if st == 200 and isinstance(r3, dict):
                print("    settings-keys=%s" % sorted(r3.keys()))
                done = True
                break
        if not done:
            print("  mme: get_account_settings rejected all three credential forms")
    else:
        print("  mme: no mmeAuthToken yet -- get_account_settings skipped")


def remote_srp_init(gs_url, hdrs, cpd, email):
    """A fresh o=init (new ephemeral) for the relogin after a trusted-device code."""
    a = int.from_bytes(os.urandom(32), "big")
    A = pow(G, a, N)
    A_bytes = A.to_bytes((A.bit_length() + 7) // 8, "big")
    h = dict(hdrs)
    h["Content-Type"] = "text/x-xml-plist"
    h["Accept"] = "*/*"
    cpd2 = dict(cpd)
    cpd2["X-Apple-I-Client-Time"] = now_utc()
    req = {"Header": {"Version": "1.0.1"},
           "Request": {"A2k": A_bytes, "o": "init", "ps": ["s2k", "s2k_fo"], "u": email, "cpd": cpd2}}
    st, raw, _ = http(gs_url, h, plistlib.dumps(req, fmt=plistlib.FMT_XML), "POST")
    if st == 503:
        print("  relogin init -> HTTP 503; retrying in 8 s")
        time.sleep(8)
        st, raw, _ = http(gs_url, h, plistlib.dumps(req, fmt=plistlib.FMT_XML), "POST")
    try:
        R = (plistlib.loads(raw).get("Response") or {})
    except Exception as e:
        print("  relogin init unparseable: %r" % e)
        return None, None, None
    print("  relogin init -> HTTP %d Status=%s" % (st, R.get("Status")))
    return R, a, A_bytes


def run_login_stage(gs_url, hdrs, cpd, email, init_R, a, A_bytes):
    """fairplay-64: o=complete on this host (GSA_PROBE_PASSWORD), then the steps the device takes
    that no public client implements: GsService2/postData and lookup/v2. GSA_PROBE_2FA=1 drives
    the trusted-device code (stdin, or GSA_PROBE_2FA_CODE) and re-logins once, as apple-auth does."""
    password = os.environ.get("GSA_PROBE_PASSWORD", "")
    if not password:
        return
    bag_h = dict(hdrs)
    bag_h["Content-Type"] = "text/x-xml-plist"
    bag_h["Accept"] = "*/*"
    st, raw, _ = http("https://gsa.apple.com/grandslam/GsService2/lookup", bag_h, None, "GET")
    urls = {}
    try:
        urls = plistlib.loads(raw).get("urls") or {}
    except Exception:
        pass
    print("[login] bag HTTP %d postData=%s" % (st, "yes" if urls.get("postData") else "no"))
    session, au = srp_complete_stage("[login]", gs_url, hdrs, cpd, email, init_R, a, A_bytes, password)
    print("[login] jar after complete: %s" % jar_names())
    if (session is not None and au == "trustedDeviceSecondaryAuth" and
            os.environ.get("GSA_PROBE_2FA") == "1"):
        adsid, idms = session.get("adsid"), session.get("GsIdmsToken")
        if isinstance(adsid, str) and isinstance(idms, str):
            th = dict(hdrs)
            th["X-Apple-Identity-Token"] = b64((adsid + ":" + idms).encode())
            th["Accept"] = "text/x-xml-plist"
            th.update({"X-Apple-Client-App-Name": "Xcode",
                       "X-Apple-I-Client-Bundle-Id": "com.apple.dt.Xcode",
                       "X-Xcode-Version": "27.0 (27A5218g)",
                       "X-Apple-App-Info": "com.apple.gs.xcode.auth"})
            trigger = urls.get("trustedDeviceSecondaryAuth") or "https://gsa.apple.com/auth/verify/trusteddevice"
            st, _, _ = http(trigger, th, None, "GET")
            print("[login] trusted-device trigger -> HTTP %d" % st)
            code = input("[login] trusted-device code (6 digits): ").strip() if sys.stdin.isatty() \
                else os.environ.get("GSA_PROBE_2FA_CODE", "")
            if len(code) == 6 and code.isdigit():
                th2 = dict(th)
                th2["security-code"] = code
                validate = urls.get("validateCode") or "https://gsa.apple.com/grandslam/GsService2/validate"
                st, raw, _ = http(validate, th2, None, "GET")
                accepted = False
                try:
                    vs = (plistlib.loads(raw).get("Response") or {}).get("Status") or {}
                    accepted = vs.get("ec") == 0
                    print("[login] validateCode -> HTTP %d Status=%s" %
                          (st, {k: vs[k] for k in ("ec", "hsc", "em") if k in vs}))
                except Exception as e:
                    print("[login] validateCode -> HTTP %d unparseable: %r" % (st, e))
                if accepted:
                    R2, a2, A2 = remote_srp_init(gs_url, hdrs, cpd, email)
                    if R2 and "i" in R2:
                        session, au = srp_complete_stage("[login]", gs_url, hdrs, cpd, email,
                                                         R2, a2, A2, password)
            else:
                print("[login] no code given; skipping the trusted-device step")
    if session is not None and os.environ.get("GSA_PROBE_POSTDATA") == "1":
        probe_postdata_stage(hdrs, cpd, urls, session, gs_url)
    if session is not None and os.environ.get("GSA_PROBE_NATIVE") == "1":
        probe_native_auth_stage(hdrs, cpd, session, email, password)
    if session is not None and os.environ.get("GSA_PROBE_MME") == "1":
        probe_mme_stage(hdrs, cpd, session, email)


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
    if st3 == 503:
        # Apple answers the HTML "Service Temporarily Unavailable" after several logins in minutes
        print("[remote] SRP init -> HTTP 503; retrying in 8 s")
        time.sleep(8)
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
    if os.environ.get("GSA_PROBE_PASSWORD") and isinstance(R, dict) and "i" in R:
        run_login_stage(gs_url, h, cpd, email, R, a, A_bytes)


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
