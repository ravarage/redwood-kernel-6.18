#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [rounds] [other Image]
# USB functions of the phone on a virtual cable in QEMU (see init.c). Good: "bad=0" and no kernel warning.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); N=${4:-60}; IMG=${5:-$O/arch/arm64/boot/Image}
M=900M; X=1; ! grep -qs "^CONFIG_KASAN=y" "$O/.config" || { M=2G; X=8; }	# a debug kernel needs more of both
make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin -Wno-empty-body \
  -fno-asynchronous-unwind-tables -DROUNDS="$N" -I"$K/tools/include/nolibc" -I"$O/usr/include" -o "$W/init" "$H/init.c" || exit 1
rm -rf "$W/mod"; mkdir "$W/mod"; cp "$K"/drivers/usb/gadget/udc/dummy_hcd.c "$K"/drivers/net/{mii,usb/{usbnet,cdc_ether,cdc_ncm,rndis_host}}.c "$W/mod/"; echo "obj-m := dummy_hcd.o mii.o usbnet.o cdc_ether.o cdc_ncm.o rndis_host.o
ccflags-y := -DCONFIG_USB_NET_RNDIS_HOST_MODULE=1" > "$W/mod/Kbuild"
make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 KERNELVERSION=6.18.39 LOCALVERSION= M="$W/mod" modules > "$W/mod.log" 2>&1 || { cat "$W/mod.log"; exit 1; }
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" "file /dummy_hcd.ko $W/mod/dummy_hcd.ko 0644 0 0" \
  "file /mii.ko $W/mod/mii.ko 0644 0 0" "file /usbnet.ko $W/mod/usbnet.ko 0644 0 0" "file /cdc_ether.ko $W/mod/cdc_ether.ko 0644 0 0" "file /cdc_ncm.ko $W/mod/cdc_ncm.ko 0644 0 0" "file /rndis_host.ko $W/mod/rndis_host.ko 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
timeout -k 2 $((300 * X)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot -kernel "$IMG" \
  -initrd "$W/rd" -append "console=ttyAMA0 rdinit=/init loglevel=8 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log" 2>&1
grep -aoE "ST [A-Za-z].*" "$W/log" | tr -d '\r'
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log"); [ -z "$E1" ] || { echo "$E1" | head; exit 1; }
grep -qaE "ST END bad=0" "$W/log"
