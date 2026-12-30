# apple-auth (ADI and SAP-200 engine)

This directory vendors, **unmodified**, two algorithm modules of
[apple-auth/apple-auth](https://github.com/apple-auth/apple-auth), pinned at
commit `98c862f7bebc8283a9b87f1578e703f0765dc81d` (2026-11-02, v0.1.3), MIT
license (`LICENSE`, kept as upstream):

- the ADI/GrandSlam-Anisette core (`src/adi/**`, its data table
  `src/data_mask.hpp`, and `include/apple_auth/core.hpp`): the part whose own
  README describes as "the caller supplies HTTP and the clock"
  (`ProvisioningSession`, `Profile`);
- the SAP-200 engine (`src/sap/**` except `src/sap/certificate.cpp`), which
  `SapSession` uses to sign store requests: "SAP 200. The caller supplies the
  certificate and setup reply over HTTPS.";
- the store KBSYNC/transport code (`src/store/**` and
  `include/apple_auth/store_core.hpp`), whose `generate_kbsync()` produces the
  212-byte KBSYNC packet for `buyProduct`. Same pin, same MIT license.

It is a clean-room, from-scratch reimplementation of Apple's ADI/CoreADI and
SAP-200 algorithms — "recovered protocol formulas and fixed algorithm
parameters" per its own `THIRD_PARTY_NOTICES.md` — not Apple's code and not a
copy of any specific device's identity or keys: the serial number, UDID and
the random session entropy are supplied by the caller (see
`docs/troika/FAIRPLAY-APPSTORE.md` for how this fork supplies them and why that
stays inside the project's scope rules).

## What is here, and what is not

Vendored from the pin above, with the upstream banner line added to each file:

- `src/adi/**`, `src/data_mask.hpp`, `include/apple_auth/core.hpp`: ADI core;
- `src/sap/session.cpp`, the `src/sap/*.hpp` headers and the `src/sap/data/**`
  tables: SAP-200 session, setup request/reply decoding, session blob and
  signing;
- `src/store/**` and `include/apple_auth/store_core.hpp`: KBSYNC packet generation
  and the store download-transport code (web links are in the upstream README).

**Not vendored**: apple-auth's own HTTP client, GrandSlam login (password/SRP),
the Store/TestFlight download *client* code, its MbedTLS-based
`src/crypto/*` (including `src/crypto/protocol.hpp`, replaced by a small fork
version), and upstream `src/sap/certificate.cpp` (which parses and verifies the
SAP certificate chain and does the RSA public operation through MbedTLS). The
pieces that need cryptography are this fork's own:

- `core/userland/src/inject_anisette_crypto.cpp`: AES-128, SHA-1/256, MD5 and a
  CSPRNG over Darwin's CommonCrypto (already in the userland this port
  carries), plus the `apple_auth::crypto::random/wipe/check` helper the
  vendored code calls; `src/crypto/backend.hpp` here is the fork's own stub
  (not upstream's MbedTLS one);
- `core/userland/src/sap_certificate.cpp`: the fork's own DER reader, big-int
  RSA public operation (`e = 65537`) and certificate-chain verification for the
  two functions upstream's `certificate.cpp` exports. No MbedTLS, no X.509
  library, no Apple code. It accepts the Apple marker extension both
  non-critical and critical;
- `src/crypto/protocol.hpp` (here) and `core/userland/src/sap_store_crypto.cpp`:
  the fork's own minimal replacement for upstream's MbedTLS-backed
  `protocol.hpp` that `src/store/**` includes (`require`, `random_bytes`,
  `aes_cbc` over CommonCrypto).

`include/apple_auth/export.h`, which apple-auth generates from CMake, is
replaced here by this fork's own trivial empty-macro header.

## Why these modules, and why this is still accurate work

Apple's gsa.apple.com accepts this library's provisioning handshake (its own
README: "tested successfully with Apple's servers"), and its SAP-200 engine is
the one the NamiOS project uses in `namisapd` (MIT apple-auth v0.1.3, no
Unicorn and no Apple binary). Reusing a correct, already-tested
reimplementation of the formulas is faster and more honest than re-deriving
them from the troika's own failing attempts, and it keeps the fork's
"reaproveitar inspirando-se, sem copiar" rule: these are algorithms (like a
cipher), not a device's identity, so vendoring them with full attribution is
the correct way to reuse them, the same way the fork already reuses Mesa or
the XNU kernel source.

## Now used by

- `core/userland/src/inject_anisette.mm` (build.sh `ANISETTE=1`): hooks
  AuthKit's `AKAnisetteProvisioningController` inside `appstored`, `AppStore`,
  `accountsd`, `amsaccountsd` and `akd`, drives a `ProvisioningSession`/`Profile`
  from the ADI module with its own `NSURLSession` HTTPS calls to `gsa.apple.com`,
  and answers in-process instead of going over XPC to the real `akd`/`adid`.
- `core/userland/src/sapd.mm` (build.sh `SAPD=1`): the local 127.0.0.1:8099
  signer. It fetches the public SAP setup certificate
  (`https://s.mzstatic.com/sap/setupCert.plist`), runs `SapSession(certificate,
  SapPlatform::macos)` through `https://fpinit.itunes.apple.com/v1/signSapSetup/legacy`
  and signs posted bodies; the certificate chain and RSA are this fork's
  `sap_certificate.cpp`.
- `core/userland/src/inject_mescal.mm` (build.sh `MESCAL=1`): hooks the iOS
  16.5 `AMSMescal`/`AMSMescalSession`/`AMSMescalFairPlay` and
  `SSVFairPlaySAPSession`/`SSVFairPlaySAPContext` signature methods to call
  `sapd /sign`, fail-closed with a short timeout.

## Proven so far

- **Host, offline**: `core/tools/sap-engine-host-test.sh` — synthetic RSA-2048
  chain with Apple's marker extension (openssl, generated per run), chain and
  marker checks, `rsa_public()` equal to Python's `pow(x, 65537, n)`,
  `SapSession::request()` = 354 bytes; tampered chain and missing marker
  rejected.
- **Host, online**: `core/tools/sap-online-host-test.sh` — real public
  certificate (2385-byte container), real setup reply (1428 bytes), session
  ready, `sign()` = 501 bytes with the 464-byte blob and valid framing.
  `core/tools/sapd-host-test.sh` runs the same through the daemon's HTTP
  routes (`/health`, `/readyz`, `POST /sign`, `/sap-reset`, 404/405).
- **Device**: `sapd` arm64 builds and is in the fairplay-6 test image; its
  device result is recorded in `docs/troika/FAIRPLAY-APPSTORE.md` (the run was
  cut short before printing its log; the result is recovered on the next boot).

## Not done yet

- **Anisette provisioning has not completed**: on the device the GSA lookup
  and `midStartProvisioning` now answer with the network up (fairplay-3), and
  `spim`/ptm/tk are accepted as Base64 strings (apple-auth's own `binary_field`
  does that); the next device run must show `midFinishProvisioning` and a
  profile. Anisette headers have not yet gone out with a working profile.
- No on-disk cache of the provisioned `Profile`: a process restart provisions
  again. `Profile::export_file`/`import_file` (vendored, unused) would cover it.
- **Login itself has not run**: SRP/GrandSlam password exchange, 2FA, APNs and
  the 16.5 sign-in hooks beyond the Mescal signature are still open
  (`docs/troika/FAIRPLAY-FASES.md`, P3). `sapd` signs and does not decrypt
  content; KBSYNC (buyProduct) is not vendored yet.
