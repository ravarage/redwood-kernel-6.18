#!/bin/bash
# make.sh <new boot.img> <new build no> <boot.img it replaces> <old build no> <out.zip>: kernel switch zip for KernelSU
# (Modules > Install, or the AnyKernel3 option). Works for any two redwood 6.18 boot images of the same size.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; OUT=$(realpath -m "$5")
[ "$(stat -c %s "$1")" = "$(stat -c %s "$3")" ]; for p in "$1:$2" "$3:$4"; do grep -aqm1 "#${p##*:} SMP PREEMPT" "${p%:*}"; done
s() { sha256sum "$1" | cut -d' ' -f1; }
M=META-INF/com/google/android; mkdir -p "$W/$M"; cp "$H/update-binary" "$W/$M/"; echo "#MAGISK" > "$W/$M/updater-script"
cp "$H/customize.sh" "$H/service.sh" "$H/anykernel.sh" "$W/"; cp "$1" "$W/boot.img"
printf 'NAME="Linux 6.18 #%s"\nFROMNAME="#%s"\nBUILD=1797095764\nSIZE=%s\nSHA=%s\nFROM=%s\n' "$2" "$4" "$(stat -c %s "$1")" "$(s "$1")" "$(s "$3")" > "$W/info.sh"
printf 'id=redwood_kernel_switch\nname=Redwood kernel switch (#%s)\nversion=%s\nversionCode=%s\nauthor=redwood 6.18\ndescription=Wrote kernel #%s to boot. Removes itself after a restart.\n' "$2" "$2" "$2" "$2" > "$W/module.prop"
rm -f "$OUT"; (cd "$W" && zip -q -X -r "$OUT" META-INF anykernel.sh module.prop customize.sh service.sh info.sh boot.img); sha256sum "$OUT"
