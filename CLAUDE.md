# Notes for Claude Code

Linux 6.18 for Xiaomi redwood (SM7325). Layout and status: `README.md`. How to build: `build/BUILD.md`.

- Open work that needs the phone on USB: `docs/PHONE-TASKS.md` (`build/tools/ram-boot.sh`, `build/tools/phone-check.sh`). Read its rules before any `adb` or `fastboot` command.
- Never write a partition without the owner's yes for that image. Test with `fastboot boot`.
- The vendor modules are prebuilt: `uname -r` must equal the ROM's `modules-alt/KERNEL_RELEASE` (`6.18.71-ravarage` since #196) and
  `build/tools/check-modules.py` must print `0 would be refused`. Do not change structs that modules can see.
  Parameter names of exported functions count too: a rename changes the symbol CRC.
- Tests without a phone, in QEMU: `build/tools/{touch-test,f2fs-test,mm-test,core-test,file-test,dcvs-test,compr-test,periph-test,batt-test,irq-test,dmkey-test,ion-test,secure-test,subsys-test,fuse-test,incfs-test,dmuser-test,nf-test,sysfs-test,usb-test,binder-test,zram-test,ashmem-test,uid-test,smp-test,alarm-test,usbaudio-test,hid-test,cgroup-test}`.
  `build/tools/fs-damage-test` mounts damaged disk images. `build/tools/fs-data-test` checks that files hold what was written to them. `build/tools/fs-power-test` checks them after power cuts. `build/tools/fs-race-test` syncs one file from two tasks. `build/tools/fs-stall-test` looks for anything that gets stuck when the disk is nearly full. `build/tools/fs-size-test` makes files longer with synced writes and cuts the power. `build/tools/fs-cost-test` counts what saving a file costs. `build/tools/fs-quota-test` checks the space that F2FS counts for each user after power cuts. `build/tools/fs-tree-test` checks names, links and renames. `build/tools/erofs-test` compares what is read from EROFS behind dm-verity. `build/tools/fuzz-test` fuzzes the system calls of a debug kernel with syzkaller (`build.sh`, then `run.sh`).
- A mainline fix goes in only if the commit in its `Fixes:` line is in this tree and no later commit takes it back.
