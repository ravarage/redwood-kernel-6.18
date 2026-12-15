#!/usr/bin/env bash
# Compile-only build. Never loads modules, packages an image, or accesses a phone.
# Since 2026-11-14 all five modules link (strict modpost) against a kernel that has
# patches/20261114-scm-securemsm-entry-points.patch. Runtime use needs owner approval
# (reports/secure-stack-plan-20261113.md).
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
case "${SECURE_SMCINVOKE:-1}" in
    0) smc_config=n ;;
    1) smc_config=m ;;
    *) echo "SECURE_SMCINVOKE must be 0 or 1" >&2; exit 2 ;;
esac
# These external objects can survive a switch between tzmem modes.
# Rebuild them against the active kernel configuration.
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/secure-6.18" \
    ARCH=arm64 LLVM=1 clean
make -C "${KSRC:-$P/src/ack-6.18}" O="${KOUT:-$P/out/redwood-m4/kernel}" M="$P/src/secure-6.18" \
    ARCH=arm64 LLVM=1 -j8 -k \
    CONFIG_QSEECOM=m CONFIG_QCOM_SMCINVOKE="$smc_config" CONFIG_CRYPTO_DEV_QCEDEV=m \
    KCFLAGS="-idirafter $P/src/qcom-6.12/include -idirafter $P/src/qcom-6.12/include/uapi" \
    modules
