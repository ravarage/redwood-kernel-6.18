# Work order for Claude Code: the fixes that need the phone

For Claude Code CLI on the owner's PC, with the phone on USB. Everything that could be checked without the phone is
already in `kernel/`. What is left here can stop the phone from booting, cost data, or only shows on real hardware.
Start with part 1; do part 2 one task at a time.

## Rules

1. **RAM boot only.** Test every image with `fastboot boot <image>`. It writes nothing; holding the power button
   brings the installed kernel back.
2. **Never write a partition without the owner's yes in that session**, for that image and that partition. A yes for
   one image is not a yes for the next. Only `boot` of the running slot is ever a candidate.
3. Never write `abl`, `xbl`, `modem`, `persist`, `fsg`, `modemst*`, `tz`, `hyp`, `keymaster`, `devcfg`, `dsp`,
   `bluetooth` or `frp`. Never wipe data, never relock the bootloader.
4. **One risky change per image.** If something breaks, the cause is then known.
5. Before the first RAM boot: the owner has a backup of the photos and files that matter, the battery is above 50 %,
   and a copy of the installed boot image is on the PC with its sha256 noted. RAM boots still use the real `/data`,
   so a storage bug can damage it.
6. A change goes in for good only after its own test below **and** a day of normal use. Report what was not tested.
7. The phone's vendor modules are not rebuilt. `build/tools/check-modules.py` must print `0 would be refused`, and
   `uname -r` must stay `6.18.39-4k-g0ad52ee4b5df`, or display, sound and touch are gone after boot.
8. Do not power the phone off with a charger connected (known grey-screen loop of the 6.18 port). Use restart.

## Part 0: the first start, step by step

**Do not start #169 to #172, also not from RAM:** when `/data` is nearly full, an app that saves to a database can lock up
all of the storage. Fixed in #173. `ram-boot.sh` refuses them.

Image: `boot-6.18.71-173-TEST.img` (the owner has it from the Claude app). Its sha256 is in `README.md`, "Testing #173".
Get this branch first: `git fetch origin claude/epic-curie-8x0gi6 && git checkout claude/epic-curie-8x0gi6`.

1. Copy photos and files that matter to the PC. Charge above 50 %, then unplug the charger; only the PC stays connected.
2. In the KernelSU app: allow root for "Shell", and switch the module **#128** off. Restart once. The image has the touch
   fixes of that module built in; the module would replace that driver with an older build.
3. `build/tools/ram-boot.sh boot-6.18.71-173-TEST.img <sha256>`. It checks the image, ROM, battery, module and slot, saves
   the installed boot image and the logs of the installed kernel in `phone-logs/`, starts the image from RAM, waits up
   to 3 minutes for Android and compares the logs. It writes no partition, and stops at the first thing that is not right.
   A line with `LOOK` is to be read, not always an error.
4. Use the phone for 10 minutes and go through part 1.

If it does not come up: hold the power button until the phone restarts, let the installed kernel start, then
`build/tools/phone-check.sh crash` before anything else, and keep `phone-logs/crash`.

**Going back:** every restart starts the installed kernel again. That one needs the module #128: switch it on in the
KernelSU app and restart once more, or the ghost touches are back. Switch it off again before the next RAM boot.

Both kernels can use the same `/data`: in QEMU the real #118 image and #173 took turns on one F2FS disk, 12 starts, every
second one ended by a crash: no wrong file, `fsck` clean. "quota file may be corrupted, skip loading it" after a crash is no
damage: the kernel before was not sure of the count of the space, and Android's `fsck` repairs it at the start. Saving a file takes as many writes and flushes in #171 to #173 as in #118.

Compared with the released #118 boot image: ramdisk, device tree, command line and load addresses are the same bytes. The
kernel settings differ in USB network drivers and RNDIS (built in now), new CPU errata that this chip does not have, and
`ARM64_BTI_KERNEL`, which upstream switched off for this compiler and these cores do not support.

The module also sets `audio.offload.disable=1`. Without it compressed playback in the sound processor is on again, so
the sound tests check something new.

## Part 1: check the current image (no code change)

Nothing newer than #119's source has ever run on the phone. Do this before any task in part 2.
Run `build/tools/phone-check.sh after` again at the end; it saves the logs and does checks 1 to 3 by itself. The order for
the first evening: 1 to 5, 7, 9, 10, 8, then 11 overnight. The others can wait.

