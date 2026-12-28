#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [other Image] [fuzz [seed]]
# Memory speed voting (dcvs, memlat, pmu_lib, llcc-pmu) in QEMU (see init.c). Good: "bad=0 fixes=1/1" and no kernel warning.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${4:-$O/arch/arm64/boot/Image}; P=init; [ "${5:-}" != fuzz ] || P=../periph-test/fuzz
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=8; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -DDCVS -DSEED="${6:-1}" -o "$W/init" "$H/$P.c" || exit 1
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
Q="qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot"
$Q -M dumpdtb="$W/virt.dtb" >/dev/null 2>&1
{ dtc -q -I dtb -O dts "$W/virt.dtb"; cat "$H/dcvs.dtsi"; } > "$W/all.dts"
dtc -q -O dtb -o "$W/all.dtb" "$W/all.dts" || exit 1
# L3 table: 307.2, 614.4, 1152 and 1536 MHz (19.2 MHz x n), a repeated entry ends it. One LLCC read count per cpu.
python3 -c "import struct,sys; sys.stdout.buffer.write(struct.pack('<5I',*[1<<30|n for n in (16,32,60,80,80)]))" > "$W/l3.bin"
python3 -c "import struct,sys; sys.stdout.buffer.write(struct.pack('<4I',5,5,5,5))" > "$W/cnt.bin"
timeout -k 2 $((100 * X)) $Q -kernel "$IMG" -dtb "$W/all.dtb" -initrd "$W/rd" -device loader,file="$W/l3.bin",addr=0x60000000,force-raw=on \
  -device loader,file="$W/cnt.bin",addr=0x60002220,force-raw=on \
  -append "console=ttyAMA0 rdinit=/init loglevel=8 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log" 2>&1 </dev/null
grep -aoE "(DT (BAD|FIX|END)|ST) .*" "$W/log" | tr -d '\r'
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log"); [ -z "$E1" ] || { echo "$E1" | head; exit 1; }
grep -qaE "DT END bad=0 fixes=1/1|ST END bad=0" "$W/log"
