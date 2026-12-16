🛡 **SUSFS for Linux 6.18 (root hiding)**

📦 `redwood_susfs-v2.3.0-6.18.39-r1.zip`
Download: https://drive.google.com/drive/folders/17ycuVoEeZASnG2TDtv2N6J6BGyD8sOk4?usp=sharing (folder `5-modules`)

**What it does**
SUSFS hides KernelSU from apps that look for root, such as banking apps, some games and root detectors. The 6.18 kernel doesn't have SUSFS built in, so this module loads it at boot. It includes:
• the SUSFS v2.3.0 kernel module, built for this exact 6.18 kernel
• the `susfs` tool, which applies the hiding after boot: root folders (`/data/adb`, modules, ksud), root mounts for non-root apps, and the su context in kernel logs

**Install**
1. Be on 6.18 #118 with the KernelSU-Next manager working (see the root post).
2. Manager → Modules → Install → choose the zip.
3. Reboot.

**Check that it works**
In a root shell (Termux with `su`, or `adb shell su`):
```
ls -d /sys/module/susfs_guard_lkm
cat /data/adb/modules/redwood_susfs/last_load.log
```
You should see `loaded, resolved 106/106 symbols`.

**Good to know**
• On **5.4 it does nothing**: Vajra 5.4 has SUSFS built in. You can keep the module installed and switch kernels freely.
• Use **only one** SUSFS module. On 6.18, disable `susfs4ksu` or any other SUSFS loader.
• For Play Integrity you still need your usual setup (Tricky Store and a keybox, etc.). SUSFS only hides root.
• A few checks can't be hidden by any module: detectors can still spot KernelSU's own SELinux context.
• If boot hangs after installing, press **Volume down** several times during boot to start KernelSU in safe mode, then remove the module.

Report problems with the bug template and attach `last_load.log`.
