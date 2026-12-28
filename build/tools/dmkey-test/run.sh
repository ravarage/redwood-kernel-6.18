#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [other Image]
# dm-default-key (metadata encryption below /data) in QEMU: the data on the disk against openssl, the guard of the F2FS
# superblocks, broken tables, suspend under load. The software crypto of the kernel does the work, not the UFS engine
# of the phone. Good: "bad=0" and no kernel warning.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${4:-$O/arch/arm64/boot/Image}
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=3; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -o "$W/init" "$H/init.c" || exit 1
key=$(printf 'redwood test key' | sha512sum | cut -d' ' -f1); printf %s "$key" > "$W/key"
python3 - "$W" "$key" <<'PY' || exit 1
# AES-256-XTS (IEEE 1619) from the plain AES of openssl: units of 4 KiB, tweak = number of the unit
import subprocess, sys
w, key = sys.argv[1:]
aes = lambda k, d: subprocess.run(["openssl", "enc", "-aes-256-ecb", "-nopad", "-K", k], input=d, capture_output=True, check=True).stdout
xor = lambda a, b: (int.from_bytes(a, "little") ^ int.from_bytes(b, "little")).to_bytes(len(a), "little")
plain = b"".join((b"block %d\n" % i * 600)[:4096] for i in range(8))
first = aes(key[64:], b"".join(i.to_bytes(16, "little") for i in range(8)))
tweak = b""
for i in range(8):
    t = int.from_bytes(first[i * 16:i * 16 + 16], "little")
    for _ in range(256):
        tweak += t.to_bytes(16, "little")
        t = t << 1 ^ (0x87 | 1 << 128 if t >> 127 else 0)
open(w + "/plain", "wb").write(plain)
open(w + "/cipher", "wb").write(xor(aes(key[:64], xor(plain, tweak)), tweak))
PY
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "nod /dev/ram0 0600 0 0 b 1 0" "nod /dev/control 0600 0 0 c 10 236" \
  "file /init $W/init 0755 0 0" "file /key $W/key 0600 0 0" "file /plain $W/plain 0600 0 0" "file /cipher $W/cipher 0600 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
timeout -k 2 $((60 * X)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot -kernel "$IMG" -initrd "$W/rd" \
  -append "console=ttyAMA0 rdinit=/init loglevel=5 printk.devkmsg=on panic=-1 kasan_multi_shot" > "$W/log" 2>&1 </dev/null
grep -aoE "ST .*" "$W/log" | tr -d '\r'
grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log" | head | grep . && exit 1
grep -qaE "ST END bad=0" "$W/log"
