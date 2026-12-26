# Linux 6.18 for Xiaomi redwood (POCO X5 Pro 5G / Redmi Note 12 Pro Speed)

A Linux **6.18.39** kernel (Android Common Kernel `android17-6.18`) for the Snapdragon 778G (SM7325, "yupik")
redwood, running the DerpFest 17 (Android 17) ROM in place of the stock 5.4 kernel.

Status of kernel **#118** (2026-12-16): boots with SELinux enforcing. Working and tested on the phone:
- display (60/120 Hz) and touch (Goodix);
- GPU (KGSL), all four cameras and the flash;
- audio: speakers, earpiece, headset, Bluetooth A2DP/SCO;
- video codecs, Widevine L1 (Netflix HD);
- Wi-Fi with firmware-crash recovery, Bluetooth, mobile data on both SIMs;
- 67 W fast charge, fingerprint, IR blaster, haptics, sensors, suspend/resume.

Kernel **#119** (2026-12-26) is #118 with a new audio module. It boots in QEMU and the module loads there; it has
**not run on a phone yet**. Changes, all in `modules/audio-6.18`:
- compressed offload playback reports its real position and sample rate (it always reported 0) and can no longer
  hang at the end of a track or after pause/resume near the end;
- `/dev/msm_wma` and `/dev/msm_wmapro`, which Qualcomm's WMA decoders open, exist again; WMA Pro offload sends its bitrate;
- a PCM stall is given 4 s again instead of 1.2 s; AFE proxy, host voice and DTMF copies are fixed; low-latency
  MMAP streams no longer leak their buffer.

NFC switches on, but reading a card is untested. FocalTech-touch units have never run this kernel.

Touch: #110-#118 filter ghost contacts (top-edge strip, contacts that jump on their second frame, and a chip reset
on a burst of 5+ fake fingers). The phantom touches on the developer's phone were traced to a replacement display
whose GT9916 runs its own config (0x63806638 instead of the ROM's 0x637f8483) and answers SPI reads one transfer
late; 5.4 shows the same. The filters are a mitigation for such panels, not a kernel bug fix.

## Repository layout

| Path | What |
|---|---|
| `kernel/` | Full kernel source of the newest build, #118 (branch `redwood/118-goodix-four-finger`, commit `553c82a2e61c8`). Older builds: apply `patches/` up to their number |
| `patches/` | Our 186 commits on top of ACK `android17-6.18` @ `0aa604df2bd0` (`patches/BASE`), as `git format-patch` files. Apply them to that commit to get `kernel/` with history |
| `modules/` | Out-of-tree vendor module sources as built (camera, audio, video, display, GPU, data/IPA, FastRPC, secure, thermal, touch FTS, haptics, fingerprint, ...). `modules/SOURCES.txt` = tree, commit, branch, upstream |
| `build/` | Build scripts (`build-119.sh` swaps the audio module in the released #118 image, `build-118.sh` is the last full build, older `build-110.sh` .. `build-117.sh`), kernel config, the embedded-module patch, boot image packer, install-zip maker, flashing helpers, the battery/fast-charge module source, ROM-side patches |
| `build/embedded-ko/` | The exact module binaries inside #119 (SHA256SUMS inside; #118 differs only in `redwood_platform_dlkm.ko`, #110-#117 also in `redwood_goodix_berlin_core.ko`) |
| `test-kit/` | Tester guide (`README-TEST.md`: switching between 6.18 and 5.4 without touching data, emergency steps, checklist) and log collectors. The full kit (ROM, kernels, logs tools) is shared as a folder outside GitHub; its layout is in the guide |
| branch `rom-6.18` | ROM side of the port (vendor module sets, loader scripts, init, SELinux, device-tree patches), only the 6.18 parts |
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
running DerpFest 20261212 (incremental 1797095764): flash `boot-6.18-20261216b.img` to the active boot slot, or
install `switch-to-6.18-20261216b.zip` from recovery. `switch-to-5.4-20261216b.zip` (or `boot-5.4-20261216b.img`)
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
| redwood 6.18 kernel | **suvojeet-sengupta** (`github.com/suvojeet-sengupta`: redwood-6.18-devicetrees, redwood-6.18-modules) | 6.18 device trees and modules: goodix fingerprint driver, rmnet_shs/rmnet_offload, an alternative msm-vidc, device-tree reference |
| Xiaomi stock kernel and firmware (redwood, Android 14) | Xiaomi | reference only: decompiled stock modules (e.g. `goodix_core.ko`) to compare behaviour; vendor firmware and HALs stay on the phone and are not in this repository |
| FocalTech FT3680 driver | FocalTech / Xiaomi (via the redwood vendor kernels) | `modules/touch-6.18` |
| Awinic AW882xx amplifier and haptic drivers | Awinic (via the vendor kernels) | `modules/audio-6.18`, `modules/haptics-6.18` |
| KernelSU-Next | KernelSU-Next developers (`github.com/KernelSU-Next/KernelSU-Next`) | root (`kernel/drivers/kernelsu`) |
| DerpFest ROM | DerpFest team and the redwood maintainers | the Android 17 ROM this kernel runs under |
| LLVM/Clang, AOSP mkbootimg | LLVM project, AOSP | toolchain, boot image tools |

### Thanks

Special thanks to **genie1997** for the Vajra 5.4 and Vajra-Neo 6.12 redwood kernels, and to **suvojeet-sengupta**
for the redwood 6.18 kernel work. This port could not have been done without their kernels: they were the
reference for every driver, every pin and every rail on this board.

Port work: ravarage (owner), with AI coding assistants (Anthropic Claude, Xiaomi MiMo, and others) under the
owner's direction; commits list them as co-authors.

## Licence

The kernel and all kernel modules: GPL-2.0-only (see `kernel/COPYING` and each module's headers). Documentation
and scripts in `docs/` and `build/` written for this port: GPL-2.0-only as well. Release images contain the
DerpFest ramdisk.
