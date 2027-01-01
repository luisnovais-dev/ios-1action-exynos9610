<h1 align="center">iOS 16.5 on the Motorola One Action</h1>

<p align="center">
  <b>troika</b> · XT2013-1 · Exynos 9610 · bare-metal XNU, no Qualcomm, no UEFI
</p>

<p align="center">
  <img src="https://img.shields.io/badge/iOS-16.5-000000?style=for-the-badge&logo=apple&logoColor=white" alt="iOS 16.5">
  <img src="https://img.shields.io/badge/XNU-Darwin%2022.5-1f6feb?style=for-the-badge" alt="XNU Darwin 22.5">
  <img src="https://img.shields.io/badge/Exynos-9610-1428A0?style=for-the-badge" alt="Exynos 9610">
  <img src="https://img.shields.io/badge/Motorola-One%20Action%20(troika)-5C92FA?style=for-the-badge" alt="Motorola One Action troika">
</p>

<p align="center">
  <a href="README.pt-BR.md">🇧🇷 Leia em português</a>
</p>

---

## What this is

A port of **iOS 16.5** — Apple's open-source **XNU kernel (Darwin 22.5)** with the iOS 16.5 user space — to the
**Motorola One Action** (`troika`, XT2013-1), running **directly on the hardware**: no Android underneath, no
emulator, no UEFI. The phone boots on its own from the `boot_b` partition, reaches the home screen on **7 cores**,
draws through the GPU, answers to physical touch, keeps a persistent `/private/var`, and joins Wi-Fi.

