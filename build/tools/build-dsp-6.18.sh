#!/usr/bin/env bash
# Out-of-tree build of the downstream FastRPC driver (src/dsp-6.18, from Vajra-Neo 6.12 techpack/dsp)
# against out/redwood-m4/kernel (run tools/build-redwood-m4.sh first). -> src/dsp-6.18/frpc-adsprpc.ko
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
D="$P/src/dsp-6.18"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$D" ARCH=arm64 LLVM=1 -j16 -k \
  CONFIG_MSM_ADSPRPC=m KBUILD_MODPOST_WARN=1 DSP_ROOT="$D" \
  KCFLAGS="-idirafter $P/src/qcom-6.12/include" modules
find "$D" -name '*.ko'
