# redwood Linux 6.18 test kit (build #118, 2026-12-16)

This kit has everything to try the Linux 6.18 kernel on a POCO X5 Pro 5G / Redmi Note 12 Pro Speed (redwood): the
DerpFest ROM it is made for, the 6.18 kernel, the way back to the normal 5.4 kernel, and log tools. Once the ROM is
installed, you can switch between 6.18 and 5.4 at any time. Switching takes about 2 minutes in each direction. It changes only
the kernel (the `boot` partition of the slot you are on): your apps, data, settings and accounts are not
touched, and you never need to wipe or factory reset.

## What is new in #118 (since #111)

- Touch (Goodix GT9916): each touch event is read in one transfer, like the stock driver, so no more broken
  half-frames; a stuck "ghost" burst (5 or more fake fingers or jumping points within 3 s) resets the touch chip;
  normal 3- and 4-finger gestures no longer trigger that reset.
- Touch config handshake made exactly like the stock driver.
- Everything from #111 stays: top-edge and jumping-ghost filters, 67 W fast charge that resumes after cooling and
  re-plug, Wi-Fi/modem recovery fixes.

## Known issues (read before installing)

| Issue | What to do |
|---|---|
| **Do not power the phone off while a charger or USB cable is plugged in, and do not plug a charger into a phone that is off.** The phone then starts in "charging while off" mode, which can loop on a grey screen on 6.18. | Use **Restart** instead of Power off while on 6.18. If it loops: unplug the cable, hold **Power + Volume down** until fastboot shows, run `fastboot reboot`. Still looping: flash 5.4 (section 4) |
| Phantom touches (taps you did not make), mostly on non-original replacement screens and while charging. On the developer's phone this was traced to a replacement screen whose touch chip runs a different config; 5.4 shows the same | Report it with: original or replaced screen, charger plugged or not, the time (section 6) |
| FocalTech (FT3680) touch panels have never run this kernel | Wanted most, see section 5. Keep the PC and the 5.4 image at hand |
| Wi-Fi reconnect after a long time with the screen off is not fully tested | Test it (section 5) |

## Folder contents


| Path | What |
|---|---|
| `1-rom/DerpFest-v17-20261212-redwood-Official-Stable.zip` | the ROM, Android 17, build `1797095764` (3.3 GB) |
| `1-rom/boot.img`, `1-rom/vendor_boot.img`, `1-rom/dtbo.img` | the ROM's recovery and boot images, for installing the ROM (`boot.img` is the same file as `2-kernel/boot-5.4-20261216b.img`) |
| `2-kernel/switch-to-6.18-20261216b.zip` | installs the 6.18 kernel |
| `2-kernel/switch-to-5.4-20261216b.zip` | goes back to the normal 5.4 kernel |
| `2-kernel/boot-5.4-20261216b.img` | emergency: the normal 5.4 boot image, for fastboot |
| `2-kernel/boot-6.18-20261216b.img` | the 6.18 boot image, for fastboot users |
| `3-logs/collect-logs.sh`, `3-logs/collect-logs.bat` | save logs for a bug report (Linux/macOS, Windows) |
| `5-modules/redwood_susfs-v2.3.0-6.18.39-r1.zip` | optional KernelSU module: SUSFS root hiding for 6.18 (idle on 5.4) |
| `4-telegram/` | channel posts: announcement, pinned guide, bug-report template, test checklist |
| `SHA256SUMS` | checksums: `sha256sum -c SHA256SUMS` (Linux/macOS), or compare with `certutil -hashfile <file> SHA256` (Windows) |

Download the whole folder and check the checksums before flashing anything.

## 0. Install the ROM (only if you are not on build 1797095764 yet)

Already on DerpFest 20261212 with build `1797095764` (`adb shell getprop ro.build.version.incremental`)? Skip to
section 1.

From any other ROM this is a **clean install: it erases all data on the phone** (apps, photos, accounts). Back up
first. This is the only step of the kit that erases anything, and you do it once.

