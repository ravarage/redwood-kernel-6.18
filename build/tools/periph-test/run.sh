#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [other Image] [fuzz [seed]]
# Vibration, NFC and flash LED and battery limiter drivers against fake chips in QEMU (see init.c). Good: "bad=0" and no kernel warning.
# With "fuzz" it runs fuzz.c in place of init.c; use it with a kernel built with build/debug.config.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${4:-$O/arch/arm64/boot/Image}; P=init; [ "${5:-}" != fuzz ] || P=fuzz
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=8; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -DSEED="${6:-1}" -o "$W/init" "$H/$P.c" || exit 1
rm -rf "$W/mod"; cp -r "$H/mod" "$W/mod"
make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 KERNELVERSION=6.18.39 LOCALVERSION= M="$W/mod" modules > "$W/mod.log" 2>&1 || { cat "$W/mod.log"; exit 1; }
# Waves for the haptic chip: check sum, address in the chip, version, 12 table entries (start, end), data
python3 - "$W/haptic.bin" <<'P'
import struct, sys
base, n = 0x800, 12
data = base + 1 + 4 * n
b = struct.pack('>HB', base, 1) + b''.join(struct.pack('>HH', data + 100 * i, data + 100 * i + 99) for i in range(n)) + bytes(i & 127 for i in range(100 * n))
open(sys.argv[1], 'wb').write(struct.pack('>H', sum(b) & 0xffff) + b)
P
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" "dir /lib 0755 0 0" "dir /lib/firmware 0755 0 0" \
  "file /lib/firmware/aw8697_haptic.bin $W/haptic.bin 0644 0 0" "file /periph_fake.ko $W/mod/periph_fake.ko 0644 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
Q="qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot"
$Q -M dumpdtb="$W/virt.dtb" >/dev/null 2>&1
{ dtc -q -I dtb -O dts "$W/virt.dtb"; cat "$H/periph.dtsi"; } > "$W/all.dts"
dtc -q -O dtb -o "$W/all.dtb" "$W/all.dts" || exit 1
timeout -k 2 $((200 * X)) $Q -kernel "$IMG" -dtb "$W/all.dtb" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=6 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log" 2>&1 </dev/null
grep -aoE "ST (BAD|END).*" "$W/log" | tr -d '\r'
E1=$(grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log"); [ -z "$E1" ] || { echo "$E1" | head; exit 1; }
grep -qaE "ST END bad=0" "$W/log"
