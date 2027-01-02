# Building the kernel

## #130 and newer: one step

`build-image.sh <KernelSU-Next checkout> <empty out dir> [build no] [dir with the ROM's .ko files]`

- Tools in PATH: clang/LLD **23.1.5** (another version changes the module CRCs), rustc **1.96.0**, bindgen **0.72.1**.
- KernelSU-Next: a full clone at tag `v3.5.0` with `ksu-redwood.patch` applied; its version number (33808) is counted from the git history.
  Its manager app and `ksud` must be 3.5.0 too: `ksud` skips modules when its interface number differs from the kernel's (7, was 5).
- `OLDNAME=1` builds the same kernel under the name `6.18.39-4k-g0ad52ee4b5df`, for ROMs up to 1798570922 (20261229).
  Apply `ksu-redwood.patch` there first, uncommitted: without it a powered-off phone restarts for ever on the charger.
- Config: `config-6.18-redwood`. Source: `../kernel/`, with every embedded module in `../kernel/kernel/module/redwood/`.
  To embed another one, put the file there under the ROM's name and add a line to `kernel/module/redwood_modules.h`.
- The release text (`uname -r`) is `6.18.71-ravarage` since #196: the version in `../kernel/Makefile` plus
  `CONFIG_LOCALVERSION`. The ROM's loader compares it with `modules-alt/KERNEL_RELEASE`, so both change together (and
  that folder's `SHA256SUMS`). ROMs up to 1798570922 want `6.18.39-4k-g0ad52ee4b5df`: do not start #196 or newer on them.
  Modules built under the old name still load: with symbol CRCs the kernel does not compare the version.

The vendor modules are not rebuilt. They load as long as the CRC of every symbol they use is unchanged:
`tools/check-modules.py <out>/Module.symvers <all 65 .ko files the phone loads>` must say `0 would be refused`. With the
ROM's files (folder `rom-6.18/`) in a directory given as the last argument, `build-image.sh` does this check itself;
without it, it checks the embedded modules only. After an update from upstream this
check fails when a struct that modules can reach has changed; compare the types with `KBUILD_SYMTYPES=1`.

Built from `../kernel` itself: `goodix_berlin_core.ko` and `goodix_berlin_spi.ko` (`drivers/input/touchscreen/`) and
`qcom_battmgr.ko` (`drivers/power/supply/`). After a change to one of them, copy it from the out dir to
`kernel/module/redwood/` with `llvm-objcopy --strip-debug` and build the Image again.

The audio module `platform_dlkm.ko` comes from `../modules/audio-6.18`: `build-platform-dlkm.sh <out dir> <dir with the
ROM's .ko files>`, copy the result to `kernel/module/redwood/`, build the Image again. Only the files listed under
`platform_dlkm-y` in `modules/audio-6.18/Kbuild` go into it; the other audio modules are the ROM's.

Boot image: `tools/pack-boot.py <boot image with the right ramdisk and DTB> <Image> <out.img>` changes the kernel only.
Given the #118 kernel it reproduces the released #118 image exactly. `../kernel`'s own redwood `.dtb` is only the bring-up
one; the full device tree is in the boot image.

`tools/f2fs-test/` runs the F2FS crash test (needs f2fs-tools), `tools/mm-test/` the memory stress test, `tools/ashmem-test/` ashmem while memory is taken back, `tools/uid-test/` the statistics of each app, `tools/zram-test/` zram with a backing disk and
`tools/core-test/` network, userfaultfd and `/proc` checks and `tools/file-test/` hole punching, direct I/O, loop device,
inotify and guard page checks, `tools/dcvs-test/` the memory speed votes, `tools/compr-test/` the end of a compressed
stream with a fake sound device, `tools/batt-test/` battery readings and fast charge (heat, cold, unplugging, limits, lost
answers) with a fake charger firmware, and `tools/periph-test/` vibration, NFC, flash LED, the power key and the battery limiter with fake chips,
and `tools/irq-test/` edge interrupts that must not get lost, `tools/dmkey-test/` the encryption below `/data`,
`tools/ion-test/` the graphics buffers, `tools/secure-test/` the buffers and page tables of protected video, `tools/subsys-test/` crashes of a remote processor,
`tools/fuse-test/` everything that `/sdcard` does with FUSE and FUSE-BPF, `tools/incfs-test/` app installs that stream, `tools/dmuser-test/` the system partitions during an update, `tools/nf-test/` data limits, radio messages and counters per app, `tools/sysfs-test/` all of `/proc` and `/sys` while devices come and go, `tools/usb-test/` adb, accessory mode and tethering (four kinds), serial port, storage, MIDI and keyboard on a virtual cable, `tools/binder-test/` binder calls between processes that are killed or frozen, all in QEMU. `run.sh ... <Image> fuzz <seed>` of
`periph-test`, `dcvs-test`, `batt-test` and `ion-test` throws random values at the same drivers from several processes;
use it with the debug kernel below. Given
another Image as the last argument all but the first also run on an older kernel to compare.

