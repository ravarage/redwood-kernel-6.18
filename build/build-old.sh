#!/bin/bash
# build-old.sh <110|111|113|115|117|118>: how the Images before #119 were built on the original machine (its paths).
# These builds differ only in the touch module they embed. For the current kernel use build-image.sh.
set -euo pipefail
NO=${1:-}
case "$NO" in
110) GOODIX_KO=touch-edge-20261215/goodix-edge2-s.ko ;;
111) GOODIX_KO=touch-edge-20261215/goodix-jump-s.ko ;;
113) GOODIX_KO=touch-reset-20261215/goodix-burst-s.ko ;;
115) GOODIX_KO=touch-cfg-20261215/goodix-cfg-s.ko ;;
117) GOODIX_KO=touch117-20261216/goodix-117.ko ;;
118) GOODIX_KO=touch117-20261216/goodix-118.ko ;;
*) sed -n '2,3s/^# //p' "$0"; exit 1 ;;
esac
GOODIX_KO=/home/rava/kernal/out/$GOODIX_KO
. /home/rava/kernal/tools/toolchain-clang-23.1.5/env.sh

R=/home/rava/kernal/out/ufs-active-phy-20261201/recovery-src
W=/home/rava/kernal/out/widevine-l1-20261204
K=/home/rava/kernal/out/sensor-gate-20261204/kernel-source-original
S=/home/rava/kernal/out/sensor-gate-20261204
P=/home/rava/kernal/out/pmring-20261209

FRPC_KO="/home/rava/kernal/out/sensor-param-20261205/frpc-gate0.ko"
QCE_KO="$W/qce/qcedev-quiet2.ko"
VIDC_KO="$W/redwood_msm_vidc-cpbatch.ko"
IPAM_KO="/home/rava/kernal/out/inet-fixes-20261212/new/ipam.ko"
BT_KO="/home/rava/kernal/out/inet-fixes-20261212/new/btpower.ko"
GSIM_KO="$P/gsim-pmring2.ko"
PLAT_KO="/home/rava/kernal/out/resume-fixes-20261211/platform_dlkm-vsid.ko"
Q6_KO="/home/rava/kernal/out/resume-fixes-20261211/q6_dlkm-75.ko"

cd "$R"
for f in main.c Makefile redwood_kgsl_blob.S; do
	cmp -s "$K/$f" "kernel/module/$f" || { echo "kernel/module/$f not original"; exit 2; }
done

cleanup() {
	for f in main.c Makefile redwood_kgsl_blob.S; do
		cp "$K/$f" "$R/kernel/module/$f"
	done
	rm -f "$R/kernel/module/redwood_frpc_adsprpc.ko" \
	      "$R/kernel/module/redwood_qcedev_mod_dlkm.ko" \
	      "$R/kernel/module/redwood_ipam.ko" \
	      "$R/kernel/module/redwood_btpower.ko" \
	      "$R/kernel/module/redwood_gsim.ko" "$R/kernel/module/redwood_platform_dlkm.ko" "$R/kernel/module/redwood_q6_dlkm.ko"
	rm -f "$R/kernel/module/redwood_goodix_berlin_spi.ko" "$R/kernel/module/redwood_shmbridge.ko" "$R/kernel/module/redwood_smcinvoke.ko" "$R/kernel/module/redwood_battmgr.ko" "$R/kernel/module/redwood_fts.ko" "$R/kernel/module/redwood_camera.ko"
	cp "$W/orig/redwood_msm_vidc.ko.embedded" "$R/kernel/module/redwood_msm_vidc.ko"
}
trap cleanup EXIT

