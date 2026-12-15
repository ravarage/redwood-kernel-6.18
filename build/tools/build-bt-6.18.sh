#!/usr/bin/env bash
# Compile only; does not load modules or access the phone.
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/bt-6.18" \
  ARCH=arm64 LLVM=1 BTSLIM="${BTSLIM:-0}" -j16 modules
test -s "$P/src/bt-6.18/btpower.ko"
echo "Built $P/src/bt-6.18/btpower.ko"

if [ "${BTSLIM:-0}" = 1 ]; then
    test -s "$P/src/bt-6.18/bt_fm_slim.ko"
    echo "Built $P/src/bt-6.18/bt_fm_slim.ko"
fi
