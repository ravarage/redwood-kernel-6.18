#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [first seed] [rounds] [other Image]
# Damaged disk images in QEMU (see init.c), FS=f2fs (default), exfat, vfat, ext4 or erofs: random bytes of the tables, nodes
# and folders change, with right checksums where the format has them, then everything in the image is read and written. Good: "bad=0", some rounds mounted ("written" above 0) and no
# kernel report ("written" stays 0 on erofs, which is read-only). Warnings of the file system itself about the damage are counted, not failures. Best with the debug kernel.
set -u; FS=${FS:-f2fs}
H=$(cd "$(dirname "$0")" && pwd); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); N=${4:-60}; IMG=${7:-$O/arch/arm64/boot/Image}
X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || X=5
aarch64-linux-gnu-gcc -O2 -static -o "$W/init" "$H/init.c" || exit 1
rm -f "$W/disk"; truncate -s 64M "$W/disk"
case $FS in
f2fs) mkfs.f2fs -f -g android -O extra_attr,project_quota,quota,verity,encrypt,casefold -C utf8 "$W/disk" ;;
exfat) mkfs.exfat -c 4K "$W/disk" ;;
vfat) mkfs.vfat -F 32 -s 1 "$W/disk" ;;
ext4) mkfs.ext4 -F -b 4096 -O ^metadata_csum,^64bit,inline_data,casefold "$W/disk" ;;	# without checksums the damage gets further
erofs) rm -rf "$W/tree"; mkdir -p "$W/tree/d/many"
  for i in $(seq 300); do echo "$i" > "$W/tree/d/many/a_name_of_some_length_$i"; done
  for i in 1 2 3 4 5 6; do head -c $((i * 90000)) /dev/urandom | base64 > "$W/tree/d/text$i"; head -c $((i * 9000)) /dev/urandom > "$W/tree/noise$i"; yes "$i" | head -c $((i * 700000)) > "$W/tree/same$i"; ln -s "d/text$i" "$W/tree/link$i"; done
  mkfs.erofs -zlz4hc -C65536 -Enosbcrc,fragments,dedupe,ztailpacking "$W/disk" "$W/tree" && truncate -s %1M "$W/disk" ;;
esac > "$W/mkfs.log" 2>&1 || { tail -3 "$W/mkfs.log"; exit 1; }
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "nod /dev/kmsg 0600 0 0 c 1 11" "file /init $W/init 0755 0 0" "file /disk $W/disk 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" | gzip -1 > "$W/rd"
timeout -k 2 $((N + 60 * X + 130)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 2 -m 1500M -nographic -no-reboot -kernel "$IMG" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=7 printk.devkmsg=on panic=-1 kasan_multi_shot fs=$FS secs=$N seed=${5:-1} rounds=${6:-1000000000}" > "$W/log" 2>&1
grep -aoE "FD (BAD|END|layout).*" "$W/log" | tr -d '\r'
echo "file system warnings: $(grep -aE "WARNING: .* at fs/" "$W/log" | sed -E 's/.*(at fs[^ ]*).*/\1/' | sort | uniq -c | tr -s ' \n' ' ')"
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log" | grep -v "WARNING: .* at fs/"); [ -z "$E1" ] || { echo "$E1" | sort | uniq -c | head -20; exit 1; }
grep -qaE "FD END bad=0 rounds=[1-9][0-9]* written=$([ "$FS" = erofs ] || echo '[1-9]')" "$W/log"
