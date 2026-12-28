#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image]
# Do files survive a power cut? Files are written and synced on a disk that can be cut off at any time (see init.c) in QEMU.
# FS=f2fs (default), ext4, exfat or vfat. OPTS= gives mount options, MKFS= replaces the options of mkfs.
# Good: "bad=0" and no kernel report.
set -u; FS=${FS:-f2fs}
H=$(cd "$(dirname "$0")" && pwd); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); N=${4:-60}; IMG=${6:-$O/arch/arm64/boot/Image}
X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || X=5
aarch64-linux-gnu-gcc -O2 -static -mno-outline-atomics -Wall -o "$W/init" "$H/init.c" || exit 1
rm -f "$W/disk"; truncate -s 64M "$W/disk"
case $FS in
ext4) mkfs.ext4 -F ${MKFS:--b 4096 -O inline_data} "$W/disk" ;;
f2fs) mkfs.f2fs -f ${MKFS:--g android -O extra_attr,project_quota,quota,verity,encrypt,casefold -C utf8} "$W/disk" ;;
exfat) mkfs.exfat ${MKFS:--c 4K} "$W/disk" ;;
vfat) mkfs.vfat ${MKFS:--F 32 -s 1} "$W/disk" ;;
esac > "$W/mkfs.log" 2>&1 || { tail -3 "$W/mkfs.log"; exit 1; }
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "nod /dev/kmsg 0600 0 0 c 1 11" "file /init $W/init 0755 0 0" "file /disk $W/disk 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" | gzip -1 > "$W/rd"
timeout -k 2 $((N + 60 * X + 60)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 2 -m 1500M -nographic -no-reboot -kernel "$IMG" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=7 printk.devkmsg=on panic=-1 kasan_multi_shot fs=$FS secs=$N seed=${5:-1} ${OPTS:+opts=$OPTS}" > "$W/log" 2>&1
grep -aoE "PC (BAD|END|  ).*" "$W/log" | tr -d '\r' | head -60
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log"); [ -z "$E1" ] || { echo "$E1" | sort | uniq -c | head -20; exit 1; }
grep -qa "PC END bad=0 cuts=[1-9]" "$W/log"