patch -p1 -s < "$S/embed-daily.patch"
python3 - <<'PY'
from pathlib import Path
m = Path('kernel/module/main.c')
s = m.read_text()
s = s.replace(
    "extern const u8 redwood_frpc_blob[], redwood_frpc_blob_end[];\n",
    "extern const u8 redwood_frpc_blob[], redwood_frpc_blob_end[];\n"
    "extern const u8 redwood_qcedev_blob[], redwood_qcedev_blob_end[];\n"
    "extern const u8 redwood_ipam_blob[], redwood_ipam_blob_end[];\n"
    "extern const u8 redwood_btpower_blob[], redwood_btpower_blob_end[];\n"
    "extern const u8 redwood_gsim_blob[], redwood_gsim_blob_end[];\n"
    "extern const u8 redwood_platform_blob[], redwood_platform_blob_end[];\n"
    "extern const u8 redwood_q6_blob[], redwood_q6_blob_end[];\n",
    1,
)
old = """\t\tblob = redwood_frpc_blob;
\t\tn = redwood_frpc_blob_end - redwood_frpc_blob;
\t}"""
new = old[:-2] + """\t} else if (pl >= 19 && !strcmp(p + pl - 19, "/qcedev-mod_dlkm.ko")) {
\t\tblob = redwood_qcedev_blob;
\t\tn = redwood_qcedev_blob_end - redwood_qcedev_blob;
\t} else if (pl >= 8 && !strcmp(p + pl - 8, "/ipam.ko")) {
\t\tblob = redwood_ipam_blob;
\t\tn = redwood_ipam_blob_end - redwood_ipam_blob;
\t} else if (pl >= 11 && !strcmp(p + pl - 11, "/btpower.ko")) {
\t\tblob = redwood_btpower_blob;
\t\tn = redwood_btpower_blob_end - redwood_btpower_blob;
\t} else if (pl >= 8 && !strcmp(p + pl - 8, "/gsim.ko")) {
\t\tblob = redwood_gsim_blob;
\t\tn = redwood_gsim_blob_end - redwood_gsim_blob;
\t} else if (pl >= 17 && !strcmp(p + pl - 17, "/platform_dlkm.ko")) {
\t\tblob = redwood_platform_blob;
\t\tn = redwood_platform_blob_end - redwood_platform_blob;
\t} else if (pl >= 11 && !strcmp(p + pl - 11, "/q6_dlkm.ko")) {
\t\tblob = redwood_q6_blob;
\t\tn = redwood_q6_blob_end - redwood_q6_blob;
\t}"""
assert s.count(old) == 1
m.write_text(s.replace(old, new))

mk = Path('kernel/module/Makefile')
mk.write_text(
    mk.read_text()
    + "$(obj)/redwood_kgsl_blob.o: $(src)/redwood_qcedev_mod_dlkm.ko "
      "$(src)/redwood_ipam.ko $(src)/redwood_btpower.ko $(src)/redwood_gsim.ko $(src)/redwood_platform_dlkm.ko $(src)/redwood_q6_dlkm.ko\n"
)

sb = Path('kernel/module/redwood_kgsl_blob.S')
sb.write_text(
    sb.read_text()
    + "\n\t.balign 8\n\t.globl redwood_qcedev_blob\nredwood_qcedev_blob:\n"
      "\t.incbin \"redwood_qcedev_mod_dlkm.ko\"\n"
      "\t.globl redwood_qcedev_blob_end\nredwood_qcedev_blob_end:\n"
      "\n\t.balign 8\n\t.globl redwood_ipam_blob\nredwood_ipam_blob:\n"
      "\t.incbin \"redwood_ipam.ko\"\n"
      "\t.globl redwood_ipam_blob_end\nredwood_ipam_blob_end:\n"
      "\n\t.balign 8\n\t.globl redwood_btpower_blob\nredwood_btpower_blob:\n"
      "\t.incbin \"redwood_btpower.ko\"\n"
      "\t.globl redwood_btpower_blob_end\nredwood_btpower_blob_end:\n"
      "\n\t.balign 8\n\t.globl redwood_gsim_blob\nredwood_gsim_blob:\n"
      "\t.incbin \"redwood_gsim.ko\"\n"
      "\t.globl redwood_gsim_blob_end\nredwood_gsim_blob_end:\n"
      "\n\t.balign 8\n\t.globl redwood_platform_blob\nredwood_platform_blob:\n"
      "\t.incbin \"redwood_platform_dlkm.ko\"\n"
      "\t.globl redwood_platform_blob_end\nredwood_platform_blob_end:\n"
      "\n\t.balign 8\n\t.globl redwood_q6_blob\nredwood_q6_blob:\n"
      "\t.incbin \"redwood_q6_dlkm.ko\"\n"
      "\t.globl redwood_q6_blob_end\nredwood_q6_blob_end:\n"
)
PY