| # | Check | Good |
|---|---|---|
| 1 | `lsmod \| wc -l`, `dmesg \| grep -iE "disagrees\|Unknown symbol\|version magic"` | same modules as before, no such line |
| 2 | `dmesg \| grep -iE "BUG\|WARNING\|Oops\|blocked for\|detected stall"` | nothing new |
| 3 | `dmesg \| grep "exceeds max lookup limit"` | nothing (limit is 128 since #133; many missing Qualcomm services mean no modem, no Wi-Fi) |
| 4 | Touch for 10 minutes: typing, edges, 4 fingers, while charging, after 20 screen off/on | as good as with module #128 |
| 5 | Sound: MP3, FLAC and **WMA** files, 10 minutes each, screen off too; video; Bluetooth; a call | no skip, right position, WMA plays |
| 6 | During a call: power key does nothing, **volume down works**; after it, both keys work. Start a call with the power key held too | no key stays pressed |
| 7 | Calls, mobile data on both SIMs, Wi-Fi, VPN, hotspot, GPS, both cameras, fingerprint, Netflix HD | work |
| 8 | Battery module: `grep . /sys/class/power_supply/*/{status,temp,current_now,voltage_now}` every 10 s from 20 % to 80 % | fast charge starts, ends at 42 C and starts again after cooling; input is cut at 45 C (`xm_tbat_max_dc`, `xm_tbat_suspend_dc` in `kernel/drivers/power/supply/qcom_battmgr.c`). `temp` is in 0.1 C. New in #138: unplug the fast charger during a heat pause and plug in a plain one; it must charge at normal speed, also after cooling. Then fast charge again with the original charger. New in #147: write 0 to `/sys/module/qcom_battmgr/parameters/xm_fastchg_enable` during fast charge: it drops to normal speed within some seconds and `cat /sys/class/qcom-battery/redwood_fastchg` says tripped=1; write 1 and fast charge comes back. New in #148: `dumpsys suspend_control_internal \| grep pmic_glink.power-supply` (or `active_time_ms` of that name in `/sys/class/wakeup/*/`) is active during fast charge and inactive after it; with the screen off for 5 minutes during fast charge `temp` still ends it at 42 C |
| 9 | Vibration: keyboard taps, a long ringtone, then short effects right after it; torch at every level; camera flash; fingerprint unlock after a restart; NFC on, off and on again, then read a card | all work, `dmesg \| grep -iE "haptic\|flash\|hwkm\|nfc"` shows no error (these drivers changed in #135; vibration and NFC again in #137, vibration and flash in #146). Also: turn the torch on right after a flash photo, it must stay on |
| 10 | Video: H.264, HEVC and VP9 at 1080p and 4K, seek often, record a 4K clip and play it, a video call | no green or torn blocks, no stall; `dmesg \| grep -i "partial cmo"` prints nothing (#136 changed the cache sync of codec buffers) |
| 11 | Night on battery, screen off, Wi-Fi on; `/sys/power/suspend_stats/*`, `dumpsys batterystats` before and after | the phone suspends; drain is not worse than with the installed kernel |
| 12 | `grep . /sys/devices/system/cpu/bus_dcvs/*/cur_freq` idle and during a game, then the same after one suspend | the memory clocks still go up under load after suspend (#137 changed the counters behind them) |
| 13 | Sound paths changed in #139 to #143: music with the screen off to the end of an album (MP3 and FLAC, also with gapless on), a normal call, a WhatsApp or Signal call, a call recording, "Hey Google" with the screen off (switch it off and on in the settings a few times and try again: #143 changed how these sessions open and close), the equalizer and bass boost in a music app, voice recorder, USB-C to HDMI sound if there is an adapter | all work, `dmesg \| grep -iE "lsm\|adsp\|q6asm\|afe\|hpcm"` shows no new error compared with the installed kernel |
| 14 | Battery limiter: below 20 % battery, play a game with full brightness for 10 minutes, then leave the phone alone for a minute: `grep . /sys/class/thermal/thermal_zone*/type \| grep bcl` gives the zones, read `temp` and `trip_point_0_hyst` in each, then `cat /sys/devices/system/cpu/cpufreq/policy*/scaling_max_freq` | hyst 0 and temp 0 in all three, the CPU maximum is back at its normal value (before #146 it stayed low until a restart once `grep bcl-lvl /proc/interrupts` had counted) |
| 15 | Alarms in sleep: unplug the phone, set two alarms 10 and 20 minutes away, screen off, do not touch it. Then `grep rtc_alarm /proc/interrupts` | both ring on the minute and the count went up for each (#151 clears the alarm in the clock chip; before, the second could stay silent) |
| 16 | `grep . /sys/class/thermal/thermal_zone*/type`, find `quiet_therm`, `cpu_therm`, `wifi_therm`, `charger_therm0`, and read `temp` of each every second during a game for 5 minutes | all change slowly, no jump to the value of another one, no read error (#152 changed how long they wait) |
| 17 | In a file manager that may open `Android/data` (or `adb shell` in `/sdcard/Android/data/<an app>`): make a folder, rename it, move it into another one, copy a file of 100 MB in, delete all; then start two games that keep their data there | all work, `dmesg \| grep -i fuse` is empty (#153 changed how names are created and moved there) |
| 18 | Install and remove a large app from the Play Store, then a game over `adb install --incremental` if there is an APK with its `.idsig` file; pull and plug the USB cable a few times with `adb shell` open; USB tethering to the PC, cable out during a download and in again; Android Auto by cable if there is a car | all work, `dmesg \| grep -iE "incfs\|accessory\|scheduling while"` shows no error (#154 changed the locks of incfs and how a USB gadget is removed) |
| 19 | USB tethering: `getprop \| grep -iE "rndis\|usb.config"` and `ls /config/usb_gadget/g1/functions` (as root), then switch it on in the settings with the PC connected and look at `ls -l /config/usb_gadget/g1/configs/b.1` | the PC gets a network and an address. #155 adds `rndis.rndis`, which was missing before. If the ROM asks for `gsi.rndis` (Qualcomm's 5.4 name, not in this kernel), `setprop vendor.usb.rndis.func.name rndis` and try again; note the result here |
| 20 | With a USB-C hub or adapter, if there is one: a network adapter (Ethernet), a memory stick, a mouse; also a second phone with USB tethering on, connected by cable | Ethernet appears in the settings and has internet (#155 builds these drivers in; before, they were modules that the ROM does not have) |
| 21 | Memory: `cat /sys/block/zram0/{backing_dev,compressed_writeback,bd_stat,mm_stat}` after a day of use | only to know: a file or loop device in the first one means that Android moves memory of idle apps to the storage, and that the fix of #156 matters (before, an app could get back an old page of another one) |
| 22 | USB charging from a PC: connect 5 times, each time `cat /sys/class/power_supply/usb/{online,current_max,input_current_limit}` after 1, 3 and 10 s and `dmesg \| grep -iE "dwc3\|suspend"` | file transfer works each time, and the current does not fall to almost nothing for a moment after the PC has recognised the phone (#162 ignores a false suspend report of the USB controller) |
| 23 | USB-C headphones or a USB-C to 3.5 mm adapter, if there is one: `cat /proc/asound/cards`, two songs, a pause of a minute with the screen off, another song, volume up and down | every song starts and nothing skips (#164 has the workarounds of 60 more devices, among them many cheap adapters whose sound fails after a suspend) |
| 24 | A gamepad, if there is one, by Bluetooth or cable: buttons, vibration in a game, battery level in the Bluetooth settings | all work (#164: vibration of Switch pads of other makers such as 8BitDo, HORI and PDP pads, extra buttons of the DualSense Edge) |
| 25 | Saved data (#169 to #173 changed `fsync()`): messages, photos and settings made just before a restart are still there; apps install and open as fast as before | nothing is lost, `dmesg \| grep -i f2fs` shows no error, no app feels slower. The cost of the safer saving was never measured on the phone |
| 26 | 3 RAM boots, then a day of normal use | no reboot, no freeze |

Watch check 8 in person the first time. Unplug if `temp` passes 450 or the current does not drop by then: the fast charge rules were only run on a
PC with simulated temperatures (`build/tools/batt-test`). Never leave a first charge on a new battery module unattended.

If check 5 shows skips again, set `audio.offload.disable=1` (as #128 does) and test once more: that tells whether the
compressed offload path is the cause.

Installing is the owner's decision after days of this. `build/tools/flash-boot-a.sh` handles slot `_a` only; check
the slot first.

## Part 2: risky fixes, in this order

Hashes are mainline Linux. Get one with `git fetch --depth=2 <mainline> <full hash>`; adapt it to 6.18 by hand. For
each: look for follow-ups first (`git log --grep="Fixes: <first 8 digits>"`), build, `check-modules.py`, the QEMU tests
in `build/tools/`, RAM boot, its own test, part 1 again.

### 2.1 Deferred driver start: `e5e68000caf7`

- **What:** `drivers/base/dd.c`. Two drivers that both wait for something can keep waking each other, so boot takes
  much longer. Reported on a Qualcomm board with 6.18.63.
- **Why not done:** it changes when every driver starts. A wrong step means no display or no storage at boot.
- **Test:** `dmesg` time of the first `init` line and `cat /sys/kernel/debug/devices_deferred` before and after, 5 boots.
- **Keep if** all 5 boots are complete and not slower. If boot is not slow today, the gain is small; skipping is fine.

### 2.2 Storage command that times out during suspend: `01d5e237b339` together with `3a7e551ae4bc`

- **What:** `ufshcd_eh_timed_out()` in `drivers/ufs/core/ufshcd.c`. When the storage chip does not answer while the phone
  goes to sleep or wakes, error handling and power management can wait for each other and the phone freezes.
- **Never take the first without the second:** the first alone releases a command twice.
- **Watch out:** it removes `system_suspending` from `struct ufs_hba`. Leave the field in place, or the CRCs of the UFS
  symbols change. Keep the `trace_android_vh_ufs_eh_timed_out()` call. Our UFS has no MCQ, so the non-MCQ branch is
  the one that runs.
- **Test:** 200 suspend/resume cycles (`rtcwake` or screen off with adb over Wi-Fi) while copying a 2 GB file and
  comparing its sha256. `dmesg | grep -i ufs` must show no new error.
- **Stop at once** on any F2FS or UFS error; go back to the installed kernel and run `fsck` through recovery, not by hand.

### 2.3 Remoteproc stop errors: `9db31edf92dd`

- **What:** `qcom_pas_stop()` in `drivers/remoteproc/qcom_q6v5_pas.c`: the result of the second shutdown hides an error of
  the first, and Linux may then touch memory that is still locked (that resets the phone).
- **Not** `0ea50486978f`: our `qcom_q6v5_request_stop()` already stops a live firmware (our own version).
- **Test:** restart Wi-Fi firmware and modem once each, the way `patches/0169` and `0178` were tested. The phone must not
  reset, and calls and Wi-Fi must come back within 30 s.

### 2.4 Direct I/O checks: `14b007e17881`, `4b358aaac366`, `40d070cbb190`, `b0d8d56b7c93` as one set

- **What:** `block/bio.c`, `lib/iov_iter.c`: memory that is not aligned for the storage chip is refused early instead of
  going wrong later.
- **Why not done:** an app or service that works today by luck would get an error, and encryption and dm layers are
  involved.
- **Test:** first `build/tools/file-test` and `f2fs-test` in QEMU. On the phone: install and update 3 apps, take 50
  photos and a 4K video, play them, run a backup, compare checksums. Then `logcat | grep -iE "EINVAL|Invalid argument"`
  against a log from before.

### 2.5 Processor hotplug and scheduler: `c1fd8d5070db`, `bd3c45dd0128`, `0965587d00b8`, `5ff52502f88b`

- **What:** races when a core is switched off, wrong I/O wait accounting, wrong choice of idle state.
- **Why not done:** effects are speed and battery life, which QEMU cannot show. One image for each.
- **Test:** 1000 times `echo 0 > /sys/devices/system/cpu/cpu7/online; echo 1 > ...` under load for the first two; the
  overnight drain of part 1 for the other two. **Keep only with a measured gain** or a problem that goes away.
- `0965587d00b8` changes `struct task_struct`; if `check-modules.py` complains, drop it.

### 2.6 GPU clock: `1681fb3aef16`

- **What:** `clk_gfx3d_determine_rate()` in `drivers/clk/qcom/clk-rcg2.c`. It was found on SDM660.
- **First check whether it matters at all:** play a game and read `/sys/class/kgsl/kgsl-3d0/gpuclk`. If the clock moves
  through its steps, our GPU does not use this path: do nothing.

### 2.7 Old memory contents after swapping: `eccbd49e6cd6`

- **What:** `shrink_folio_list()` in `mm/vmscan.c`. While memory is moved to zram, another core can for a moment still read
  the old contents of a page. An app would crash or misbehave at random, very rarely.
- **Why not done:** it rewrites the loop that frees memory, and Android's own hooks sit in the same loop. A mistake means
  freezes or killed apps under memory pressure. It is from December 2026, so look for follow-ups first.
- **Test:** `build/tools/mm-test` for 10 minutes in QEMU. On the phone: open 25 heavy apps in turn for 30 minutes, then
  compare `pgscan*`, `pgsteal*`, `allocstall*` in `/proc/vmstat`, app restarts in `logcat` (`lowmemorykiller`) and battery
  drain with the image before.
- **Do this last.**

### Look first, take only if the problem is seen

| Fix | Only if |
|---|---|
| `7dec5cedf7b2` UFS auto-hibernate register race | `auto_hibern8` is written while running, or UFS errors after a gear change |
| `42bef6c1e12a` lost poison markers | an app that uses userfaultfd crashes |
| `75231d615966` tasks missed in a cgroup walk | apps are not frozen or killed as a group |
| `357af2197e41`, `1e0c57cf5dcd`, `9abc9d917c6e` memory release of remote processors | a crash when a firmware restarts |

### Do not take

- `5106dbab44fb` (USB-C status after notifications): taken back in mainline by `0dc580d4a651`.
- `82d5c85ec288` (battery lock) and `c7c56b6ec077` (USB-C worker in suspend): already in our tree.
- `d22343336beb`, `19f018a8a898` (watchdog in suspend): our watchdog driver does not use that code.
- `7e0167159385`, `691e6bfc2ecd` (Bluetooth `hci_qca`): the ROM drives Bluetooth itself through `btpower.ko`.
- `e510b597d8af`, `b3da73f09499` (UFS MCQ): this chip has no MCQ.
- `515197fb5cf9` (conntrack helper bit): needs `b8b09dc2bf35`, which 6.18 does not have.

### Left out: they change a structure that the ROM's modules know

Stable fixes that Google's merges skipped because they add fields to a structure in the module interface. The 65 modules
of this ROM know the same structures, so with these in the tree `check-modules.py` refuses modules. They can come in only
when the modules are rebuilt, or when someone writes a version that leaves the structure alone. #158 has the ones that
could be taken without that. Hashes are from Android's `common` tree.

- Sound: `dcca9b6064c3`, `91d0048a97e0`, `6904743ab77e` (stream closed while it drains), `aee83c204f80`
- Files and memory: `31c1d19ead2c`, `3267512ad1c2`, `9381e610def0`
- io_uring: `8c9c12d51e32`, `bc0205eceb27`, `43b4f794d935`, `8bfd0b631926`, `2c88d978f1df`
- Network: `8eed5519e496`, `d09a78a2a469`, `c164a431a646`, `2b9fd1a0abf0`, `22c1264415ef`, `e68eadffb724`,
  `dedd34b0f231`, `4bf5dee2b4ad`, `b71c101bbb98`, `d6c18cadfc6c`
- IPsec: `ae12bd0175b2`, `fee0b300b693`, `d4a171f1bcd6`
- Connection tracking helpers: `dcb0f9aefdd6`, `322371b09058`, `bc6b1da681ab`, `f540bf1291a9`, `515197fb5cf`
- BPF: `c3fd8e5fd100`, `0b1c83dc3c44`, `98ff9cff0b94`, `c43c348a8446`, `1e28a5e52d32`, `927c9c985f3e`
- CPU, interrupts, perf: `eee2a44e4e2b`, `415d04ac8eaf`, `dc2a1ad56f8f`, `397f1a2dbdd6`, `89a9e003a2ef`, `ccf37c31e159`,
  `b67fb3955b07`
- Other: `83df541b1f18`, `ed0aff60f83a`, `82028344caee`, `845a2737e0f5`, `f15cde112984`, `f44ae8ce156a`, `4a65eaf146f0`,
  `de891c73c1cf`

### Off on purpose

- `CONFIG_QCOM_MSM_SUBSYS` (`/dev/subsys_modem` and the others for `per_mgr`): neither the config nor the device tree of the
  phone has it. Turning it on needs `sm7325-redwood-subsys.dtsi` in the device tree too, which is another partition.
  `build/tools/subsys-test` tests the driver as a module.

### 2.8 Vendor modules whose source has fixes that the image does not carry yet

The copies in `kernel/kernel/module/redwood/` are older than the source for the modules below. The cloud session has no
Qualcomm 6.12 headers (`src/qcom-6.12`), only stand-ins, so it did not replace them. Build each one on the PC with its
script in `build/tools/`, one module per image, and compare its imports with `check-modules.py` before the RAM boot.

| Module | Fixed in source | Test |
|---|---|---|
| `msm-vidc.ko` | An output buffer that the codec returns as read only kept a reference for ever; a buffer above 4 GiB of codec address space was reported as allocated after it was freed. Both only happen after another error | check 10 of part 1, Netflix HD |
| `qseecom_dlkm.ko` (in the ROM, not in the image) | After a command with a very fragmented buffer, the next failing command freed the same memory twice | fingerprint, screen lock, Netflix HD |
| `camera.ko` | A camera buffer that the IOMMU refused to map was used as if it was mapped; the clean-up after a failed mapping freed the wrong address range and would stop the kernel; a failed copy from user space was returned as a positive number. All only happen after another error | photo with each lens, 4K and 1080p60 video, front camera, one video call |

Seen while comparing the shipped modules with a build of their source: `msm_kgsl.ko` (image), `qseecom_dlkm.ko`,
`qti_qmi_cdev.ko` and `qti_qmi_sensor.ko` (ROM) were compiled for `CONFIG_HZ=250`, but this kernel has always used 300.
Their fixed timeouts are therefore one sixth shorter than written (5 s GPU waits last 4.2 s, the TrustZone
wait of 30 s is 25 s). Nothing seen on the phone points to a problem. A rebuild of these modules corrects it; do not
change `CONFIG_HZ` for it, because `goodix`, `camera.ko` and the kernel itself are built and tested with 300.

### 2.9 Background resume of devices during suspend: `4fb352df14de` together with `b2f6648c7356`

A device that is asked to wake up while the phone is going to sleep waits until the phone is awake again, because the
work queue for it is frozen. If the storage queue is what is being woken, the suspend can hang. The first commit stops
freezing that queue; the second keeps the USB host on a frozen one, which it needs. The vendor drivers were written for
the frozen queue, so this can also wake a device too late in the suspend.

Test: screen off without a charger, 50 suspends and resumes with `/sys/power/wakeup_count` or an alarm, music over
Bluetooth, a USB stick plugged in while the screen is off, then one night. `dmesg` must show no `PM: failed`, no
warning from `runtime.c`, and the deep-sleep share must not be lower than before.

### 2.10 Fewer broadcasts after a write fault: `79301c7d605a` and `cb1fa2e99955`

When an app writes to a page it still shares with the process it was forked from, the kernel makes the page writable
and tells all CPUs to forget the old entry. With these two only the CPU that wrote forgets it; another CPU takes one more
fault if it still has the old entry. The gain was measured on servers with many cores. The eight cores of this phone
share one cluster, where the broadcast is cheap, so it may gain nothing here. A mistake would show as a thread that
faults for ever. Mainline needed one correction so far, `3c47ec82540c`, for hugetlb, which this kernel does not have.
Do not take `752a0d1d483e` (level hint) without `b7d9d2e3a8ab`.

Test: `simpleperf stat -e page-faults,cpu-cycles` for 20 cold starts of the same 5 apps on both kernels, 5 rounds each.
Keep it only if the difference is larger than the spread between the rounds, then use the phone for a day.

## Reporting back

For each task write into `docs/PHONE-RESULTS.md`: date, image sha256, the commit, the test with its numbers, kept or
dropped, and what was not tested. Then commit on a branch. Never include serial numbers, IMEI, phone numbers, account
names or Wi-Fi names; clean the logs first.