This is an independent hobby project, not affiliated with or endorsed by Apple or Motorola. It ships **no Apple
software and no Motorola firmware**: see [What is not here](#what-is-not-here).

The goal is a usable phone, with fluidity — not just a laboratory boot. It is not there yet: this README separates
what was **seen on the phone**, what **only compiles**, and what is **still missing**.

---

## Status (seen on the phone)

Full detail, with logs: [docs/troika/ESTADO.md](docs/troika/ESTADO.md) (in Portuguese).

| Area | State |
|---|---|
| Boot | Boots standalone from `boot_b`, no cable; test images go through RAM first (`fastboot boot`) |
| System | iOS 16.5 to the home screen on **7 cores**, SpringBoard in 13–21 s; 4 GB of RAM. 8 cores seen on a test branch |
| Storage | iOS system in `system_b`; persistent `/private/var` in `userdata`, kept between boots |
| Display | GPU drawing via Mesa/Panfrost (Mali-G72), variable clock seen up to 1053 MHz; software rendering also works |
| OpenGL ES in apps | Works in part: ES1/ES2/ES3 contexts, textures, app shaders and on-screen drawing; 70 PASS / 4 FAIL / 10 SKIP / 0 CRASHED in the 84-test GPU Check |
| Metal | Stable with `metal=2`; CoreImage and SceneKit draw and the Metal tab finishes with 106 of 137 tests passing; SpriteKit and MPS still have open failures |
| Touch | Physical touch (Himax) confirmed on the phone |
| Brightness | iOS brightness control works; power key turns the panel off, auto-lock works |
| Wi-Fi | Joins WPA2 networks from Settings and browses (Safari over HTTPS); 2.4 GHz and 5 GHz both connected in tests, with IP/DNS/HTTP 200 |
| Bluetooth | In progress: HCI init, LE scan and one ACL connection seen; the Settings list stays empty, no pairing or audio |
| Battery | Level shown in iOS; charging icon still partial |
| CPU clock | Load-based clock up to 2314/1950 MHz; 20 min of sustained load at 1898/1638 MHz on a test branch |
| USB control | Log, screen capture, simulated touch and restart over USB |

---

## What is still missing

| Area | State |
|---|---|
| Audio, vibration, flashlight | **No sound yet**: the codec answers, the amplifier does not; vibration and flashlight confirmed in the log only |
| Cameras and sensors | New drivers, **compile only** |
| Fingerprint | No driver |
| Modem | The modem processor boots and reads SIM and signal, but **does not register on the network**: no data, SMS or calls |
| Sleep with cores off | Images ready, **never exercised**; consumption not measured |
| 8th core in iOS | Seen on the phone with the hardware watchdog; not merged into `main` yet |
| Charging / USB-PD | The kernel does not control charging; **battery temperature is not read or watched** |
| Thermal stop (85 °C) | Never exercised |
| Screen margins | Fixed on a test branch; on `main` the camera hole still covers the clock |
| App Store / Apple ID / iCloud | The catalog opens without an account on test images; no sign-in has completed |

---

## Area tracker

| Area | State | Evidence |
|---|---|---|
| Boot to home screen | ✅ Works | Standalone from `boot_b`, 7 cores, SpringBoard in 13–21 s |
| Display / GPU compositing | ✅ Works | Mesa/Panfrost on Mali-G72, variable clock up to 1053 MHz |
| OpenGL ES in apps | ◐ Partial | 70 PASS / 4 FAIL / 10 SKIP / 0 CRASHED in 84 GPU Check tests |
| Metal | ◐ Partial | 106 PASS / 22 FAIL / 8 SKIP / 1 CRASHED in 137 tests; SpriteKit and MPS open |
| Touch + buttons | ✅ Works | Physical Himax touch confirmed; power wakes and locks |
| Brightness | ✅ Works | iOS brightness control, panel off and auto-lock seen |
| Wi-Fi | ✅ Works | WPA2 2.4/5 GHz, IP/DNS/HTTP 200 in tests |
| Bluetooth | ◐ Partial | HCI init, LE scan and ACL connection; empty list in Settings, no pairing or audio |
| Battery reporting | ◐ Partial | Level shown; charging icon partial, temperature not watched |
| Audio / vibration / flashlight | ✕ Not working | Codec answers, amplifier does not; no sound |
| Cameras / sensors | ✕ Compile only | New drivers, not seen working |
| Fingerprint | ✕ Missing | No driver |
| Modem / cellular | ✕ Not working | Reads SIM and signal but does not register; no data, SMS or calls |
| Sleep with cores off | ✕ Not tested | Images ready; consumption not measured |
| App Store / Apple ID | ◐ Partial | Catalog opens without an account; sign-in does not complete |

### GPU in numbers (System Check, on the phone)

- **OpenGL ES:** ES1/ES2/ES3 contexts, textures, app shaders and on-screen drawing. GPU Check closed at
  **70 PASS, 4 FAIL, 10 SKIP, 0 CRASHED** in 84 tests, with CoreImage and SceneKit drawing; skips are extensions
  Mesa/Panfrost does not expose (PVRTC, DXT, MSAA).
- **Metal:** the Metal tab now finishes: **106 PASS, 22 FAIL, 8 SKIP, 1 CRASHED** in 137 tests (image `glmetal42`).
  The crash is `mps.scale`; `metal.spritekit` has never passed. Detail:
  [docs/troika/METAL-PRE-GATE4.md](docs/troika/METAL-PRE-GATE4.md) (in Portuguese).
- **Clock and fluidity:** variable GPU clock seen up to **1053 MHz** with no failed jobs; GPU frame time fell
  from ~32 ms to ~13 ms between 338 and 1053 MHz, but motion stayed at **20–24 fps** because the drawing
  thread spends **~31 ms of CPU per frame**. The bottleneck is CPU feeding the GPU, not the GPU itself.
  Detail: [docs/troika/GPU-RESULTADOS.md](docs/troika/GPU-RESULTADOS.md) and
  [docs/troika/METAL.md](docs/troika/METAL.md) (in Portuguese).

---

## Getting started

The detailed documentation lives in [docs/troika/](docs/troika/README.md), in Portuguese. Start here:

1. [AGENTS.md](AGENTS.md) — rules for working on this fork (read first, human or AI).
2. [docs/troika/PORTAR.md](docs/troika/PORTAR.md) — what is proven, with logs, and how the port was done.
3. [docs/troika/ESTADO.md](docs/troika/ESTADO.md) — current state on the phone, what works and what is missing.
4. [docs/troika/IMAGEM-COMPLETA.md](docs/troika/IMAGEM-COMPLETA.md) — how the complete image is built and written to `boot_b`.
5. [docs/troika/INSTALACAO.md](docs/troika/INSTALACAO.md) — installation and the persistent `/private/var`.
6. [core/README.md](core/README.md) — the HakiOS build underneath (XNU sources, Mesa, user space from your own IPSW).

Building needs your own iOS 16.5 IPSW and files from your own phone's stock firmware. Nothing of either is in this
repository.

---

## Safety

- **Unlocked bootloader required.** Unlocking erases the phone. Back up first.
- **`userdata` is the iOS `/private/var`.** Do not boot Android from the other slot: Android may format it and the
  iOS data is gone.
- **Battery temperature is not watched** and the kernel does not control charging. Do not leave the phone charging
  unattended.
- Test images always carry `restart_to=fastboot` and are booted from RAM (`fastboot boot`) before anything is
  written. One test at a time, with image hash and log recorded.
- Never write identity, calibration or boot partitions; the full list is `ufs_never_written` in
  [core/xnu/files/bsd/sys/hakios.ufs_guard.h](core/xnu/files/bsd/sys/hakios.ufs_guard.h).
- Holding power for 6 s has left the phone in a bootloop and switched the slot to `a` (`fastboot set_active b`
  fixes it). Prefer `echo return` on the USB port, or volume down + power.
- The `INSTALL.md`, `TESTING.md` and `installer/update-binary` at the root belong to the Galaxy S9+ port: do not
  use them on this phone.

---

## What is not here

- **Apple:** no IPSW, no iOS/Darwin binaries, no device trees, no firmware. Every builder uses their own IPSW;
  generated files are git-ignored.
- **Motorola/Samsung:** no bootloader, no vendor firmware, no ACPM plugins. Anything taken from stock firmware is
  extracted by each builder from their own phone.
- **No phone's identity:** no IMEI, serial numbers, MAC addresses, network names or partition dumps. Boot logs of
  the test phone live under `docs/troika/logs/`, without identifiers.

---

## Origin and credits

This fork stands on other people's work, with thanks:

- **[HakiOS](core/README.md)** by the OOSEX GANG team — the XNU kernel work, loader, drivers and user-space
  replacements this port is built on.
- **The Galaxy A50 port** (`nespaces/ios-a50-exynos9610`) — the same Exynos 9610, and the direct base of this fork.
- **The Galaxy S9+ port** ([danstronics/ios-s9plus-exynos](https://github.com/danstronics/ios-s9plus-exynos)) —
  its README is kept as [README-S9PLUS.md](README-S9PLUS.md) and its history is this repository's history.
- The wider hackios community — ios-sweet, ios-topaz, ios-hyper, iDroid/iAuth, OneiOS and the r/hackios folks —
  whose published findings are referenced, with credit, wherever this fork learned from them.

Facts and architecture learned from other projects are cited where they are used; code is only reused where the
license allows it, file by file, with credit.

---

## Licenses

As upstream: the kernel parts (`core/xnu/`, `core/drivers/`) are APSL 2.0 derivative work of Apple's XNU; the rest
is MIT. See [core/LICENSE](core/LICENSE), [NOTICE](NOTICE) and [SOURCES.md](SOURCES.md). Apple, iOS and iPhone are
trademarks of Apple Inc.; Motorola and Moto are trademarks of Motorola Trademark Holdings; Samsung, Galaxy and
Exynos are trademarks of Samsung Electronics. They are used here only to identify hardware and the original
software.
