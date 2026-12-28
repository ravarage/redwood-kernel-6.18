#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [other Image]
# A USB sound card in QEMU: every played frame has to reach the bus. Once plain and once with the workaround of many USB-C
# headphone adapters forced on: the interface is reset between two songs. Good: "bad=0", more resets and no kernel warning.
set -u
H=$(cd "$(dirname "$0")" && pwd); K=$(realpath "$1"); O=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); IMG=${4:-$O/arch/arm64/boot/Image}
M=900M; X=1; ! grep -qs "^CONFIG_K[AC]SAN=y" "$O/.config" || { M=2G; X=3; }	# a debug kernel needs more of both
flock "$O" make -s -C "$K" O="$O" ARCH=arm64 LLVM=1 headers >/dev/null || exit 1
clang --target=aarch64-linux-gnu -mno-outline-atomics -static -nostdlib -ffreestanding -fuse-ld=lld -O2 -fno-stack-protector -fno-builtin \
  -fno-asynchronous-unwind-tables -I"$K/tools/include/nolibc" -I"$O/usr/include" -o "$W/init" "$H/init.c" || exit 1
printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"; rm -f "$W"/*.pcap
play() {	# <name> <quirk flags>
  timeout -k 2 $((90 * X)) qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 4 -m $M -nographic -no-reboot -kernel "$IMG" -initrd "$W/rd" \
    -audiodev none,id=a -device qemu-xhci -device usb-audio,audiodev=a,pcap="$W/$1.pcap" \
    -append "console=ttyAMA0 rdinit=/init loglevel=5 printk.devkmsg=on panic=-1 kasan_multi_shot snd-usb-audio.quirk_flags=46f4:0002:$2" \
    > "$W/$1.log" 2>&1 </dev/null
}
play plain get_sample_rate & play reset "force_iface_reset|iface_delay" & wait
cat "$W/plain.log" "$W/reset.log" > "$W/log"; B=0
for t in plain reset; do
  grep -aoE "UA (BAD|LATE|END).*" "$W/$t.log" | tr -d '\r'; grep -qaE "UA END bad=0" "$W/$t.log" || B=1
  python3 -I "$H/check.py" "$W/$t.log" "$W/$t.pcap" > "$W/$t.txt" || B=1; tail -1 "$W/$t.txt"
done
grep -aE "BUG:|BUG at|Oops|WARNING:|Unable to handle|Bad page|blocked for|detected stall|self-detected|Kernel panic" "$W/log" | head | grep . && exit 1
[ "$(grep -o 'resets=.*' "$W/reset.txt" | cut -d= -f2)" -gt "$(grep -o 'resets=.*' "$W/plain.txt" | cut -d= -f2)" ] || { echo "UA BAD the interface was not reset between songs"; B=1; }
exit $B
