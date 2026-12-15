#!/usr/bin/env bash
# Out-of-tree build of the downstream data stack (src/data-6.18 = Vajra-Neo 6.12 techpack/dataipa + datarmnet +
# datarmnet-ext) against out/redwood-m4/kernel (run tools/build-redwood-m4.sh first). -> gsim, ipam, ipanetm, rmnet_*.ko
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
D="$P/src/data-6.18"
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$D" ARCH=arm64 LLVM=1 -j16 -k \
  DATA_ROOT="$D" CONFIG_GSI=m CONFIG_IPA3=m CONFIG_RMNET_IPA3=y CONFIG_RNDIS_IPA=y CONFIG_IPA_RMNET_MEM=y \
  CONFIG_RMNET_CORE=m CONFIG_RMNET_CTL=m CONFIG_RMNET_LA_PLATFORM=y CONFIG_RMNET_MEM=m \
  KCFLAGS="-DCONFIG_GSI=1 -DCONFIG_IPA3=1 -DCONFIG_RMNET_IPA3=1 -DCONFIG_RNDIS_IPA=1 -DCONFIG_IPA_RMNET_MEM=1 -DCONFIG_RMNET_LA_PLATFORM=1 -idirafter $P/src/qcom-6.12/include" \
  KBUILD_MODPOST_WARN=1 modules
find "$D" -name '*.ko' | sort
