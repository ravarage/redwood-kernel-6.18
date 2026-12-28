# Used by fs-data-test, fs-power-test and fs-tree-test/run.sh, which set H (their folder), TAG (of the lines of the test) and ARGS (for the test):
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image]
# FS=ext4, f2fs, exfat, vfat or (fs-data-test) tmpfs. OPTS= gives mount options, MKFS= replaces the options of mkfs.
# FSCK=<n>: the fsck of this computer looks at up to n of the disks that power cuts left (fs-power-test, fs-tree-test with CUT=1).
# Good: "bad=0", no kernel report and "fsck: 0 bad".
O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); N=${4:-60}; IMG=${6:-$O/arch/arm64/boot/Image}
Q=(); [ "${FSCK:-0}" = 0 ] || { rm -f "$W/kept"; truncate -s $((FSCK * 64))M "$W/kept"; ARGS+=" fsck=$FSCK"; Q=(-drive "if=none,id=kept,format=raw,cache=unsafe,file=$W/kept" -device nvme,serial=1,drive=kept); }
X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || X=5
aarch64-linux-gnu-gcc -O2 -static -mno-outline-atomics -Wall -Wno-unused-function -Wno-unused-variable -o "$W/init" "$H/init.c" || exit 1
rm -f "$W/disk"; truncate -s 64M "$W/disk"
case $FS in
ext4) mkfs.ext4 -F ${MKFS:--b 4096 -O encrypt,casefold,inline_data,verity} "$W/disk" ;;
f2fs) mkfs.f2fs -f ${MKFS:--g android -O extra_attr,project_quota,quota,verity,encrypt,casefold -C utf8} "$W/disk" ;;
exfat) mkfs.exfat ${MKFS:--c 4K} "$W/disk" ;;
tmpfs) truncate -s 4K "$W/disk"; ARGS+=" mthp=${MTHP:-0}" ;;
vfat) mkfs.vfat ${MKFS:--F 32 -s 1} "$W/disk" ;;
esac > "$W/mkfs.log" 2>&1 || { tail -3 "$W/mkfs.log"; exit 1; }
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "nod /dev/kmsg 0600 0 0 c 1 11" "file /init $W/init 0755 0 0" "file /disk $W/disk 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" | gzip -1 > "$W/rd"
timeout -k 2 $((N + 60 * X + 60)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 2 -m 1500M -nographic -no-reboot -kernel "$IMG" -initrd "$W/rd" "${Q[@]}" \
  -append "console=ttyAMA0 rdinit=/init loglevel=7 printk.devkmsg=on panic=-1 kasan_multi_shot fs=$FS secs=$N seed=${5:-1} $ARGS ${OPTS:+opts=$OPTS}" > "$W/log" 2>&1 < /dev/null
grep -aoE "$TAG (BAD|END|note|  ).*" "$W/log" | tr -d '\r' | head -60
if [ -n "${Q[*]}" ]; then
  B=0; F=0; : > "$W/fsck"
  for ((i = 0; i < FSCK; i++)); do
    dd if="$W/kept" of="$W/one" bs=64M skip=$i count=1 conv=sparse status=none; cmp -s -n 4194304 "$W/one" /dev/zero && continue; F=$((F + 1))
    case $FS in
    ext4) e2fsck -fn "$W/one" > "$W/fsck1" 2>&1 ;;
    f2fs) fsck.f2fs --dry-run "$W/one" > "$W/fsck1" 2>&1 && ! grep -qE '\[Fail\]|ASSERT|\[FIX\]' "$W/fsck1" ;;
    exfat) fsck.exfat -n "$W/one" > "$W/fsck1" 2>&1 ;;
    vfat) fsck.fat -n "$W/one" > "$W/fsck1" 2>&1 ;;
    esac || { B=$((B + 1)); { echo "== disk $i"; cat "$W/fsck1"; } >> "$W/fsck"; [ $B -gt 3 ] || cp --sparse=always "$W/one" "$W/bad$i"; }
  done
  rm -f "$W/kept" "$W/one"; echo "fsck: $B bad of $F disks"; [ $F -gt 0 ] && [ $B = 0 ] || exit 1
fi
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log"); [ -z "$E1" ] || { echo "$E1" | sort | uniq -c | head -20; exit 1; }
grep -qa "$TAG END bad=0 [a-z]*=[1-9]" "$W/log"
