#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [other Image] [fuzz [seed]]
# The battery and fast charge driver (qcom_battmgr) with a fake charger firmware in QEMU (see init.c). Good: "bad=0" and no kernel warning.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${4:-$O/arch/arm64/boot/Image}; P=init; [ "${5:-}" != fuzz ] || P=../periph-test/fuzz
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=3; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -DBATT='"xm_legacy_battery_name=1 xm_legacy_usb_name=1"' -DSEED="${6:-1}" -o "$W/init" "$H/$P.c" || exit 1
rm -rf "$W/mod"; cp -r "$H/mod" "$W/mod"; cp "$K/drivers/power/supply/qcom_battmgr.c" "$W/mod/"
make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 KERNELVERSION=6.18.39 LOCALVERSION= M="$W/mod" modules > "$W/mod.log" 2>&1 || { cat "$W/mod.log"; exit 1; }
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" \
  "file /batt_fake.ko $W/mod/batt_fake.ko 0644 0 0" "file /qcom_battmgr.ko $W/mod/qcom_battmgr.ko 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
Q="qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot"
$Q -M dumpdtb="$W/virt.dtb" >/dev/null 2>&1
{ dtc -q -I dtb -O dts "$W/virt.dtb"; echo '/ { pmic-glink { xiaomi,battmgr-constant-current-id; }; };'; } > "$W/all.dts"
dtc -q -O dtb -o "$W/all.dtb" "$W/all.dts" || exit 1
for i in 1 2 3; do	# three parts of the test at the same time
  timeout -k 2 $((120 * X)) $Q -kernel "$IMG" -dtb "$W/all.dtb" -initrd "$W/rd" \
    -append "console=ttyAMA0 rdinit=/init loglevel=5 log_buf_len=1M printk.devkmsg=on panic=-1 kasan_multi_shot part=$i" > "$W/log$i" 2>&1 </dev/null &
  [ $P = init ] || break
done
wait; R=0
for i in 1 2 3; do
  grep -aoE "ST .*" "$W/log$i" | tr -d '\r'
  grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log$i" | head | grep . && R=1
  grep -qaE "ST END bad=0" "$W/log$i" || R=1
  [ $P = init ] || break
done
exit $R
