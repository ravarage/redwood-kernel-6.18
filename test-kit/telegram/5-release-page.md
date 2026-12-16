# Linux 6.18 for redwood — test build #118

**Device:** POCO X5 Pro 5G / Redmi Note 12 Pro Speed (redwood)
**Kernel:** Linux 6.18.39 #118 (Android Common Kernel `android17-6.18`), KernelSU-Next built in
**ROM:** DerpFest 17 (Android 17), 20261212, build `1797095764`. This is the only ROM build it works with.
**Date:** 2026-12-16
**Status:** public TEST build, tested on one phone (the developer's daily phone)

**Download:** https://drive.google.com/drive/folders/17ycuVoEeZASnG2TDtv2N6J6BGyD8sOk4?usp=sharing

## Changelog

**#118 (since #111)**
- Touch (Goodix GT9916): each touch event is read in one transfer, as the stock driver does. This means fewer broken half-frames.
- Touch: a stuck "ghost" burst (5 or more fake fingers, or jumping points, within 3 s) resets the touch chip. Normal 3- and 4-finger gestures don't trigger the reset.
- Touch: the config handshake now works exactly like the stock driver's.
- Kept from earlier builds: the top-edge and jumping-ghost filters, 67 W fast charge that resumes after cooling and re-plug, and Wi-Fi/modem crash recovery.

**What works (developer's phone)**
- Calls, VoLTE, mobile data on both SIMs, Wi-Fi, Bluetooth
- All 4 cameras, video, flash, torch
- Display 60/120 Hz, AOD, fingerprint
- 67 W fast charging
- Speakers, earpiece, mics, NFC, haptics, sensors, suspend/resume
- Widevine L1, SELinux enforcing

**Not confirmed yet:** FocalTech touch panels (never tested), IR blaster, 3.5 mm headset, NFC card reading.

## Known issues
- **Don't power off with a charger or USB plugged in** (use Restart). The charging-while-off mode can loop on a grey screen. Fix: unplug, hold Power + Vol− for fastboot, run `fastboot reboot`. If it still loops, flash the 5.4 boot image.
- Phantom touches can happen on some **replacement screens**. On the developer's phone they come from the replaced display's touch chip and happen on 5.4 too. The filters reduce them but can't remove them.
- Wi-Fi reconnecting after the screen has been off for a long time isn't fully tested.
- Don't accept a ROM OTA while on 6.18. Switch to 5.4 first.

## Files
| File | What | SHA-256 (start) |
|---|---|---|
| `1-rom/DerpFest-v17-20261212-redwood-Official-Stable.zip` | ROM (3.3 GB, clean install) | `ead61826701b7de1` |
| `2-kernel/switch-to-6.18-20261216b.zip` | install 6.18 from recovery (no wipe) | `864006bbd846b09d` |
| `2-kernel/switch-to-5.4-20261216b.zip` | back to stock 5.4 (no wipe) | `2ab09f5d3b1a829f` |
| `2-kernel/boot-6.18-20261216b.img` | 6.18 boot image (fastboot) | `a74482fd34d8ecb7` |
| `2-kernel/boot-5.4-20261216b.img` | 5.4 boot image (emergency restore) | `81c3577090bd8ba3` |
| `3-logs/collect-logs.sh` / `.bat` | log collector for bug reports | |
| `README-TEST.pdf` | full install and test guide | |

The full hashes are in `SHA256SUMS`. Check them with `sha256sum -c SHA256SUMS`.

## Install (short)
1. Be on DerpFest 20261212 (`adb shell getprop ro.build.version.incremental` prints `1797095764`).
2. `adb reboot sideload`, then `adb sideload switch-to-6.18-20261216b.zip`, then Reboot system now.
3. About phone > Kernel version ends with `#118`.

To go back: run the same steps with `switch-to-5.4-20261216b.zip`. Your data stays on both kernels.

## Reporting bugs
Run `collect-logs` right after the problem and send the zip privately (it contains your phone serial and nearby Wi-Fi names). Include your touch panel (Goodix/FocalTech), whether your screen is original or replaced, the time it happened, and whether a charger was plugged in.

*Test build: use at your own risk. Never flash anything except `boot`.*
