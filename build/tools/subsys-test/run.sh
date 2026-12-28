#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [other Image]
# The msm_subsys interface that starts and holds the modem, with a fake remote processor, in QEMU. Good: "bad=0" and no kernel warning.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${4:-$O/arch/arm64/boot/Image}
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=3; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -o "$W/init" "$H/init.c" || exit 1
rm -rf "$W/mod"; cp -r "$H/mod" "$W/mod"; cp "$K/drivers/remoteproc/qcom_msm_subsys.c" "$W/mod/"	# off in the config of the phone
make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 KERNELVERSION=6.18.39 LOCALVERSION= M="$W/mod" modules > "$W/mod.log" 2>&1 || { cat "$W/mod.log"; exit 1; }
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" \
  "dir /lib 0755 0 0" "dir /lib/firmware 0755 0 0" "file /lib/firmware/modem.fw $H/init.c 0644 0 0" "file /rproc_fake.ko $W/mod/rproc_fake.ko 0644 0 0" "file /subsys.ko $W/mod/qcom_msm_subsys.ko 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
Q="qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot"
$Q -M dumpdtb="$W/virt.dtb" >/dev/null 2>&1
{ dtc -q -I dtb -O dts "$W/virt.dtb"; echo '/ { fakemodem: rproc { compatible = "test,rproc"; }; qcom,msm-subsys { compatible = "qcom,msm-subsys"; modem { qcom,rproc-handle = <&fakemodem>; qcom,ssr-name = "mpss"; }; }; };'; } > "$W/all.dts"
dtc -q -O dtb -o "$W/all.dtb" "$W/all.dts" || exit 1
timeout -k 2 $((60 * X)) $Q -kernel "$IMG" -dtb "$W/all.dtb" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=5 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log" 2>&1 </dev/null
grep -aoE "ST .*" "$W/log" | tr -d '\r'
grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log" | head | grep . && exit 1
grep -qaE "ST END bad=0" "$W/log"
