#!/bin/bash
# make-patch.sh <old.ko> <new.ko> <q6_dlkm.ko> <title> <text when already installed> <out.zip>
# KernelSU zip that swaps the embedded audio module inside whatever 6.18.39 build is on the phone.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); K=$H/../../../kernel; W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; OUT=$(realpath -m "$6")
[ "$(stat -c %s "$1")" = "$(stat -c %s "$2")" ]
: "${UAPI:?UAPI = usr/include of a prepared kernel build (make headers)}"
cp "$1" "$W/old.ko"; cp "$2" "$W/new.ko"; cp "$3" "$W/q6.ko"
clang --target=aarch64-linux-gnu -mno-outline-atomics -O2 -static -nostdlib -ffreestanding -fuse-ld=lld -Wl,-s -I"$K/tools/include/nolibc" -I"$UAPI" \
	-include nolibc.h -o "$W/bootpatch" "$H/bootpatch.c"
M=META-INF/com/google/android; mkdir -p "$W/$M"; cp "$H/update-binary" "$W/$M/"; echo "#MAGISK" > "$W/$M/updater-script"
cp "$H/customize-patch.sh" "$W/customize.sh"; cp "$H/service.sh" "$H/anykernel.sh" "$W/"
printf 'NAME="%s"\nDONE="%s"\n' "$4" "$5" > "$W/info.sh"
printf 'id=redwood_audio_patch\nname=%s\nversion=1\nversionCode=1\nauthor=redwood 6.18\ndescription=Changed the audio module inside the kernel. Removes itself after a restart.\n' "$4" > "$W/module.prop"
(cd "$W" && sha256sum info.sh bootpatch old.ko new.ko q6.ko > SUMS)
rm -f "$OUT"; (cd "$W" && zip -q -X -r "$OUT" .); sha256sum "$OUT"
