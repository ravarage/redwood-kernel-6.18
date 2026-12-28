#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [other Image]
# Edge interrupts that arrive while a driver switches the line off and on, in QEMU. Good: "bad=0" and no kernel warning.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${4:-$O/arch/arm64/boot/Image}
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=3; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -o "$W/init" "$H/init.c" || exit 1
rm -rf "$W/mod"; cp -r "$H/mod" "$W/mod"
make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 KERNELVERSION=6.18.39 LOCALVERSION= M="$W/mod" modules > "$W/mod.log" 2>&1 || { cat "$W/mod.log"; exit 1; }
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" \
  "file /irq_fake.ko $W/mod/irq_fake.ko 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
Q="qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot"
$Q -M dumpdtb="$W/virt.dtb" >/dev/null 2>&1
{ dtc -q -I dtb -O dts "$W/virt.dtb"; echo '/ { irqtest { compatible = "test,irq"; interrupts = <0 100 1>; }; };'; } > "$W/all.dts"
dtc -q -O dtb -o "$W/all.dtb" "$W/all.dts" || exit 1
timeout -k 2 $((90 * X)) $Q -kernel "$IMG" -dtb "$W/all.dtb" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=5 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log" 2>&1 </dev/null
grep -aoE "ST .*" "$W/log" | tr -d '\r'
# wakeup_reason.c of Android takes a spinlock_t under the lock of the interrupt: lockdep minds, but only PREEMPT_RT cares
n=$(grep -ac "wakeup_reason_lock.*log_irq_wakeup_reason" "$W/log")
[ "$(grep -ac "Invalid wait context" "$W/log")" -le "$n" ] || { echo "lockdep: another wait context"; exit 1; }
grep -a -v "Invalid wait context" "$W/log" | grep -E "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" | head | grep . && exit 1
grep -qaE "ST END bad=0" "$W/log"
