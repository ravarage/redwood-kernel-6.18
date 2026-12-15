#!/usr/bin/env bash
# Compile-only: mi_thermal_interface.ko (src/mithermal-6.18), /sys/class/thermal/thermal_message for mi_thermald
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/mithermal-6.18" ARCH=arm64 LLVM=1 W=1 -j8 modules