The same tests on a kernel that checks every memory access and every lock (KASAN, lockdep, about four times slower): merge
`debug.config` into the config of a finished build with `scripts/kconfig/merge_config.sh -m`, run `make olddefconfig` and
`make Image modules_prepare` in a second output directory, copy `vmlinux.symvers` there to `Module.symvers`, and give that
directory to the tests. `f2fs-test` also needs its `virtio_pci` and `virtio_blk` modules.

`tools/fs-damage-test/` changes random bytes of a small disk image (`FS=f2fs`, `exfat`, `vfat`, `ext4`, `erofs`), mounts and uses it, about once a second. The kernel
may refuse the image but must not crash or hang; `seed` and `rounds` repeat a round.

`tools/fs-data-test/` changes files at random (writes, truncates, holes, mappings, direct I/O, copies, mounts) and compares them
with a copy in memory: `FS=ext4`, `f2fs`, `exfat` or `vfat`, `OPTS=` mount options, `MKFS=` format options, `ENC=1` encrypted files.
`FS=tmpfs` tests memory files that are swapped out to zram. `CLEAN=1` trims, cleans and defragments meanwhile, and with
`OPTS=discard` blocks that were given back turn to zeros.

`tools/fs-power-test/` cuts the power of a disk while files are written and synced, a few times a second, and checks that every
synced file is still there and right after the next mount. Same `FS=`, `OPTS=` and `MKFS=`; `ENC=1` encrypts the files, `FULL=1`
keeps the disk nearly full, `UNDO=1` turns the checkpoints of F2FS off and on, as Android does at the first start after an update.
`USERS=4` lets four processes write at once, `CHURN=1` reuses metadata blocks all the time, `CLEAN=1` is as above. `SLOW=1`
answers some writes late and out of order, as a real disk does: a missing wait for a write shows only with it. `SYNCER=1` has
somebody else sync the same files all the time. `FSCK=16` gives 16 of the disks to the fsck of the computer; use it for F2FS and
ext4, as FAT and exFAT have no journal and always leave something for it.

`tools/fs-race-test/` syncs one file from two tasks and looks whether each block was safe when `fdatasync()` returned. `HOW=1` to `8` takes
`fsync()`, `syncfs()`, `msync()`, `O_DSYNC` or direct writes, `ALONE=1` leaves out the second task.
`tools/fs-size-test/` makes a synced write behind the size on disk while writeback changes that size, and cuts the power.
`tools/fs-quota-test/` compares the space that F2FS has counted for a user with the files after a power cut; `REMOUNT=1` remounts meanwhile.
`tools/fs-cost-test/` counts the flushes and writes of each way to save a file, to compare two images. #171 to #173 need as many as #118.
`tools/fs-stall-test/` lets eleven tasks save, clean, sync and fill a small disk at once and reports what does not come back within `LIMIT=25` seconds,
with the states of all tasks. `ENC=1` encrypts the folder. `HOG=8` leaves only about 8 MB of memory. A debug kernel needs `LIMIT=900`: F2FS
queues for the cleaner once for every block, and `sync()` has many. It took up to 191 s there, and more than 900 s once with `mode=lfs`, while all
the others went on. On the release build `sync()` takes up to 20 s on such a disk, in #118 and #168 as well.

`tools/fs-tree-test/` makes, links, renames, swaps and deletes files and folders, also in folders that ignore case and are
encrypted, and compares the names, link counts and attributes with a list; `CUT=1` looks at them after power cuts. What
the last four share is in `tools/fs-lib.h` and `tools/fs-lib.sh`.

`tools/erofs-test/` reads compressed EROFS images behind dm-verity, as `/system` is, from several processes with little memory
and compares every byte. `MKFS=` gives the options of mkfs.erofs; with `DAMAGE=1` a read of a damaged block must fail.

`tools/fuzz-test/` fuzzes the system calls with syzkaller: `build.sh <work dir>` fetches and builds it (needs Go and an
arm64 gcc), `run.sh` boots the debug kernel with KCOV added (`CONFIG_KCOV`, `KCOV_INSTRUMENT_ALL`,
`KCOV_ENABLE_COMPARISONS`) and keeps the programs that reached new code. `DISK=f2fs` or `ext4` lets them work on
such a file system.

