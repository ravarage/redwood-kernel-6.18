#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [other Image]
# Memory stress in QEMU (see init.c). Good: "bad=0 died=0", no kernel warning, and none of the counters 0 except oom_kill.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); N=${4:-45}; IMG=${5:-$O/arch/arm64/boot/Image}
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=8; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin -Wno-empty-body \
  -fno-asynchronous-unwind-tables -DSECS="$N" -I"$K/tools/include/nolibc" -I"$O/usr/include" -o "$W/init" "$H/init.c" || exit 1
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
timeout -k 2 $(((N * 2 + 60) * X)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot -kernel "$IMG" \
  -initrd "$W/rd" -append "console=ttyAMA0 rdinit=/init loglevel=8 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log" 2>&1
grep -aoE "MMT .*" "$W/log" | tr -d '\r'
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log"); [ -z "$E1" ] || { echo "$E1" | head; exit 1; }
for c in pswpin pswpout pglazyfreed compact_isolated thp_split_page; do grep -qaE "MMT +$c [1-9]" "$W/log" || { echo "$c did not happen"; exit 1; }; done
grep -qaE "cgroups [1-9]" "$W/log" || { echo "no cgroups"; exit 1; }
grep -qaE "maps [1-9]" "$W/log" || { echo "/proc/PID/maps not read"; exit 1; }
grep -qaE "MMT END bad=0 died=0" "$W/log"
