#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [first seed] [rounds] [other Image]
# Damaged F2FS images in QEMU (see init.c): random bytes of the checkpoint, its journals, SIT, NAT, SSA, nodes and folders
# change, then everything in the image is read and written. Good: "bad=0", some rounds mounted ("written" above 0) and no
# kernel report. Warnings of f2fs itself about the damage are counted, not failures. Best with the debug kernel.
set -u
H=$(cd "$(dirname "$0")" && pwd); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); N=${4:-60}; IMG=${7:-$O/arch/arm64/boot/Image}
X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || X=5
aarch64-linux-gnu-gcc -O2 -static -o "$W/init" "$H/init.c" || exit 1
rm -f "$W/disk"; truncate -s 64M "$W/disk"
mkfs.f2fs -f -g android -O extra_attr,project_quota,quota,verity,encrypt,casefold -C utf8 "$W/disk" > "$W/mkfs.log" 2>&1 || { tail -3 "$W/mkfs.log"; exit 1; }
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "nod /dev/kmsg 0600 0 0 c 1 11" "file /init $W/init 0755 0 0" "file /disk $W/disk 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" | gzip -1 > "$W/rd"
timeout -k 2 $((N + 60 * X + 130)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 2 -m 1500M -nographic -no-reboot -kernel "$IMG" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=7 printk.devkmsg=on panic=-1 kasan_multi_shot secs=$N seed=${5:-1} rounds=${6:-1000000000}" > "$W/log" 2>&1
grep -aoE "FD (BAD|END|layout).*" "$W/log" | tr -d '\r'
echo "f2fs warnings: $(grep -aE "WARNING: .* at fs/f2fs" "$W/log" | sed -E 's/.*(at fs[^ ]*).*/\1/' | sort | uniq -c | tr -s ' \n' ' ')"
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log" | grep -v "WARNING: .* at fs/f2fs"); [ -z "$E1" ] || { echo "$E1" | sort | uniq -c | head -20; exit 1; }
grep -qaE "FD END bad=0 rounds=[1-9][0-9]* written=[1-9]" "$W/log"