cp "$FRPC_KO" kernel/module/redwood_frpc_adsprpc.ko
cp "$QCE_KO"  kernel/module/redwood_qcedev_mod_dlkm.ko
cp "$VIDC_KO" kernel/module/redwood_msm_vidc.ko
cp "$IPAM_KO" kernel/module/redwood_ipam.ko
cp "$BT_KO"   kernel/module/redwood_btpower.ko
cp "$GSIM_KO" kernel/module/redwood_gsim.ko
cp "$PLAT_KO" kernel/module/redwood_platform_dlkm.ko
cp "$Q6_KO" kernel/module/redwood_q6_dlkm.ko

cp "$GOODIX_KO" kernel/module/redwood_goodix_berlin_core.ko
cp "/home/rava/kernal/out/goodix-powercycle-20261209/goodix-spi-embedded.ko" kernel/module/redwood_goodix_berlin_spi.ko
python3 - <<'PATCH'
from pathlib import Path
p=Path('kernel/module/main.c')
s=p.read_text()
a='extern const u8 redwood_goodix_blob[], redwood_goodix_blob_end[];'
assert s.count(a)==1
s=s.replace(a,a+'\nextern const u8 redwood_goodix_spi_blob[], redwood_goodix_spi_blob_end[];')
a='\t\tn = redwood_goodix_blob_end - redwood_goodix_blob;'
assert s.count(a)==1
s=s.replace(a,a+ '\n\t} else if (pl >= 21 && !strcmp(p + pl - 21, "/goodix_berlin_spi.ko")) {\n\t\tblob = redwood_goodix_spi_blob;\n\t\tn = redwood_goodix_spi_blob_end - redwood_goodix_spi_blob;')
p.write_text(s)
with Path('kernel/module/Makefile').open('a') as f:
    f.write('$(obj)/redwood_kgsl_blob.o: $(src)/redwood_goodix_berlin_spi.ko\n')
with Path('kernel/module/redwood_kgsl_blob.S').open('a') as f:
    f.write('\n\t.balign 8\n\t.globl redwood_goodix_spi_blob\nredwood_goodix_spi_blob:\n\t.incbin "redwood_goodix_berlin_spi.ko"\n\t.globl redwood_goodix_spi_blob_end\nredwood_goodix_spi_blob_end:\n')
PATCH

# redwood #62: eSE = shmbridge cacheable + dcache maintenance, smcinvoke clean/inval around every SMC (FINDINGS 2026-12-11)
cp "/home/rava/kernal/out/resume-fixes-20261211/shmbridge-eexist.ko" kernel/module/redwood_shmbridge.ko
cp "/home/rava/kernal/out/resume-fixes-20261211/smcinvoke-eexist.ko" kernel/module/redwood_smcinvoke.ko
python3 - <<'SHM'
from pathlib import Path
p=Path('kernel/module/main.c'); s=p.read_text()
a='extern const u8 redwood_goodix_spi_blob[], redwood_goodix_spi_blob_end[];'
assert s.count(a)==1
s=s.replace(a,a+'\nextern const u8 redwood_shmbridge_blob[], redwood_shmbridge_blob_end[];\nextern const u8 redwood_smcinvoke_blob[], redwood_smcinvoke_blob_end[];')
a='\t\tn = redwood_goodix_spi_blob_end - redwood_goodix_spi_blob;'
assert s.count(a)==1
s=s.replace(a,a+'\n\t} else if (pl >= 26 && !strcmp(p + pl - 26, "/qtee_shmbridge_redwood.ko")) {\n\t\tblob = redwood_shmbridge_blob;\n\t\tn = redwood_shmbridge_blob_end - redwood_shmbridge_blob;\n\t} else if (pl >= 18 && !strcmp(p + pl - 18, "/smcinvoke_dlkm.ko")) {\n\t\tblob = redwood_smcinvoke_blob;\n\t\tn = redwood_smcinvoke_blob_end - redwood_smcinvoke_blob;')
p.write_text(s)
with Path('kernel/module/Makefile').open('a') as f:
    f.write('$(obj)/redwood_kgsl_blob.o: $(src)/redwood_shmbridge.ko $(src)/redwood_smcinvoke.ko\n')
