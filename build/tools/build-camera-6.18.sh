#!/usr/bin/env bash
# Out-of-tree build of the downstream camera driver (src/camera-6.18 = Vajra-Neo 6.12 techpack/camera, CamX KMD)
# against out/redwood-m4/kernel (run tools/build-redwood-m4.sh first). -> camera.ko. Compile only, no phone access.
set -uo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
D="$P/src/camera-6.18"
# The flash objects did not rebuild when CONFIG_LEDS_QTI_FLASH changed (2026-11-14): camera.ko then had no
# qti_flash_led_* calls. Always rebuild that directory.
find "$D/drivers/cam_sensor_module/cam_flash" \( -name '*.o' -o -name '.*.cmd' \) -delete
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$D" ARCH=arm64 LLVM=1 -j16 -k \
  CONFIG_SPECTRA_CAMERA=m \
  KCFLAGS="-idirafter $P/src/qcom-6.12/include -idirafter $P/src/qcom-6.12/include/uapi ${CAM_KCFLAGS:-}" \
  KBUILD_MODPOST_WARN=1 modules
find "$D" -name '*.ko' | sort
