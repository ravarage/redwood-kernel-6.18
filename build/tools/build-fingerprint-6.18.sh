#!/usr/bin/env bash
# Compile-only: goodix_fp.ko + xiaomi_fp.ko (src/fingerprint-6.18, from suv-redwood-6.18-modules redwood/fingerprint)
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/fingerprint-6.18" ARCH=arm64 LLVM=1 -j8 modules
