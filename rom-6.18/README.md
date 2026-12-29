# ROM side of the 6.18 port (vendor files, init, SELinux)

The 6.18 kernel needs some files and rules inside the ROM. This folder has only those 6.18 parts, exactly as they
ship in the DerpFest 20261212 build (`1797095764`). No other DerpFest files are here. Everything is opt-in:
it runs only when the kernel command line has `androidboot.redwood_618=1`, which the 6.18 boot image sets. On the
5.4 kernel none of it runs, so the same ROM boots both kernels.

## Layout

| Path | Installed as | What |
|---|---|---|
| `vendor/etc/redwood_618/modules-alt/` | `/vendor/etc/redwood_618/modules-alt/` | module set for the current kernel (`KERNEL_RELEASE` = `6.18.39-4k-g0ad52ee4b5df`): display, GPU, audio, camera, video, data (rmnet/IPA), touch, fingerprint, charger, QTEE/QSEECom, thermal, ... plus the load scripts `load-display.sh`, `load-sde.sh`, `load-gpu.sh`, `load-standalone.sh` and `SHA256SUMS` |
| `vendor/etc/redwood_618/modules/` | `/vendor/etc/redwood_618/modules/` | the older set for 6.18.32 test kernels (same layout); the loader picks the set whose `KERNEL_RELEASE` matches `uname -r` |
| `vendor/bin/redwood_618_load.sh` | `/vendor/bin/` | main loader: checks the command line, picks the set, verifies `SHA256SUMS`, starts the ADSP, CDSP and modem, then loads the modules in order |
| `vendor/bin/redwood_618_wlan.sh` | `/vendor/bin/` | binds the built-in ath11k Wi-Fi driver with the factory MAC once `vendor.nv_mac` has written it |
| `vendor/bin/redwood_618_datako.sh` | `/vendor/bin/` | loads `rmnet_shs`/`rmnet_offload` when netmgrd asks for them (netmgrd looks in `/vendor/lib/modules`, which this ROM does not have) |
| `vendor/etc/powerhint-6.18.json` | `/vendor/etc/` | power HAL profile for 6.18 (CPU policy paths and boosts differ from 5.4) |
| `product/etc/init/init.redwood_618.rc` | `/product/etc/init/` | BPF kernel-version override only on 5.4, Codec2 in ION mode on 6.18, netmgrd module triggers |
| `sepolicy/redwood_618.te` | device `sepolicy/vendor/` | SELinux rules for the loader and helpers (works with SELinux enforcing) |
| `sepolicy/contexts-6.18-lines.txt` | from `file_contexts`, `genfs_contexts`, `property_contexts` | the 6.18 labels, for reference |
| `device-patches/0001-0017` | `device/xiaomi/redwood` | the device-tree commits with "6.18" in the subject, in order (`git am`) |
| `device-patches/0018-...` | `device/xiaomi/redwood` | 6.18 edits that were in the 20261212 build but not yet committed (`git apply`) |

The init triggers that start the loader live in `init.target.rc` (vendor). They're in the patches:
- `on post-fs && property:ro.boot.redwood_618=1`: run `redwood_618_load.sh` (blocking; the chain takes about 35 s and
  must finish before SurfaceFlinger, the media HALs, Bluetooth and keystore start), then run `init.qti.media.sh` again;
- `on early-init`: USB controller `a600000.usb`, power HAL config `powerhint-6.18.json`, the linear GLES gralloc
  selector;
- `on property:init.svc.vendor.nv_mac=stopped`: `redwood_618_wlan.sh`.

## How the pieces fit with the kernel

The 6.18 Image links the most important modules in (see `../build/embedded-ko/`). When the loader inserts a module
from the vendor set, the kernel loads its own embedded copy instead (`redwood: loading embedded module ... instead
of /vendor/etc/redwood_618/...` in dmesg). The vendor set still has to be there, with the right `KERNEL_RELEASE` and
`SHA256SUMS`, because the loader checks both first. **If you change a module, update `SHA256SUMS`:** on a mismatch
the loader loads nothing, and 6.18 boots to a black screen.

## Adding 6.18 support to another redwood ROM

1. In that ROM's `device/xiaomi/redwood`: `git am device-patches/00{01..17}*.patch`, then
   `git apply device-patches/0018-*.patch`. They're made against DerpFest's tree, so expect to fix conflicts in
   `device.mk`, `init.target.rc` and sepolicy by hand. What matters: the files above get installed at the paths
   shown, and the triggers and SELinux rules are there.
2. Copy `vendor/etc/redwood_618/` to the device tree's `redwood_618/` (the patches install both sets from there with `PRODUCT_COPY_FILES`; the `.ko`
   files are binary, so they aren't in the patch text).
3. Build the ROM. Then the 6.18 boot image has to be made from that ROM's own `boot.img` (its ramdisk), with
   `../build/tools/switch-zip/make.sh`. A boot image made for DerpFest won't work on another ROM.
4. Check on the phone: `dmesg | grep redwood-618`, SELinux denials (`dmesg | grep avc`), display, Wi-Fi, data,
   audio, camera.
