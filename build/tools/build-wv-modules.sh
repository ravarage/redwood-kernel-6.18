#!/bin/bash
# 2026-12-05: recipe for the two Widevine-era embedded modules (recovered from the .cmd files of the
# #15 build and verified: llvm-strip --strip-debug of the result == the embedded copy, byte for byte).
#   vidc:   src/video-6.18            -> out/widevine-l1-20261204/redwood_msm_vidc.ko
#   qcedev: out/widevine-l1-20261204/qce/src -> out/widevine-l1-20261204/qce/qcedev-bankfix.ko
# Both against O=out/widevine-l1-20261204/build (the #15 Image build dir). Embed with build-embed.sh.
# EXTRA_SYMVERS=<file>: extra symvers for vidc (12-05: out/widevine-l1-20261204/redwood-scm-batch.symvers, the
# redwood_scm_assign_mem_regions export from vmlinux.symvers; Module.symvers itself stays unchanged).
# Usage: tools/build-wv-modules.sh [vidc|qce|all] [suffix]   (suffix: copy results to *-<suffix>.ko too)
set -euo pipefail
P=/home/rava/kernal; R=$P/out/ufs-active-phy-20261201/recovery-src; W=$P/out/widevine-l1-20261204
what=${1:-all}; sfx=${2:-}
inc="-idirafter $P/src/qcom-6.12/include -idirafter $P/src/qcom-6.12/include/uapi"
mk(){ make ARCH=arm64 LLVM=1 BINDGEN=/home/rava/aosp/out/host/linux-x86/bin/bindgen LOCALVERSION="" -C $R O=$W/build -j16 "$@"; }
[ "$(cat $W/build/include/config/kernel.release)" = 6.18.39-4k-g0ad52ee4b5df ] || { echo "bad release"; exit 2; }
if [ $what = vidc ] || [ $what = all ]; then
  mk M=$P/src/video-6.18 ${EXTRA_SYMVERS:+KBUILD_EXTRA_SYMBOLS=$EXTRA_SYMVERS} CONFIG_MSM_VIDC_V4L2=m KCFLAGS="-DCONFIG_MSM_VIDC_V4L2=1 $inc" modules > $W/vidc-build${sfx:+-$sfx}.log 2>&1
  llvm-strip --strip-debug -o $W/redwood_msm_vidc${sfx:+-$sfx}.ko $P/src/video-6.18/msm-vidc.ko
  echo "vidc: $(sha256sum $W/redwood_msm_vidc${sfx:+-$sfx}.ko | cut -c1-16)"
fi
if [ $what = qce ] || [ $what = all ]; then
  mk M=$W/qce/src CONFIG_CRYPTO_DEV_QCEDEV=m KCFLAGS="$inc" modules > $W/qce/build${sfx:+-$sfx}.log 2>&1
  llvm-strip --strip-debug -o $W/qce/qcedev${sfx:+-$sfx}.ko $W/qce/src/qcedev-mod_dlkm.ko
  echo "qcedev: $(sha256sum $W/qce/qcedev${sfx:+-$sfx}.ko | cut -c1-16)"
fi
