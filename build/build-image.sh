#!/bin/bash
# build-image.sh <KernelSU-Next checkout> <empty out dir> [build no] [dir with the ROM's .ko files]: build the Image from ../kernel in one step.
# Needs clang/LLD 23.1.5, rustc 1.96.0 and bindgen 0.72.1 in PATH. The ROM's loader wants the release text
# 6.18.39-4k-g0ad52ee4b5df whatever the real stable version is, so KERNELVERSION is fixed here; the real one is
# in ../kernel/Makefile. All embedded modules come from kernel/kernel/module/redwood/ (list: redwood_modules.h).
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); R=$(dirname "$H"); KSU=$(realpath "$1"); mkdir -p "$2"; OUT=$(realpath "$2"); NO=${3:-1}
[ -f "$KSU/kernel/Kconfig" ] || { echo "$KSU: no KernelSU-Next kernel source"; exit 1; }
[ "$(git -C "$KSU" rev-parse --is-shallow-repository)" = false ] || { echo "$KSU: shallow clone, the KernelSU version would be wrong"; exit 1; }
ln -sfn "$KSU/kernel" "$R/kernel/drivers/kernelsu"
K=(make -C "$R/kernel" O="$OUT" ARCH=arm64 LLVM=1 KERNELVERSION=6.18.39 LOCALVERSION= KBUILD_BUILD_VERSION="$NO" -j"$(nproc)")
cp "$H/config-6.18-redwood" "$OUT/.config"
"${K[@]}" olddefconfig > "$OUT/config.log" 2>&1
[ "$("${K[@]}" -s kernelrelease)" = 6.18.39-4k-g0ad52ee4b5df ]
"${K[@]}" Image modules > "$OUT/build.log" 2>&1 || { grep -n "error:\|\*\*\*" "$OUT/build.log" | head; exit 1; }
# modules that no longer match the kernel would be refused at boot: check the embedded ones, and all if the ROM's are given
E=$R/kernel/kernel/module/redwood
if [ -n "${4:-}" ]; then python3 "$H/tools/check-modules.py" "$OUT/Module.symvers" "$4"/*.ko "$E"/*.ko
else python3 "$H/tools/check-modules.py" --partial "$OUT/Module.symvers" "$E"/*.ko; fi
sha256sum "$OUT/arch/arm64/boot/Image"
