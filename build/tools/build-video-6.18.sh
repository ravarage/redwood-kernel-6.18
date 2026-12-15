#!/usr/bin/env bash
# Out-of-tree build of the downstream video driver (src/video-6.18 = Vajra-Neo 6.12 techpack/video, msm-vidc)
# against out/redwood-m4/kernel (run tools/build-redwood-m4.sh first). -> msm-vidc.ko
set -uo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
D="$P/src/video-6.18"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$D" ARCH=arm64 LLVM=1 -j16 -k \
  CONFIG_MSM_VIDC_V4L2=m \
  KCFLAGS="-DCONFIG_MSM_VIDC_V4L2=1 -idirafter $P/src/qcom-6.12/include -idirafter $P/src/qcom-6.12/include/uapi" \
  KBUILD_MODPOST_WARN=1 modules
find "$D" -name '*.ko' | sort
