#!/usr/bin/env bash
# Compile-only: awinic_haptic.ko (src/haptics-6.18 = 6.12 redwood techpack/vibrator/hv_haptics, hrtimer_setup port).
# Binds the existing DT node haptic_hv@5a ("awinic,haptic_hv"), input "awinic_haptic" for the QTI vibrator HAL.
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/haptics-6.18" ARCH=arm64 LLVM=1 -j8 modules
