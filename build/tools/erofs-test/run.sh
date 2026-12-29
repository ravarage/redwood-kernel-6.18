#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image]
# Is what comes out of a compressed EROFS image behind dm-verity right? (see init.c) in QEMU.
# MKFS= gives the options of mkfs.erofs, for example "-zlz4hc -C65536 -Efragments,dedupe". OPTS= gives mount options. DAMAGE=1 damages
# the disk under dm-verity: a read must then fail or be right.
# FILE=1 mounts the image from its file, as Android does with an APEX, with SELinux: the readers are not allowed to use the files of the task
# that mounted it (needs checkpolicy).
# Good: "bad=0" and no kernel report.
set -u; H=$(cd "$(dirname "$0")" && pwd); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); N=${4:-40}; IMG=${6:-$O/arch/arm64/boot/Image}
X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || X=5
F="-O2 -Wall -Wno-unused-function -Wno-unused-variable -Wno-format-truncation"
aarch64-linux-gnu-gcc $F -static -mno-outline-atomics -o "$W/init" "$H/init.c" && gcc $F -o "$W/make" "$H/init.c" || exit 1
rm -rf "$W/f" "$W/disk"; mkdir "$W/f"; "$W/make" "$W/f" || { echo "no files"; exit 1; }
mkfs.erofs ${MKFS:--zlz4hc} "$W/disk" "$W/f" > "$W/mkfs.log" 2>&1 || { tail -3 "$W/mkfs.log"; exit 1; }
rm -rf "$W/f"
V=$(python3 -I - "$W/disk" <<'P'
import hashlib, sys
f = sys.argv[1]; d = open(f, 'rb').read(); d += bytes(-len(d) % 4096); h = lambda b: hashlib.sha256(b).digest()
levels = []; cur = d
while True:	# the hashes of all blocks of the level below, 128 in a block, until one block is left
    t = b''.join(h(cur[i:i + 4096]) for i in range(0, len(cur), 4096)); t += bytes(-len(t) % 4096); levels.append(t); cur = t
    if len(t) == 4096: break
open(f, 'wb').write(d + b''.join(reversed(levels))); print('blocks=%d root=%s' % (len(d) // 4096, h(cur).hex()))
P
) || exit 1
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "nod /dev/kmsg 0600 0 0 c 1 11" "file /init $W/init 0755 0 0" "file /disk $W/disk 0644 0 0" ${FILE:+"file /policy $W/policy 0644 0 0"} > "$W/list"
[ -z "${FILE:-}" ] || checkpolicy -U allow -o "$W/policy" "$H/policy.conf" > /dev/null || exit 1
"$O/usr/gen_init_cpio" "$W/list" | gzip -1 > "$W/rd"
timeout -k 2 $((N + 60 * X + 60)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $((400 + 500 * (X > 1)))M -nographic -no-reboot -kernel "$IMG" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=7 printk.devkmsg=on panic=-1 kasan_multi_shot secs=$N seed=${5:-1} $V verity-damage=${DAMAGE:-0} file=${FILE:-0} hog=${HOG:-150} ${OPTS:+opts=$OPTS}" > "$W/log" 2>&1 < /dev/null
grep -aoE "ER (BAD|END).*" "$W/log" | tr -d '\r' | head -20
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log"); [ -z "$E1" ] || { echo "$E1" | sort | uniq -c | head -20; exit 1; }
grep -qa "ER END bad=0 reads=[1-9]" "$W/log"
