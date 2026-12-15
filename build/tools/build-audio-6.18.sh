#!/usr/bin/env bash
# Out-of-tree build of the downstream audio stack (src/audio-6.18, from Vajra-Neo 6.12 techpack/audio)
# against the m4 kernel build (out/redwood-m4/kernel, must exist: run tools/build-redwood-m4.sh first).
# usage: tools/build-audio-6.18.sh [log]   -> modules in src/audio-6.18/**/*.ko
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
A="$P/src/audio-6.18"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$A" ARCH=arm64 LLVM=1 -j16 \
  AUDIO_ROOT="$A" AUDIO_VENDOR_INC="$P/src/qcom-6.12/include" \
  CONFIG_SND_SOC_LAHAINA=m CONFIG_SND_EVENT=m CONFIG_MSM_QDSP6_PDR=m CONFIG_MSM_QDSP6_NOTIFIER=m \
  CONFIG_MSM_QDSP6_APRV2_RPMSG=m CONFIG_MSM_ADSP_LOADER=m CONFIG_SND_SOC_AW882XX=m \
  KBUILD_MODPOST_WARN=1 -k modules
find "$A" -name '*.ko' | sort
