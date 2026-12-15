# Linux 6.18 for Xiaomi redwood (POCO X5 Pro 5G / Redmi Note 12 Pro Speed)

A Linux **6.18.39** kernel (Android Common Kernel `android17-6.18`) for the Snapdragon 778G (SM7325, "yupik")
redwood, running the DerpFest 17 (Android 17) ROM in place of the stock 5.4 kernel.

Status of kernel **#110** (2026-12-15): boots with SELinux enforcing. Working and tested on the phone:
- display (60/120 Hz) and touch (Goodix);
- GPU (KGSL), all four cameras and the flash;
- audio: speakers, earpiece, headset, Bluetooth A2DP/SCO;
- video codecs, Widevine L1 (Netflix HD);
- Wi-Fi with firmware-crash recovery, Bluetooth, mobile data on both SIMs;
- 67 W fast charge, fingerprint, IR blaster, haptics, sensors, suspend/resume.

NFC switches on, but reading a card is untested. FocalTech-touch units have never run this kernel.

**#111 (in test, not yet in a release):** adds a second touch ghost filter. On a charger the chip also reports
ghost contacts anywhere on the panel that jump 90-330 px between their first two frames (8 ms); a new contact is
now held one frame and dropped if it jumped like that (patch 0181).

Not released to anyone yet: the owner decides when it is ready.

## Repository layout

| Path | What |
|---|---|
| `kernel/` | Full kernel source of the newest build, #111 (branch `redwood/111-ghost-jump-filter`, commit `8e780440180b0`). #110 = this tree without patch 0181 |
| `patches/` | Our 181 commits on top of ACK `android17-6.18` @ `0aa604df2bd0` (`patches/BASE`), as `git format-patch` files. Apply them to that commit to get `kernel/` with history |
| `modules/` | Out-of-tree vendor module sources as built (camera, audio, video, display, GPU, data/IPA, FastRPC, secure, thermal, touch FTS, haptics, fingerprint, ...). `modules/SOURCES.txt` = tree, commit, branch, upstream |
| `build/` | Build scripts (`build-111.sh`; `build-110.sh` for the release), kernel config, the embedded-module patch, boot image packer, install-zip maker, flashing helpers, the battery/fast-charge module source, ROM-side patches |
| `build/embedded-ko/` | The exact module binaries that #111 links into the Image (SHA256SUMS inside; #110 differs only in `redwood_goodix_berlin_core.ko`) |
| `docs/` | Hardware documentation: `HARDWARE.md` (start here), generated pin map, power rails, buses, devices; the live dump and the tools that produced them |

## Hardware documentation

`docs/HARDWARE.md` describes every part of the board: chip, bus and address, each pin and what it does, each
supply rail and its voltage, and the driver. It includes a block diagram. The tables behind it are generated
from the booted device tree and a read-only dump of a running phone:

- `docs/generated/PINOUT.md`: all 176 SoC pins (used, free, TrustZone-reserved, low-power-island), PMIC GPIOs,
  audio LPI pins, with live direction/level/pull/drive and every device-tree user;
- `docs/generated/POWER.md`: all 61 rails with voltage ranges and consumers, plus the live regulator tree;
- `docs/generated/BUSES.md`: I2C/SPI/UART engines, pins, clock, devices and addresses;
- `docs/generated/DEVICES.md`: every device with its bound driver.

## Building

See `build/BUILD.md`. In short: clang/LLD 23.1.5, `ARCH=arm64 LLVM=1 LOCALVERSION=""`, the config in
`build/config-6.18.39-redwood`; the release string must be exactly `6.18.39-4k-g0ad52ee4b5df` or the ROM's
modules will not load. `build/build-111.sh` embeds the vendor modules and builds the Image;
`build/tools/switch-zip/make.sh` makes the boot image and the install zips.

## Installing

Images and zips are in the GitHub **Releases** of this repository (not in the source tree). Only on a redwood
running DerpFest 20261212 (incremental 1797095764): flash `boot-6.18-20261215c.img` to the active boot slot, or
install `switch-to-6.18-20261215c.zip` from recovery. `switch-to-5.4-20261215c.zip` (or `boot-5.4-20261215c.img`)
goes back to the stock 5.4 kernel. Keep a copy of your own boot image. Never flash anything to `abl`, `xbl`,
`modem`, `persist`, `fsg`, `modemst*`, `tz`, `hyp`, `keymaster`, `devcfg`, `dsp`, `bluetooth` or `frp`.

