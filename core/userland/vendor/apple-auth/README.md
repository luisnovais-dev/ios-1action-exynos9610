# apple-auth (ADI module only)

This directory vendors, **unmodified**, the ADI/GrandSlam-Anisette subset of
[apple-auth/apple-auth](https://github.com/apple-auth/apple-auth), pinned at
commit `98c862f7bebc8283a9b87f1578e703f0765dc81d` (2026-11-02), MIT license
(`LICENSE`, kept as upstream). It is a clean-room, from-scratch reimplementation
of Apple's ADI/CoreADI algorithm — "recovered protocol formulas and fixed
algorithm parameters" per its own `THIRD_PARTY_NOTICES.md` — not Apple's code
and not a copy of any specific device's identity or keys: the serial number,
UDID and the random session entropy are supplied by the caller (see
`docs/troika/FAIRPLAY-APPSTORE.md`, "On-device Anisette provider" for how this
fork supplies them and why that stays inside the project's scope rules).

## What is here, and what is not

Only the ADI core (`src/adi/**`, its two data tables `src/data_mask.hpp` and
`include/apple_auth/core.hpp`) is vendored: the part whose own README describes
as "the caller supplies HTTP and the clock" (`ProvisioningSession`, `Profile`,
`SapSession`). **Not vendored**: apple-auth's own HTTP client, GrandSlam login
(password/SRP), Store/TestFlight/download modules, and its MbedTLS-based
`src/crypto/*`. The crypto primitives these ADI files call (AES-128 single
block, SHA-1/256, MD5, a CSPRNG) are reimplemented in this fork's own
`core/userland/src/inject_anisette_crypto.cpp` on top of Darwin's own
CommonCrypto — already present in the Darwin userland this port carries — so
no MbedTLS build is needed. `include/apple_auth/export.h`, which apple-auth
generates from CMake, is replaced here by this fork's own trivial empty-macro
header (not vendored: it has no content of apple-auth's to vendor).

## Why ADI alone, and why this is still accurate work

Apple's gsa.apple.com accepts this library's provisioning handshake (its own
README: "tested successfully with Apple's servers"); that is the step the
troika is stuck on (`ADIProvisioningEnd failed. Error: -43004`, measured on
other ports with their own bridges — see FAIRPLAY-APPSTORE.md). Reusing a
correct, already-tested reimplementation of the formula is faster and more
honest than re-deriving it from the troika's own failing attempts, and it
keeps the fork's "reaproveitar inspirando-se, sem copiar" rule: this is the one
module that is an actual algorithm (like a cipher), not a device's identity,
so vendoring it verbatim with full attribution is the correct way to reuse it,
the same way the fork already reuses Mesa or the XNU kernel source.

## Now used by

`core/userland/src/inject_anisette.mm` (build.sh `ANISETTE=1`): hooks
AuthKit's `AKAnisetteProvisioningController` inside `appstored`, `AppStore`,
`accountsd`, `amsaccountsd` and `akd`, drives a `ProvisioningSession`/`Profile`
from this module with its own `NSURLSession` HTTPS calls to `gsa.apple.com`,
and answers in-process instead of going over XPC to the real `akd`/`adid`.
Cross-compiles for arm64-apple-ios16.5 (`core/tools/anisette-adi-host-test.sh`
checks the host build; the arm64 one is checked by hand with the same
command, `-target arm64-apple-ios16.5 -isysroot <iPhoneOS16.5.sdk>`, no
separate script yet).

## Not done yet

- **No request has reached `gsa.apple.com`.** The provisioning sequence
  (`inject_anisette.mm`) is written and compiles for arm64-apple-ios, but has
  not run inside a booted process, on the troika or anywhere else.
- No on-disk cache of the provisioned `Profile`: a process restart
  provisions again. `apple-auth`'s own `Profile::export_file`/`import_file`
  (vendored, unused so far) would cover this.
- Login itself (SRP/GrandSlam password exchange) is not touched: Apple's own
  AuthKit, already in the Darwin userland this fork carries, does that part
  once Anisette answers at all, which is the one thing this module and hook
  are for (docs/troika/FAIRPLAY-APPSTORE.md, "O que falta para chegar no
  resultado do iAuth").
