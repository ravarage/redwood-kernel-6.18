#!/bin/bash
# make.sh <rom_dir with 5.4 boot.img + vendor_boot.img> <6.18 Image> <template-618.img> <out_dir> <incremental> <tag, e.g. 20261212>
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); ROM=$1 IMG=$2 TPL=$3 OUT=$4 INC=$5 TAG=$6
A=${AOSP:-$HOME/aosp}; K=$A/vendor/lineage/signing/keys; J=$A/out/host/linux-x86
[[ $INC =~ ^[0-9]+$ ]]; mkdir -p "$OUT"; W=$(mktemp -d -p "$OUT"); trap 'rm -rf "$W"' EXIT
cp --reflink=auto "$ROM/boot.img" "$OUT/boot-5.4-$TAG.img"
python3 "$H/../pack-618.py" "$IMG" "$ROM" "$TPL" "$OUT/boot-6.18-$TAG.img" | tee "$W/pack.txt"
grep -q "incremental=$INC" "$W/pack.txt" || { echo "ROM ramdisk is not from build $INC"; exit 1; }
for v in 5.4 6.18; do
	d=$W/$v; mkdir -p "$d/META-INF/com/google/android"; b=$OUT/boot-$v-$TAG.img
	grep -aqm1 "Linux version ${v/./\\.}\\." "$b" || { echo "$b is not a $v kernel"; exit 1; }
	cp "$b" "$d/boot.img"; cp "$H/update-binary" "$d/META-INF/com/google/android/"; echo '#redwood switch' > "$d/META-INF/com/google/android/updater-script"
	printf 'NAME="Linux %s"\nBUILD=%s\nSIZE=%s\nSHA=%s\n' "$v" "$INC" "$(stat -c %s "$b")" "$(sha256sum "$b" | cut -d' ' -f1)" > "$d/info.sh"
	(cd "$d" && zip -qr -X ../u.zip META-INF info.sh boot.img)
	LD_LIBRARY_PATH=$J/lib64 "${JAVA:-$A/prebuilts/jdk/jdk21/linux-x86/bin/java}" -Xmx4g -Djava.library.path="$J/lib64" -jar "$J/framework/signapk.jar" -w "$K/releasekey.x509.pem" "$K/releasekey.pk8" "$W/u.zip" "$OUT/switch-to-$v-$TAG.zip"
	rm "$W/u.zip"
done
(cd "$OUT" && sha256sum boot-*-"$TAG".img switch-to-*-"$TAG".zip > SHA256SUMS && cat SHA256SUMS)
