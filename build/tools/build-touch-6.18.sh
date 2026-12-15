#!/usr/bin/env bash
# Compile only; does not load modules or access the phone.
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/touch-6.18" \
  ARCH=arm64 LLVM=1 -j16 \
  KCFLAGS="-idirafter $P/src/qcom-6.12/include -idirafter $P/src/qcom-6.12/include/uapi" \
  modules
for m in panel_event_notifier xiaomi_touch focaltech_touch; do
    test -s "$P/src/touch-6.18/$m.ko"
    echo "Built $P/src/touch-6.18/$m.ko"
done
