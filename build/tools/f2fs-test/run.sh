#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [even no. of boots, 6] [mount options] [other Image]
# F2FS under load in QEMU: odd boots end in a crash (sysrq b), even ones in a clean umount and fsck. Every boot first
# checks each file of the one before: whole and from one generation. Good: bad=0, db=0 (1 = none yet), fsck 0 fails.
# The disk stays in the work dir, so a later run with another Image shows whether that kernel can read it.
# This is a kernel crash, not a power cut: what the kernel sent to the disk is not lost.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${6:-$O/arch/arm64/boot/Image}; N=${4:-6}
[ "$N" -gt 0 ] || exit 1
X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || X=8	# a debug kernel is slower
OPT=${5:-background_gc=on,discard,inline_xattr,inline_data,extent_cache,atgc,gc_merge,checkpoint_merge,fsync_mode=posix}
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -o "$W/init" "$H/init.c" || exit 1
[ -f "$W/disk" ] || { truncate -s 1200M "$W/disk"; mkfs.f2fs -f -g android -O extra_attr,project_quota,quota,verity,encrypt,casefold -C utf8 "$W/disk" > "$W/mkfs.log" 2>&1 || exit 1; }
echo -n "$OPT" > "$W/opt"; bad=0
for i in $(seq "$N"); do
  n=$(( $(cat "$W/n" 2>/dev/null || echo 0) + 1 )); echo $n > "$W/n"
  { echo "dir /dev 0755 0 0"; echo "dir /m 0755 0 0"; echo "nod /dev/console 0600 0 0 c 5 1"
    echo "file /init $W/init 0755 0 0"; echo "file /opt $W/opt 0644 0 0"; echo "file /seed $W/n 0644 0 0"
    [ $((n % 2)) = 0 ] && echo "file /clean $W/n 0644 0 0"
    for m in virtio/virtio_ring virtio/virtio_pci_legacy_dev virtio/virtio_pci_modern_dev virtio/virtio_pci block/virtio_blk; do
      [ -f "$O/drivers/$m.ko" ] && echo "file /m/$(basename $m).ko $O/drivers/$m.ko 0644 0 0"; done; } > "$W/list"
  "$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
  timeout -k 2 $((100 * X)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 2 -m 2G -nographic -no-reboot -kernel "$IMG" \
    -initrd "$W/rd" -drive file="$W/disk",format=raw,if=none,id=x,discard=unmap -device virtio-blk-pci,drive=x,disable-legacy=on \
    -append "console=ttyAMA0 rdinit=/init loglevel=8 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log$n" 2>&1
  r=$(grep -aoE "F2T (after|umount|CUT|CLEAN|CRASH|LIVE|atomic).*" "$W/log$n" | tr '\r\n' ' ;'); echo "[$n] $r"
  grep -qE "bad=0 db=[01] .*(CUT|CLEAN)" <<< "$r" && ! grep -qE "CRASH BAD|LIVE BAD|atomic" <<< "$r" || bad=1
  grep -aE "BUG:|Oops|WARNING:|Unable to handle|F2FS-fs.*(corrupt|nconsist)|blocked for" "$W/log$n"
  if [ $((n % 2)) = 0 ]; then fsck.f2fs --dry-run "$W/disk" > "$W/fsck$n" 2>&1; f=$(grep -c '\[Fail\]' "$W/fsck$n"); echo "    fsck: $f fails"; [ "$f" = 0 ] || bad=1; fi
done
[ $bad = 0 ] && echo PASS || { echo FAIL; exit 1; }
