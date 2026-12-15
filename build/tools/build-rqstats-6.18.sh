#!/usr/bin/env bash
# Compile-only: rq_stats.ko (src/rqstats-6.18), /sys/devices/system/cpu/cpu0/rq-stats for msm_irqbalance
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/rqstats-6.18" ARCH=arm64 LLVM=1 -j8 modules
