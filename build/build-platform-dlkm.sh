#!/bin/bash
# build-platform-dlkm.sh <empty out dir> <dir with the ROM's .ko files>: build the audio module platform_dlkm.ko from
# ../modules/audio-6.18 for the kernel in ../kernel. The result is <out dir>/platform_dlkm.ko; copy it to
# ../kernel/kernel/module/redwood/ and build the Image again. Tools as for build-image.sh; run that one first, it sets
# the drivers/kernelsu link. Symbol CRCs come from the modules that the phone already loads.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); R=$(dirname "$H"); mkdir -p "$1"; OUT=$(realpath "$1"); ROM=$(realpath "$2")
[ -z "$(ls -A "$OUT")" ] || { echo "$OUT is not empty" >&2; exit 1; }
E=$R/kernel/kernel/module/redwood; A=$OUT/audio-6.18
K=(make -C "$R/kernel" O="$OUT/kernel" ARCH=arm64 LLVM=1 KERNELVERSION=6.18.39 LOCALVERSION= -j"$(nproc)")
mkdir -p "$OUT/kernel"; cp "$H/config-6.18-redwood" "$OUT/kernel/.config"
"${K[@]}" olddefconfig modules_prepare > "$OUT/prepare.log" 2>&1
[ "$(cat "$OUT/kernel/include/config/kernel.release")" = 6.18.39-4k-g0ad52ee4b5df ]
python3 "$H/tools/symvers-from-ko.py" "$OUT/kernel/Module.symvers" "$E/q6_dlkm.ko" "$E"/*.ko "$ROM"/*.ko

rm -rf "$A"; cp -r "$R/modules/audio-6.18" "$A"
"${K[@]}" M="$A" AUDIO_ROOT="$A" CONFIG_SND_SOC_LAHAINA=m platform_dlkm.ko > "$OUT/platform.log" 2>&1 ||
	{ grep -n "error:\|\*\*\*" "$OUT/platform.log" | head; exit 1; }

# no debug info, no local data symbols; function names stay, for stack traces
llvm-nm "$A/platform_dlkm.ko" | awk '$2=="t" && $3!~/^(\$|\.L|__pfx)/{print $3}' | sort -u > "$OUT/keep.txt"
llvm-objcopy -g "$A/platform_dlkm.ko" "$OUT/platform_dlkm.ko"
llvm-objcopy --remove-section=.llvm_addrsig --remove-section=.comment --discard-all --keep-symbols="$OUT/keep.txt" "$OUT/platform_dlkm.ko"
sha256sum "$OUT/platform_dlkm.ko"
