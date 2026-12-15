#!/usr/bin/env bash
# Compile only; does not load modules or access the phone.
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/thermal-6.18" \
  ARCH=arm64 LLVM=1 -j16 modules
for m in qti_qmi_cdev qti_qmi_sensor; do
    test -s "$P/src/thermal-6.18/$m.ko"
    echo "Built $P/src/thermal-6.18/$m.ko"
done
