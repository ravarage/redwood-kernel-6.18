# Linux 6.18 for Xiaomi redwood (POCO X5 Pro 5G / Redmi Note 12 Pro Speed)

A Linux **6.18.71** kernel (Android Common Kernel `android17-6.18`) for the Snapdragon 778G (SM7325, "yupik")
redwood, running the DerpFest 17 (Android 17) ROM in place of the stock 5.4 kernel.

Kernel **#196** (2026-12-30) is the source in `kernel/`. It is #195 with a new name, installed on the author's phone with ROM 1798645443. #195: Linux 6.18.71 with our port, the touch fixes of #128, the
audio fixes of #119 (WMA included), 6.18.71's F2FS fixes and more than 800 fixes taken from mainline Linux (listed in the
commit messages). It is installed on one phone, the author's POCO X5 Pro 5G, since 2026-12-29; #173 to #194 were steps on the
way. `kernel/` has three small fixes more than #196, which are in no image yet. **This is a test kernel, without any warranty: keep
your own `boot.img` and a backup of your data.** Since #196 it calls itself `6.18.71-ravarage`. The ROM's `KERNEL_RELEASE` must say
the same: ROMs up to 1798570922 want the old name `6.18.39-4k-g0ad52ee4b5df` and get no display with #196, and newer ROMs get none
with #195 and older.

New in the last builds:
- **After #196, in no image yet:** ath11k: when the last step of going to sleep fails, the interrupts of the Wi-Fi are switched on
  again. Before, Wi-Fi stayed dead until a restart. Mainline has the same bug. From mainline: a program started out of a
  signal handler could go on with a system call of the program before it (`core-test` shows it), and two register writes of the USB PHY
  had mask and value swapped.
- **#195:** Android starts again. **#130 to #180 do not start Android:** 6.18.71 checks reads of EROFS with the rights of whoever
  reads, and SELinux refused that for the APEX packages (no data was damaged). `erofs-test` with `FILE=1` now shows this in QEMU.
  Wi-Fi comes back after a crash of its firmware, which 6.18.71 had broken too, and a failed recovery no longer keeps the
  phone awake. The touch chip sleeps with the panel, as in #127. Fixes for storage and power management during suspend, and
  for error paths of the video, camera and qseecom modules. With `build/ksu-redwood.patch` the modules also load when the
  phone is charged while powered off (it restarted for ever on a grey screen). Settings show the real Linux version.
- **#173:** Do not use it, nor #169 to #172. Those four could lock up `/data` when it was nearly full and an app saved to a database.
  A wait that #169 had added for power cuts was in the wrong place (stuck in 7 of 7 test runs, now in none). The new
  `fs-stall-test` looks for this: eleven tasks save, clean, sync and fill the disk at once. 14 new fixes from mainline: F2FS (10;
  one stops a false alarm of a broken file system while it cleans up during a database commit), USB (a card
  reader that returned wrong data, disks with cut-off answers, a hub, a counter).
- **#172:** Four more bugs that show after a power cut or crash at a bad moment, and one crash, all in mainline Linux too. F2FS
  (`/data`): `fdatasync()` after a part of a file above 4 MB had been set to zero could lose that change. The count of the
  space that each user takes could be wrong without `fsck` being told: 6 of about 1,700 checkpoints with the timing widened
  for the test, and 10 of 13 power cuts during a remount; none now. The files themselves were right. ext4: a direct synced
  write behind the old end of a file could be lost (3 of 64 before, none of about 260 now), and with the `inline_data` option a
  small file that grew at the wrong moment could stop the kernel. New `fs-quota-test`, `fs-size-test` and `fs-cost-test`.
- **#171:** `fsync()` and `sync()` of F2FS (`/data`) returned while data was only in the cache of the storage, in
  mainline Linux too, found with a new test. Asynchronous direct writes followed by `fdatasync()`: 9,673 of 9,703 were
  not safe before. Two tasks that saved the same file at once: 2,246 of 24,537. `sync()` after existing blocks had
  changed: 39 of 14,359. With this build none in 8,000 to 90,000 tries each. Direct `O_DSYNC` writes could also lose
  the new size of the file or the place of the data, and `fsync()` could save an atomic commit of a database half
  done. ext4: with the `inline_data` option very small files could lose data, and after a power cut the file system
  could refuse to mount; a synced write behind the old end of a file could be lost. FAT: after a write
  behind the end of a file the gap could show old data. `fast_commit` (not used by this phone) has three more fixes; the
  debug kernel still warns about the order of its locks. `fdatasync()` after
  `FALLOC_FL_ZERO_RANGE` in a file above 4 MB is fixed in #172.