Firmware is not in this kit and is never written by it. The developer's phone runs Xiaomi HyperOS OS2.0.17.0 global
firmware. If you are on much older firmware, update it first the way your current ROM's guide says.

1. `adb reboot bootloader`
2. `fastboot flash dtbo 1-rom/dtbo.img`
3. `fastboot flash vendor_boot 1-rom/vendor_boot.img`
4. `fastboot flash boot 1-rom/boot.img`
5. `fastboot reboot recovery`
6. In recovery: **Factory reset > Format data / factory reset**, confirm.
7. **Apply update > Apply from ADB**, then on the PC: `adb sideload 1-rom/DerpFest-v17-20261212-redwood-Official-Stable.zip`
   (it may stop at about 47 % on the PC with a harmless message; the phone screen says when it is done).
8. **Reboot system now**. Set up the phone, turn on USB debugging (Settings > About phone > tap Build number 7 times,
   then Developer options > USB debugging).

The phone now runs DerpFest with the normal 5.4 kernel. Use it a day like this if you want a baseline to compare with.

## 1. Before you switch (check all of these)

| Check | How |
|---|---|
| Phone is redwood | Settings > About phone. Model POCO X5 Pro 5G or Redmi Note 12 Pro Speed |
| ROM is **DerpFest 20261212**, build number `1797095764` | `adb shell getprop ro.build.version.incremental` must print `1797095764`. Any other ROM or build: install the ROM first (section 0); the switch zips refuse any other build and write nothing |
| Unlocked bootloader, DerpFest recovery | as you installed the ROM |
| A PC with `adb` and `fastboot` (Android platform-tools) and a USB cable | `adb devices` lists the phone |
| Battery above 50 % | |
| Backup of photos/important data | good practice; the switch does not touch data |

Run the commands below from the kit folder.

## 2. Switch to 6.18 (about 2 minutes)

1. Phone on, USB debugging on, connected to the PC.
2. `adb reboot sideload` (the phone restarts into recovery, "ADB sideload" mode).
   If it only shows the recovery menu: choose **Apply update > Apply from ADB**.
3. `adb sideload 2-kernel/switch-to-6.18-20261216b.zip`
   The phone shows `Redwood kernel switch: Linux 6.18` ... `Writing boot_a` (or `boot_b`) ... `Done. Your data was not touched.`
   On the PC, adb may end with "Total xfer: 1.00x" or a harmless "(~47%)" message: the phone screen is what counts.
4. In recovery choose **Reboot system now**.
5. First boot takes about as long as usual. Check: Settings > About phone > Kernel version shows `6.18.39-4k-g0ad52ee4b5df ... #118`.

The zip checks the phone model, the ROM build and the image before writing, writes only the boot partition of the
slot you are on, and reads it back. If any check fails it prints `STOPPED: ...` and writes nothing.

Fastboot instead of sideload (same result): `adb reboot bootloader`, then `fastboot getvar current-slot`, then
`fastboot flash boot_a 2-kernel/boot-6.18-20261216b.img` (use `boot_b` if the slot is b), then `fastboot reboot`.

## 3. Switch back to 5.4 (about 2 minutes)

