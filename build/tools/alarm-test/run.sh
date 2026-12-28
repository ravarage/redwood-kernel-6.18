#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [other Image]
# Alarms that wake the kernel from sleep, in QEMU. Good: "bad=0", "FIX" lines 1 and no kernel warning.
# A debug kernel says "Invalid wait context" for wakeup_reason_lock: Android takes it in an interrupt, right without PREEMPT_RT.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${4:-$O/arch/arm64/boot/Image}
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=3; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -o "$W/init" "$H/init.c" || exit 1
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
Q="qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot"
timeout -k 2 $((90 * X)) $Q -kernel "$IMG" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=5 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log" 2>&1 </dev/null
grep -aoE "AT .*" "$W/log" | tr -d '\r'
grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log" | grep -v "Invalid wait context" | head | grep . && exit 1
grep -qaE "AT END bad=0" "$W/log"