- **#170:** Saved files survive a power cut in more cases. The test disk now answers out of order, as real storage does, and
  that showed waits that were missing (in mainline Linux too). F2FS (`/data`): while it cleaned up in the background, a
  file or database that had just been saved could have garbage in it after a sudden power loss: 3 of 738 simulated power
  cuts before, none of about 3,800 now. FAT (USB sticks): a saved file could have its old size. ext4: only modes that
  this phone does not use (`fast_commit`, `data=journal`), and those two are not fully repaired yet.
- **#169:** Files are safer when the power goes, found by three new tests that check files after about 150,000 random
  changes and thousands of simulated power cuts. All of these are bugs of mainline Linux too. F2FS (`/data`): the last
  change of a database could be lost although the app had been told that it was saved; a file could come back longer than
  it was. USB sticks and SD cards with FAT or exFAT: "eject" and `sync` did not tell the drive to write its cache. ext4: a
  crash when a small file was shortened by name, and old data in small files that grew; a drive that uses `fast_commit`
  could refuse to mount after a power cut. Saving is as safe as it should be now, and may take a little longer in the
  cases that did not wait before; not measured on the phone.
- **#168:** 13 more from mainline (tracing, io_uring, ext4, dm-crypt, huge pages). Vibration: the end of one effect
  could cancel the next one if that started at the same moment (found by reading, not reproduced). Small repairs in
  the memory speed, flash LED and NFC drivers. New `fuzz-test`: about 17,400 random programs, chosen by the
  kernel code they reach, on the debug kernel, no error.
- **#167:** 89 more from mainline for older bugs: memory management, io_uring, network, files, block and scheduler.
  Among them: `ftruncate64()` of 32-bit programs no longer refuses sizes above 2 GB, a very large file size limit no
  longer makes every write fail, and moving a task no longer races with its new CPU going offline. One mistake of our own
  is gone: reading `writeback_limit` of zram restarted its search for free blocks on the write-back device.
- **#166:** 126 more from mainline, for older bugs that earlier searches had left out: memory management (19), files
  and `/proc` (29), network (22), BPF, tracing, scheduler and io_uring (35), USB, HID, video and other drivers (21).
  Among them: a listing of `/proc/sys` no longer skips entries while others come and go, an automatically chosen network
  port no longer collides with one in use, and a hidraw device can go away while an app reads it.