Same steps with the other zip: `adb reboot sideload`, `adb sideload 2-kernel/switch-to-5.4-20261216b.zip`,
**Reboot system now**. Kernel version shows 5.4 again (DerpFest's own kernel). Nothing else changes.

## 4. If something goes wrong

| What you see | What to do |
|---|---|
| A zip prints `STOPPED: made for ROM build ...` | wrong ROM build: nothing was written, just reboot |
| Phone stuck on the boot logo for more than 3 minutes, or restarts in a loop | hold **Power + Volume down** until fastboot shows, then `fastboot getvar current-slot` and `fastboot flash boot_a 2-kernel/boot-5.4-20261216b.img` (or `boot_b`), `fastboot reboot`. You are back on 5.4 with all data |
| Phone goes to recovery by itself | choose **Reboot system now**, or install `2-kernel/switch-to-5.4-20261216b.zip` from there (step 3). **Never** choose Factory data reset / Format data |
| Black screen but phone vibrates or is warm | hold Power 15 s to restart, then as above |
| A ROM update (OTA) is offered | switch back to 5.4 first, then update. The OTA brings its own 5.4 kernel; this 6.18 kit fits only build 1797095764 |

Switching kernels only ever writes `boot`; installing the ROM (section 0) writes only `dtbo`, `vendor_boot` and
`boot`. Never flash `abl`, `xbl`, `modem`, `persist`, `fsg`, `modemst*`, `tz`, `hyp`, `keymaster`, `devcfg`, `dsp`,
`bluetooth`, `frp` or `vbmeta`: a wrong write there can brick the phone or lose its IMEI.

## 5. How to test without disturbing daily use

- Switch in the evening or on a free day, not before you need the phone for work or travel.
- Use the phone normally on 6.18: the point is daily use, not benchmarks. If anything important fails (calls,
  mobile data, alarm), collect logs (section 6) and switch back to 5.4 at once; you lose nothing.
- Root: 6.18 has KernelSU-Next built in (install the KernelSU-Next manager app to use it). Going back to 5.4 gives
  the ROM's own kernel. If you used a Magisk-patched boot image before, patch the 5.4 image again after switching back.
- The first day, keep the 5.4 zip and the PC at hand.

Checklist (tick what works, note what does not):

| Area | Test |
|---|---|
| Touch | typing, scrolling, pull-down of the notification shade, 3- and 4-finger gestures, games; 5 minutes while charging (67 W charger and a PC port). Note any taps you did not make, with the time, and whether your screen is original or replaced |
| Display | 60/120 Hz (Settings > Display), brightness, always-on display, screen off/on 10 times |
| Fingerprint | unlock 10 times, screen off and on |
| Calls | normal call, speaker, Bluetooth headset call, call over mobile data (VoLTE/VoWiFi) |
| Mobile data | both SIMs, switch data SIM, 4G/5G |
| Wi-Fi | connect, 2.4/5 GHz, router off/on, screen off for 10 minutes then check that Wi-Fi is back |
| Bluetooth | headphones (music), watch/band, car |
| Camera | all four cameras (main, ultra-wide, macro, front), photo + video, flash/torch |
| Audio | speakers, earpiece, 3.5 mm headset, microphone in a voice note |
| Charging | 67 W charger: fast charge starts; unplug and replug: fast charge again |
| Battery | one full day; note the screen-on time and the drop overnight |
| Restart | Settings power menu > Restart 3 times (not Power off while plugged in, see Known issues) |
| Other | NFC (payment card or tag), IR remote app, vibration, sensors (auto-rotate, auto-brightness, proximity in a call) |
| Stability | no freezes, no restarts, no app crashes that 5.4 does not have |

**Wanted most:** phones with the **FocalTech** touch panel. Check which panel you have:
`adb shell cat /proc/bus/input/devices | grep -i -E "goodix|focal"` (on 6.18 a Goodix panel shows
`Goodix Berlin Capacitive TouchScreen`, a FocalTech one `fts_ts`). FocalTech phones have never run this kernel:
if touch does not work after switching, switch back with fastboot (section 4) and send the logs.

## 6. Logs for a bug report

Right after the problem (or right after the phone is back, if it restarted by itself):

- Linux/macOS: `sh 3-logs/collect-logs.sh`
- Windows: `3-logs\collect-logs.bat` (adb.exe on PATH)

Allow the root prompt on the phone (KernelSU-Next manager app > Superuser > allow `Shell`); without root the
script still saves logcat, but not the kernel log, which is the most useful part. The script makes a folder `redwood-logs-<time>`. Zip it and send it
with: what you did, what went wrong, the time it happened, which touch panel you have, whether the screen is
original or replaced, and which charger was plugged in. The logs contain your phone's serial number and the names of nearby Wi-Fi networks; share them only with the
developer.