## Credits: what we used, from whom

This kernel stands on a lot of other people's work. Everything below is GPL-2.0 (kernel and kernel modules)
unless its own files say otherwise; their copyright notices are kept in the sources.

| What | From | Used for |
|---|---|---|
| Linux kernel | Linus Torvalds and the Linux kernel community (kernel.org) | the kernel; mainline drivers used as-is or with redwood fixes: `ath11k` (Wi-Fi, Qualcomm/ath11k maintainers), `goodix_berlin` touch (Neil Armstrong / Linaro and contributors), `pinctrl-msm`, `ufs-qcom`, `dwc3`, `qcom_battmgr`/`pmic_glink`, `spmi`, `remoteproc`, `pm8008`, `rtc-pm8xxx`, ... |
| Android Common Kernel `android17-6.18` | Google / AOSP (`android.googlesource.com/kernel/common`) | base tree (`0aa604df2bd0`, 6.18.39), GKI config and vendor hooks |
| Qualcomm open-source vendor drivers | Qualcomm / CodeLinaro (`git.codelinaro.org/clo/la`) | graphics-kernel (KGSL, `gfx-16.0`), display-drivers 12.13, mm-drivers 12.13, wlan platform 22.3, audio-kernel, camera-kernel, dataipa, video, securemsm, devicetree, `kernel/qcom` 6.12; ported to 6.18 here |
| Vajra 5.4 redwood kernel | **genie1997** (Vajra kernel, the stock kernel of DerpFest redwood) | the 5.4 reference for every driver and the stock device tree (pins, rails, camera slots); FM driver port; the kernel we compared every behaviour against |
| Vajra-Neo 6.12 redwood kernel | **genie1997** (`github.com/genie1997/android_kernel_xiaomi_redwood-6.12`) | port base for several techpacks (data/IPA, DCVS, mi_thermal, rq_stats, QTI SCM calls), redwood device-tree reference |
| redwood 6.18 and 6.12 kernels | **suvojeet-sengupta** (`github.com/suvojeet-sengupta`: redwood-6.18-devicetrees, redwood-6.18-modules, redwood-6.12-kernel) | 6.18 device trees and modules: goodix fingerprint driver, rmnet_shs/rmnet_offload, an alternative msm-vidc, device-tree reference |
| Xiaomi stock kernel and firmware (redwood, Android 14) | Xiaomi | reference only: decompiled stock modules (e.g. `goodix_core.ko`) to compare behaviour; vendor firmware and HALs stay on the phone and are not in this repository |
| FocalTech FT3680 driver | FocalTech / Xiaomi (via the redwood vendor kernels) | `modules/touch-6.18` |
| Awinic AW882xx amplifier and haptic drivers | Awinic (via the vendor kernels) | `modules/audio-6.18`, `modules/haptics-6.18` |
| KernelSU-Next | KernelSU-Next developers (`github.com/KernelSU-Next/KernelSU-Next`) | root (`kernel/drivers/kernelsu`) |
| DerpFest ROM | DerpFest team and the redwood maintainers | the Android 17 ROM this kernel runs under |
| LLVM/Clang, AOSP mkbootimg | LLVM project, AOSP | toolchain, boot image tools |

### Thanks

Special thanks to **genie1997** for the Vajra 5.4 and Vajra-Neo 6.12 redwood kernels, and to **suvojeet-sengupta**
for the redwood 6.18 and 6.12 kernel work. This port could not have been done without their kernels: they were the
reference for every driver, every pin and every rail on this board.

Port work: ravarage (owner), with AI coding assistants (Anthropic Claude, Xiaomi MiMo, and others) under the
owner's direction; commits list them as co-authors.

## Licence

The kernel and all kernel modules: GPL-2.0-only (see `kernel/COPYING` and each module's headers). Documentation
and scripts in `docs/` and `build/` written for this port: GPL-2.0-only as well. Release images contain the
DerpFest ramdisk.
