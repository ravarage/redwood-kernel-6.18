#!/bin/bash
# make.sh <goodix_berlin_core.ko> <goodix_berlin_spi.ko> <out.zip>: KernelSU module that loads a fixed touch driver after boot
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; OUT=$(realpath -m "$3")
cp "$H"/{module.prop,system.prop,customize.sh,service.sh,action.sh} "$W/"; cp "$1" "$W/touch_core.ko"; cp "$2" "$W/touch_spi.ko"
M=META-INF/com/google/android; mkdir -p "$W/$M"; echo "#MAGISK" > "$W/$M/updater-script"
(cd "$W" && sha256sum system.prop service.sh action.sh touch_core.ko touch_spi.ko > SUMS)
rm -f "$OUT"; (cd "$W" && zip -q -X -r "$OUT" .); sha256sum "$OUT"