- **#165:** A task that had used up its CPU quota and then became a real-time task could stop the whole kernel
  (every build up to #164; Android normally sets no such quota). A listing of a folder in `/proc` no longer leaves entries
  out while others come and go (82 of 320 before, 0 now). 5 small speed-ups from mainline and a faster
  release of shared memory, not measured on the phone. New `cgroup-test`: freezing, limiting, moving and killing apps.
- **#164:** 139 more from mainline. USB-C headphones and sound adapters: workarounds for 60 models and fixes
  for the driver. Mice, keyboards and gamepads: more models, and vibration works on third-party Switch pads. An alarm
  that is due in a moment now stops a suspend before it begins. Listing a folder in `/dev`, `/tmp` or another tmpfs while files
  in it change no longer leaves files out (401 of 6400 before, 0 now).
- **#163:** 8 small speed-ups from mainline. The compressed memory of a closed app is given back in one batch
  instead of page by page, and its counters are kept per CPU. Closing many files at once, waiting on locks and the
  SELinux lookup do less work. What this gains on the phone has not been measured.
- **#162:** 10 changes that Google has in its Android 16 kernel. While one task waits for a function on another
  CPU, the other tasks of its own CPU run (an urgent task had to wait as long, 200 times of 200 in the new `smp-test`).
  Memory cleaning no longer holds up a suspend, and a false suspend report of the USB controller is ignored.
- **#161:** 3 more mainline fixes without the usual mark: a USB sound device with a broken description could
  overflow the kernel stack, the old video control calls passed leftover stack data to drivers, and an unaligned access
  to a PCI I/O port through sysfs is refused. More out-of-memory tests since #160 found no further kernel bug.
- **#160:** 17 mainline fixes that never carried the usual "this is a fix" mark, so earlier searches missed them, and
  faults of our own code found by making the kernel run out of memory on purpose, thousands of times. An app whose
  memory could not be read back from zram got zeros instead of an error; opening a file on `/sdcard` or mounting an
  app with incfs on a full disk could crash the kernel when memory or space ran out. No leak was found in any test set.
- **#159:** one more real fault, which our own newer listing code (#158 and before) had: a program that lists a folder of
  `/sys` or of the process groups while an entry in it is renamed could be given freed memory instead of the name. Found
  by checking every fix we took for an earlier patch it needs; the new test in `sysfs-test` shows it at once on #158.
  18 mainline fixes in all. The others: a remount of an exFAT card keeps its options, large writes to `/sdcard` are no
  longer cut into small ones, `lseek` on a partition no longer waits for a write to it, and the use of swap by shared
  memory is counted correctly.
- **#158:** 71 fixes that Android's own kernel leaves out because they change a structure its modules use, or because they
  repair something Android had taken early. Our earlier searches counted them as present. What you can notice: a program
  that reads the memory map of another could miss parts of it, USB could stay stuck after a cable was pulled (one of
  these faults came with our own #152), and a USB headset could write past its buffer. The last microphone path of the
  audio module keeps the whole sample rate. Ten more mainline fixes: the storage queue is no longer stopped when Android
  sets the I/O scheduler it already has, and mounting an app package no longer waits for its file to be written back.
  Our own fix, which mainline does not have: a file on `/sdcard` could keep old data in memory when the server dropped its
  pages while a write was under way.
  A second file fault on `/sdcard` is gone too: with several programs at work, a file that exists could be shown as deleted.
  Another 41 mainline fixes that carry no mark, so that our earlier searches could not see them: programs that open the USB
  file-transfer channel while the cable is pulled no longer hit a race or use freed memory, a USB device that does not answer can no longer
  stop a processor for five seconds, suspend no longer races with closing a sound stream, and damaged network packets are
  rejected earlier. Four small speedups: less work for the memory cleaner, `epoll` and the storage queue.
  The fixes that need rebuilt modules are listed in `docs/PHONE-TASKS.md`.
- **#157:** Android's numbers for storage and processor use per app were off by up to 2 %, because an app that ended was
  counted twice; reading them is also about ten times faster. Three faults around waking up: a crash when the reason was
  read after its driver was gone, a wake lock whose name was used as a print format, and an old reason that was reported
  again. Apps that stream while they install no longer crash when a read is interrupted. 16 more fixes from mainline that
  earlier searches had missed, among them RCU work that should wait 10 seconds but woke the processor almost at once, and
  a slow loop that clears memory of apps. New `ashmem-test` and `uid-test`.
- **#156:** An app could get back an old memory page of another app when Android moves memory of idle apps from zram to the
  storage and fetches it back; a second fault in the same code could write into a stack that was no longer in use. USB
  tethering: a crash when the cable is pulled while the link sleeps (ECM), and a network adapter that sometimes got no link
  until it was plugged in again. Four more fixes for USB network adapters from mainline. New `zram-test`; `usb-test` also covers
  MIDI and a keyboard.
- **#155:** USB devices the ROM has no modules for. The drivers for Ethernet adapters and for the tethering of another phone
  were modules of a partition this ROM does not have, so they never loaded; they are built in now. USB tethering can use
  RNDIS, which was left out. No other change to the source since #154.
- **#154:** Android's own parts of the kernel, each with a new test in `build/tools`. Installing apps that stream (incfs)
  could lock up for good when files were created and deleted at the same time; reading the state of a network idle timer
  while its rule went away could crash the phone; a request to a system partition could wait forever if the update service died
  at the wrong moment; removing a USB gadget slept with a lock held. adb, accessory mode (Android Auto by cable) and
  USB tethering now have a test on a virtual cable: after the cable was pulled during traffic, tethering could hold back its
  first packets the next time. Binder, which carries every call between apps,
  lost a little memory for good when an app was killed while another one called it. One more mainline fix (disk write errors).
- **#153:** `/sdcard`. A new test (`build/tools/fuse-test`) found real faults in Android's direct path for `Android/data` and
  `Android/obb`: moving a folder onto the one it is in locked that part of the storage until a restart, a rename copied wrong
  flags, and a folder could be created under a name that had just been replaced. Also, on all of `/sdcard`, a file could keep
  an old size after its memory was reclaimed at the wrong moment (mainline has this one too). Plus eight mainline fixes
  without a "Fixes:" line: memory reclaim counters, UFS clock scaling, sound, `fsync`, file name cache and network.
- **#152:** the board temperatures. When the voltage converter of the PMIC needed more than 10 ms, a sensor got the value
  that was read for the sensor before it, and the heat control worked with that; now it waits, or reports an error. Also
  five mainline fixes without a "Fixes:" line, which the earlier searches had not found: a checkpoint of `/data` that
  spins on a file being deleted, USB that stays dead after a stuck transfer, an alarm that kept the phone awake for 2
  seconds, and two checks of firmware data.
- **#151:** alarms while the phone sleeps. The clock chip in the PMIC wakes the phone for them, and since Linux 6.3 its
  driver does not clear an alarm that went off, so the next one can stay silent (5.4 did it right; the fix was posted for
  mainline in 2024 and never merged). Also, when Wi-Fi, modem or sound processor fail to restart three times after a crash,
  they can be started again; before, only a restart of the phone helped.
- **#150:** a graphics buffer with a nonsense length is refused again, as on 5.4 (limit: half the memory). Without the
  limit the kernel took page after page until every app was killed, or restarted.
- **#149:** an interrupt could get lost when it came in just while an earlier one was run again after wake-up or after its
  driver had switched it off for a moment. Such a device then stays silent until its next event.
- **#148:** the phone stays awake while fast charge runs. The temperature watch and the 10 minute limit stood still when
  the phone went to sleep with the screen off, but the charger did not.
- **#147:** the fast charge monitor. When the charger firmware stopped answering for a moment, the driver's order to end
  fast charge could get lost, and 60 W went on without the temperature watch; the order is repeated now until it is
  taken. After a pause at 45 C the phone charges again at normal speed also when fast charge was switched off or the
  battery is near freezing, and a charger that is swapped quickly no longer counts as the verified one.
- **#146:** the battery current limiter lets go again. When the battery voltage dips (heavy load, cold or weak battery),
  the CPU, GPU and modem are held back for a moment. On this kernel they stayed held back until the next restart, because
  the thermal core of 6.18 ends such a limit in another way than the one of 5.4 did. #145 was never released.
- **#145:** the vibration driver sets itself up in the right order: its locks, timers and work queue exist before anything can
  use them. Detaching it and attaching it again crashed the kernel before. A camera flash that is switched off early no
  longer fires afterwards, and what is left of its timer no longer switches off a torch turned on right after the photo.
- **#144:** a cold reset of the secure element (NFC payments) could wait for ever when NFC was switched off at that moment.
  It gives up after 2 seconds now. Everything else is as in #143.
- **#143:** voice wake-up ("Hey Google" through the DSP) was reworked: closing it while an app waited for a detection used
  freed memory, two locks could block each other for good, and loading a sound model through a mixer control never worked.
  Several mixer controls no longer free their data twice or act on the wrong port, and changing the VoIP rate after the
  microphone side was closed no longer crashes.
- **#142:** a sound buffer written at the moment the DSP starts could be left out, and the stream then ran one buffer late
  until it was closed. A loopback stream (hands-free, FM) that fails to open no longer breaks the next one. The proxy
  stream has the right speed with 24 bit.
- **#141:** the end of a compressed track could be missed when the DSP answered at once, and the player then waited for
  good. Settings for the next gapless track no longer reset the track that still plays. A stream that is set up twice
  no longer keeps a buffer that is too small. Low latency streams with 24 bit are opened as 24 bit, and a call recording
  that is prepared twice still has both sides.
- **#140:** a player that waits for the end of a compressed track is woken when the audio DSP restarts or refuses a
  buffer; before, it waited until something else stopped the track. Unused code and tables removed from the audio module.
- **#139:** a review of the audio module. Voice over IP streams had no working copy function; voice wakeup, host
  voice, DisplayPort and equalizer settings no longer leave a lock held, read a buffer that was just replaced, or
  accept values out of range; compressed recording no longer reads past its buffer; WMA buffers are checked before the DSP reads them.
- **#138:** two charging fixes: after a heat pause, fast charge starts again only with an adapter that is still
  verified, and the thermal charge limit is set again when the charger firmware restarts. The battery driver exists
  once now, in `kernel/drivers/power/supply/qcom_battmgr.c`. A flag for killed processes no longer shares its bit with
  Android's shared page tables.
- **#137:** a lock-up and a page leak in the camera and video memory heaps, a wrong memory speed after a CPU comes back
  online, two races in the NFC driver, vibration that could start with the end of the previous effect, and a storage
  control request that got past its permission check.
- **#136:** the partial cache sync that the video codec and the DSP ask for did nothing when a buffer was mapped in
  several pieces.
- **#133 to #135:** a full file below a loop device lost data without an error (bug of #132), volume down works while
  the power key is blocked during a call, fixes in the encryption key, vibration, flash LED, NFC, memory buffer and CPU
  frequency drivers, and almost 10,000 lines of driver code removed that was never built.

Module **#128** (2026-12-26, `build/redwood-128-ksu.zip`) fixes touch and random audio/video skips on #118 and newer
without writing the boot partition. Confirmed on the phone. It does not bring WMA back.

Status of kernel **#118** (2026-12-16), the last one in the Releases: boots with SELinux enforcing. Working and tested on the phone:
- display (60/120 Hz) and touch (Goodix);
- GPU (KGSL), all four cameras and the flash;
- audio: speakers, earpiece, headset, Bluetooth A2DP/SCO;
- video codecs, Widevine L1 (Netflix HD);
- Wi-Fi with firmware-crash recovery, Bluetooth, mobile data on both SIMs;
- 67 W fast charge, fingerprint, IR blaster, haptics, sensors, suspend/resume.

Kernel **#119** (2026-12-26) is #118 with a new audio module. It boots in QEMU and the module loads there; it has
**not run on a phone**. Changes, all in `modules/audio-6.18` (also part of #173):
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
| `kernel/` | Full kernel source of #196 (6.18.71). The embedded modules are in `kernel/kernel/module/redwood/` |
| `patches/6.18.71/` | Everything we have on top of Google's `android17-6.18-lts` commit in `BASE`, as one patch. `BASE` + patch + the embedded modules = `kernel/` |
| `patches/` | History up to #118: our 186 commits on top of ACK `android17-6.18` @ `0aa604df2bd0` (`patches/BASE`, 6.18.39), as `git format-patch` files |
| `modules/` | Out-of-tree vendor module sources as built (camera, audio, video, display, GPU, data/IPA, FastRPC, secure, thermal, touch FTS, fingerprint, ...). CPU/DDR scaling, haptics and battery limits are built into the kernel and live only in `kernel/`. `modules/SOURCES.txt` = tree, commit, branch, upstream |
| `build/` | Build scripts (`build-image.sh` builds #173 in one step, `build-platform-dlkm.sh` the audio module inside it, `build-119.sh` swaps the audio module in the released #118 image, `build-old.sh <no>` shows how #110 to #118 were built), kernel config, the embedded-module patch, boot image packer, install-zip maker, flashing helpers, the battery/fast-charge module source, ROM-side patches |
| `build/embedded-ko/` | The exact module binaries inside #119 (SHA256SUMS inside; #118 differs only in `redwood_platform_dlkm.ko`, #110-#117 also in `redwood_goodix_berlin_core.ko`) |
| `test-kit/` | Tester guide (`README-TEST.md`: switching between 6.18 and 5.4 without touching data, emergency steps, checklist) and log collectors. The full kit (ROM, kernels, logs tools) is shared as a folder outside GitHub; its layout is in the guide |
| folder `rom-6.18/` | ROM side of the port (vendor module sets, loader scripts, init, SELinux, device-tree patches), only the 6.18 parts |
| `docs/PHONE-TASKS.md` | What is left to do with the phone on USB: checks of the new image and the risky fixes, as a work order for Claude Code |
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

`build/build-image.sh <KernelSU-Next v3.4.2 checkout> <out dir> 173` builds the Image with clang/LLD 23.1.5 and checks
that the embedded modules match it. `build/tools/pack-boot.py` puts it into an existing boot image. Details, and how the
older builds were made: `build/BUILD.md`.

## Testing a new image

Needs a PC with fastboot, and KernelSU's #128 module disabled first (it would replace the touch driver with an older
build; newer images have the same fixes built in). Start it from RAM; nothing on the phone is written:

`build/tools/ram-boot.sh <boot image> <sha256>` checks phone and image, saves the installed boot image and the logs,
and then runs `fastboot boot`. It refuses #130 to #180, which do not start Android.

If it does not start, hold the power button: the phone comes back with the installed kernel. Flash it only after a few
days of normal use from RAM boots. `docs/PHONE-TASKS.md` has the full list of checks for the phone.

| Checked in QEMU | Not checked: needs the phone |
|---|---|
| Boots; KernelSU 33355 starts | Boots on SM7325, decrypts `/data` |
| All 65 vendor modules pass the symbol check; 62 load, as on #118 (the other 3 need Qualcomm's TrustZone) | Display, GPU, cameras, modem, Wi-Fi, Bluetooth, sensors |
| Touch driver: 19 simulated cases, ghosts, resets and suspend included | Touch on the real panel |
| F2FS: 6 boots under load, 3 of them ended by a simulated kernel crash: no damaged file, fsck clean (#130: 31 boots, and #118 mounts the disk afterwards) | Real power loss |
| Memory: 40 seconds of heavy swapping, compaction, huge pages and memory groups that come and go, with every page checked, no error | Hours of normal use |
| TCP over IPv4 and IPv6 with every byte checked, userfaultfd (Android's garbage collector uses it), `/proc`, no error | Wi-Fi and mobile data, VPN, Wi-Fi calling |
| Files: `build/tools/file-test` shows four bugs of #132 fixed (pages leaked by direct I/O, writes lost on a full loop device, lost inotify events, an endless loop when guard pages are set); holes and racing reads, no error | App installs and updates, backups |
| End of a compressed track with a fake sound device: `build/tools/compr-test` hangs in #140 and not since #141 | The same with the real DSP |
| The clock and its alarm, the PMIC temperature alarm, vibration, NFC, flash LED, power and volume keys and battery limiter with fake chips (`build/tools/periph-test`): alarms one after the other (#150 loses them after the first), slow temperature readings (#151 mixes up the sensors), effects, streamed waveforms with every byte checked, NFC packets, secure element reset, torch and flash, drivers detached and attached again | The real clock chip, motor, NFC payments, camera flash |
| Memory speed votes: `build/tools/dcvs-test` shows the wrong speed after CPU hotplug in #134 and not since #137 | Memory speed and battery use under real load |
| `/dev/msm_wma` and `/dev/msm_wmapro` exist; the audio module loads | All sound: the audio changes of #139 to #143 were only compiled and loaded, there is no DSP in QEMU |
| Interrupts that arrive while a driver switches the line off and on, or while the phone suspends, and waking up by an alarm (`build/tools/irq-test`): #148 loses about 250 of 100,000, #149 none | The interrupts of the real chips after a long sleep |
| Encryption below `/data` against openssl, and the guard of the F2FS superblocks (`build/tools/dmkey-test`) | The same with the crypto engine of the UFS controller |
| Graphics and TrustZone buffers through `/dev/ion` (`build/tools/ion-test`): zeroed, right size, no leaks, wrong arguments | Caches |
| Protected video buffers and SMMU page tables (`build/tools/secure-test`), with a module that plays the firmware: owner of every page, no kernel access, nothing kept, failing firmware calls | The real TrustZone and the video hardware |
| Crash and restart of a remote processor (`build/tools/subsys-test`), with restarts that fail and users that die: #150 stays off for good, #151 starts again | Wi-Fi, modem and DSP crashes with the real firmware |
| Battery and fast charge driver with a fake charger firmware (`build/tools/batt-test`): readings, heat, cold, swapped chargers, limits, lost answers, firmware restart, driver removed while in use | Battery module on the phone: real charging, cut-off and restart by temperature, suspend and battery life |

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
| Awinic AW882xx amplifier and haptic drivers | Awinic (via the vendor kernels) | `modules/audio-6.18`, `kernel/drivers/input/misc/awinic-hv` |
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
