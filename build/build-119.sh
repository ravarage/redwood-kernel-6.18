#!/bin/bash
# build-119.sh <released boot-6.18-20261216b.img (#118)> <dir with the ROM's redwood_618/modules-alt/*.ko> <empty out dir>
# #119 = #118 with a new platform_dlkm.ko (audio). The module is swapped inside the released image, so the rest of the
# kernel (KernelSU included, whose source is not in this repo) is byte for byte #118.
# Needs clang/LLD 23.1.5, rustc 1.96.0, bindgen 0.72.1 in PATH, and a kernel/drivers/kernelsu/Kconfig (a stub that
# defines KSU, KSU_DEBUG, KSU_DISABLE_MANAGER and KSU_DISABLE_POLICY is enough: only modules_prepare runs).
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); R=$(dirname "$H"); BOOT=$(realpath "$1"); ALT=$(realpath "$2"); mkdir -p "$3"; OUT=$(realpath "$3")
BASE=d464136eb                                   # last commit that has #118's platform_dlkm.ko
git -C "$R" show "$BASE:build/embedded-ko/redwood_platform_dlkm.ko" > "$OUT/platform-118.ko"
SIZE=$(stat -c %s "$OUT/platform-118.ko")
K=(make -C "$R/kernel" ARCH=arm64 LLVM=1 LOCALVERSION= O="$OUT/kernel" -j"$(nproc)")

mkdir -p "$OUT/kernel"; cp "$H/config-6.18.39-redwood" "$OUT/kernel/.config"
"${K[@]}" olddefconfig modules_prepare > "$OUT/prepare.log" 2>&1
[ "$(cat "$OUT/kernel/include/config/kernel.release")" = 6.18.39-4k-g0ad52ee4b5df ]
python3 "$H/tools/symvers-from-ko.py" "$OUT/kernel/Module.symvers" "$H/embedded-ko/redwood_q6_dlkm.ko" \
	"$H"/embedded-ko/redwood_{battmgr,btpower,camera,frpc_adsprpc,fts,gsim,ipam,msm_vidc,q6_dlkm,qcedev_mod_dlkm,shmbridge,smcinvoke}.ko \
	"$OUT/platform-118.ko" "$ALT"/*.ko

rm -rf "$OUT/audio-6.18"; cp -r "$R/modules/audio-6.18" "$OUT/"
"${K[@]}" M="$OUT/audio-6.18" AUDIO_ROOT="$OUT/audio-6.18" CONFIG_SND_SOC_LAHAINA=m platform_dlkm.ko > "$OUT/platform.log" 2>&1

# no debug info, no local data symbols (function names stay, for stack traces), padded to the old module's size
llvm-nm "$OUT/audio-6.18/platform_dlkm.ko" | awk '$2=="t" && $3!~/^(\$|\.L|__pfx)/{print $3}' | sort -u > "$OUT/keep.txt"
llvm-objcopy -g "$OUT/audio-6.18/platform_dlkm.ko" "$OUT/platform-119.ko"
llvm-objcopy --remove-section=.llvm_addrsig --remove-section=.comment --discard-all --keep-symbols="$OUT/keep.txt" "$OUT/platform-119.ko"
[ "$(stat -c %s "$OUT/platform-119.ko")" -le "$SIZE" ]; truncate -s "$SIZE" "$OUT/platform-119.ko"

python3 "$H/tools/swap-embedded-ko.py" "$BOOT" "$OUT/platform-118.ko" "$OUT/platform-119.ko" 118 119 "$OUT/boot-6.18-119.img"
sha256sum "$OUT/platform-119.ko"