with Path('kernel/module/redwood_kgsl_blob.S').open('a') as f:
    for n in ('shmbridge','smcinvoke'):
        f.write('\n\t.balign 8\n\t.globl redwood_%s_blob\nredwood_%s_blob:\n\t.incbin "redwood_%s.ko"\n\t.globl redwood_%s_blob_end\nredwood_%s_blob_end:\n' % (n,n,n,n,n))
SHM

# redwood #81: battery percent from the fuel gauge (FINDINGS 2026-12-12)
cp "/home/rava/kernal/out/fastchg-rearm-20261215/battmgr-rearm.ko" kernel/module/redwood_battmgr.ko
python3 - <<'BAT'
from pathlib import Path
p=Path('kernel/module/main.c'); s=p.read_text()
a='extern const u8 redwood_smcinvoke_blob[], redwood_smcinvoke_blob_end[];'
assert s.count(a)==1
s=s.replace(a,a+'\nextern const u8 redwood_battmgr_blob[], redwood_battmgr_blob_end[];')
a='\t\tn = redwood_smcinvoke_blob_end - redwood_smcinvoke_blob;'
assert s.count(a)==1
s=s.replace(a,a+'\n\t} else if (pl >= 16 && !strcmp(p + pl - 16, "/qcom_battmgr.ko")) {\n\t\tblob = redwood_battmgr_blob;\n\t\tn = redwood_battmgr_blob_end - redwood_battmgr_blob;')
p.write_text(s)
with Path('kernel/module/Makefile').open('a') as f:
    f.write('$(obj)/redwood_kgsl_blob.o: $(src)/redwood_battmgr.ko\n')
with Path('kernel/module/redwood_kgsl_blob.S').open('a') as f:
    f.write('\n\t.balign 8\n\t.globl redwood_battmgr_blob\nredwood_battmgr_blob:\n\t.incbin "redwood_battmgr.ko"\n\t.globl redwood_battmgr_blob_end\nredwood_battmgr_blob_end:\n')
BAT

# redwood #84: FocalTech touch with the frozen-workqueue suspend fix (FINDINGS 2026-12-12)
cp "/home/rava/kernal/out/fts-review-20261212/focaltech_touch.ko" kernel/module/redwood_fts.ko
python3 - <<'FTS'
from pathlib import Path
p=Path('kernel/module/main.c'); s=p.read_text()
a='extern const u8 redwood_battmgr_blob[], redwood_battmgr_blob_end[];'
assert s.count(a)==1
s=s.replace(a,a+'\nextern const u8 redwood_fts_blob[], redwood_fts_blob_end[];')
a='\t\tn = redwood_battmgr_blob_end - redwood_battmgr_blob;'
assert s.count(a)==1
s=s.replace(a,a+'\n\t} else if (pl >= 19 && !strcmp(p + pl - 19, "/focaltech_touch.ko")) {\n\t\tblob = redwood_fts_blob;\n\t\tn = redwood_fts_blob_end - redwood_fts_blob;')
p.write_text(s)
with Path('kernel/module/Makefile').open('a') as f:
    f.write('$(obj)/redwood_kgsl_blob.o: $(src)/redwood_fts.ko\n')
