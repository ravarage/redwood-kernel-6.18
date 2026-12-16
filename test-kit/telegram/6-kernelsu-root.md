🔓 **Root on Linux 6.18 (KernelSU-Next)**

Kernel #118 has **KernelSU-Next built in**, so you don't need to patch an image or flash anything else for root.

**Get root**
1. Switch to 6.18 (see the 📌 pinned guide).
2. Install the **KernelSU-Next manager v3.4.2** (kernel version 33355) from the official KernelSU-Next GitHub releases:
https://github.com/KernelSU-Next/KernelSU-Next/releases
3. Open the manager. It should say **Working** with version 33355.
4. Grant root to apps from the Superuser tab.

**Modules**
• Ordinary KernelSU / Magisk-style modules (systemless hosts, call recorder, app patches, etc.) work the same as on 5.4.
• Modules that ship their own kernel module (`.ko`), such as some SUSFS loaders and kernel tweakers, are built for one exact kernel. A module built for 5.4 or another kernel **won't load** on 6.18, and it can cause problems at boot.
• Don't use kernel-tuning modules made for 5.4 (CPU, GPU, I/O or thermal tweaks). The 6.18 ROM already sets its own values.

**Switching 6.18 ↔ 5.4**
Both kernels have KernelSU-Next, so the manager, your modules and the root permissions you granted stay. A module that only works on one kernel should check `uname -r` and skip the other.

**If a module causes a bootloop**
Hold **Volume down** several times during boot. KernelSU-Next starts in safe mode with modules off, so you can remove the bad module in the manager. If that doesn't help, flash `boot-5.4-20261216b.img` from fastboot (see the pinned guide, step 3).

**Report root problems** with the bug template, and include the manager screenshot and your module list.