Mainline fixes: #173 has 804, each listed with its mainline hash in the commit that adds it. Take a fix only if the
commit in its `Fixes:` line is in this tree, look for later fixes or a revert of it in mainline, and run
`check-modules.py` afterwards. Drivers that the phone loads as modules (display, GPU, sound, i2c/spi, touch, Bluetooth) do
not change with the Image.

# Older builds

## #110

Requirements: Linux x86-64 host, clang/LLD **23.1.5** (other versions change the config text and the module CRCs),
`make`, `python3`, bindgen **0.72.1** (only for the Rust config check), AOSP `mkbootimg`/`unpack_bootimg`.
`tools/toolchain-clang-23.1.5/env.sh` shows how the original build put that clang first in PATH.

1. Kernel tree: use `../kernel/` as is, or check out ACK `android17-6.18` at `$(cat ../patches/BASE)` and
   `git am ../patches/*.patch`.
2. Out-of-tree build dir: `mkdir out && cp config-6.18.39-redwood out/.config`.
3. Build modules you change against that dir, e.g. KGSL from `../modules/gfx-16.0`:
   `make ARCH=arm64 LLVM=1 -C ../kernel O=$PWD/out M=$PWD/../modules/gfx-16.0 KGSL_REDWOOD=1 modules`
   (each `tools/build-*-6.18.sh` holds the exact flags used for its tree).
4. Embedded modules: copy the `.ko` files to `kernel/kernel/module/` under the names in `embedded-ko/` (or use
   `embedded-ko/` as is), apply `embed-daily.patch`; `build-old.sh 110` does this, builds the Image with
   `make ARCH=arm64 LLVM=1 LOCALVERSION="" KBUILD_BUILD_VERSION=110 Image`, checks that every blob is inside, and
   restores the tree. Paths in the script are the original machine's; adjust them.
5. Check: `include/config/kernel.release` must be `6.18.39-4k-g0ad52ee4b5df`.
6. Boot image: `tools/switch-zip/make.sh <signed-dir> Image <template boot-6.18 image> <out> 1797095764 <tag>` (uses the
   current DerpFest boot image as the template: header v2 cmdline, ramdisk, DTB). For a RAM-only test boot,
   `pack.py Image boot.img --dtb=<dtb>` and `fastboot boot boot.img`.
7. Before any boot: unpack the new image and compare header, ramdisk, DTB and recovery DTBO with the known-good
   image of the same kind; only the kernel may differ.

Flashing helper: `tools/flash-boot-a.sh <img> <sha256 now in boot_a>` (set `ADB_SERIAL`): writes boot_a only,
reboots, reads the partition back and compares.

## #119: one module swapped in the released image

`build-119.sh <boot-6.18-20261216b.img> <rom-6.18 branch: vendor/etc/redwood_618/modules-alt> <out dir>` rebuilds only
`platform_dlkm.ko` and replaces it inside the released #118 image, so everything else (KernelSU included) stays as
tested. Symbol CRCs come from the modules that already load on this kernel (`tools/symvers-from-ko.py`). Rebuilding the
unchanged #118 source this way gives the same `.text` and `__versions` as the #118 module.

`tools/ksu-zip/make.sh <new boot.img> <no> <boot.img it replaces> <no> <out.zip>` packs a boot image as a zip for
the KernelSU manager (Modules > Install, or its AnyKernel3 option). It checks phone, ROM build and the installed image,
writes the running slot's boot, reads it back, and restores the old image if that fails. It cannot undo a kernel that
does not start: that needs fastboot from a second device.

`tools/ksu-zip/make-patch.sh` packs only the audio module: on the phone, `bootpatch` finds the old module inside whatever
6.18.39 build is installed, swaps it, and recomputes the boot id. It stops if the audio or q6 module is a different one,
and saves the installed kernel to Download first. Use this for builds newer than #118.

## #128: touch and playback fixes as a KernelSU module

`build/redwood-128-ksu.zip` (`tools/ksu-128/make.sh`) does not write boot. After boot it unloads the running Goodix driver
and loads one built from #118 plus `patches/proposed-goodix-berlin-stuck-touch-and-deadlock.patch`; on failure it loads
the embedded driver again and disables itself. It also sets `audio.offload.disable=1`, which avoids the compressed offload
path with the wrong position. The WMA devices need the audio module in the image (`make-patch.sh` zip above): audio loads
at `post-fs`, before KernelSU modules. `tools/touch-test/rwtest.c` is the simulated GT9916 (QEMU virt, a device tree node
with compatible `"goodix,gt9916", "rwtest,chip"`).