with Path('kernel/module/redwood_kgsl_blob.S').open('a') as f:
    f.write('\n\t.balign 8\n\t.globl redwood_fts_blob\nredwood_fts_blob:\n\t.incbin "redwood_fts.ko"\n\t.globl redwood_fts_blob_end\nredwood_fts_blob_end:\n')
FTS

# redwood #90: camera with the CCI bounds fix and workq timestamp (FINDINGS 2026-12-12)
cp "/home/rava/kernal/out/clean-boot-20261212/camera.ko" kernel/module/redwood_camera.ko
python3 - <<'CAM'
from pathlib import Path
p=Path('kernel/module/main.c'); s=p.read_text()
a='extern const u8 redwood_fts_blob[], redwood_fts_blob_end[];'
assert s.count(a)==1
s=s.replace(a,a+'\nextern const u8 redwood_camera_blob[], redwood_camera_blob_end[];')
a='\t\tn = redwood_fts_blob_end - redwood_fts_blob;'
assert s.count(a)==1
s=s.replace(a,a+'\n\t} else if (pl >= 10 && !strcmp(p + pl - 10, "/camera.ko")) {\n\t\tblob = redwood_camera_blob;\n\t\tn = redwood_camera_blob_end - redwood_camera_blob;')
p.write_text(s)
with Path('kernel/module/Makefile').open('a') as f:
    f.write('$(obj)/redwood_kgsl_blob.o: $(src)/redwood_camera.ko\n')
with Path('kernel/module/redwood_kgsl_blob.S').open('a') as f:
    f.write('\n\t.balign 8\n\t.globl redwood_camera_blob\nredwood_camera_blob:\n\t.incbin "redwood_camera.ko"\n\t.globl redwood_camera_blob_end\nredwood_camera_blob_end:\n')
CAM

KBUILD_BUILD_VERSION=$NO make ARCH=arm64 LLVM=1 BINDGEN=/home/rava/aosp/out/host/linux-x86/bin/bindgen LOCALVERSION="" \
    -C . O="$W/build" -j16 Image > "/home/rava/kernal/out/resume-fixes-20261211/build-image.log" 2>&1

cp "$W/build/arch/arm64/boot/Image" "/home/rava/kernal/out/resume-fixes-20261211/Image-$NO"

H=/home/rava/kernal/out/track123-20261203/hz300-audit
echo "release=$(cat "$W/build/include/config/kernel.release")"
echo "config_diff=$(diff -q <(grep -v '^#' "$H/.config") <(grep -v '^#' "$W/build/.config") >/dev/null && echo same || echo DIFF)"
python3 - <<PY
from pathlib import Path
img = Path("/home/rava/kernal/out/resume-fixes-20261211/Image-$NO").read_bytes()
assert b"msm_venc_clamp_rate_q16" in img, "vidc without the encoder clamp (lost in #53-#85)"
blobs = [
    ("qcedev", "$QCE_KO"),
    ("vidc", "$VIDC_KO"),
    ("frpc", "$FRPC_KO"),
    ("shmbridge", "/home/rava/kernal/out/resume-fixes-20261211/shmbridge-eexist.ko"),
    ("smcinvoke", "/home/rava/kernal/out/resume-fixes-20261211/smcinvoke-eexist.ko"),
    ("battmgr", "/home/rava/kernal/out/fastchg-rearm-20261215/battmgr-rearm.ko"),
    ("focaltech", "/home/rava/kernal/out/fts-review-20261212/focaltech_touch.ko"),
    ("camera", "/home/rava/kernal/out/clean-boot-20261212/camera.ko"),
    ("ipam", "$IPAM_KO"),
    ("btpower", "$BT_KO"),
    ("gsim", "$GSIM_KO"),
    ("platform", "$PLAT_KO"),
    ("q6", "$Q6_KO"),
]
for n, f in blobs:
    ok = img.find(Path(f).read_bytes()) >= 0
    print(f"blob_{n}={ok}")
    assert ok
PY
