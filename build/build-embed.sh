#!/bin/bash
# build daily Image with embedded frpc + bitstream vidc + bankfix qcedev; restores kernel/module afterwards
set -e
R=/home/rava/kernal/out/ufs-active-phy-20261201/recovery-src; W=/home/rava/kernal/out/widevine-l1-20261204
K=/home/rava/kernal/out/sensor-gate-20261204/kernel-source-original; S=/home/rava/kernal/out/sensor-gate-20261204
OUT=$1; cd $R
for f in main.c Makefile redwood_kgsl_blob.S; do cmp -s $K/$f kernel/module/$f || { echo "kernel/module/$f not original"; exit 2; }; done
patch -p1 -s < $S/embed-daily.patch
python3 - <<'PY'
from pathlib import Path
m=Path('kernel/module/main.c'); s=m.read_text()
s=s.replace("extern const u8 redwood_frpc_blob[], redwood_frpc_blob_end[];\n","extern const u8 redwood_frpc_blob[], redwood_frpc_blob_end[];\nextern const u8 redwood_qcedev_blob[], redwood_qcedev_blob_end[];\n",1)
old="""		blob = redwood_frpc_blob;
		n = redwood_frpc_blob_end - redwood_frpc_blob;
	}"""
new=old[:-2]+"""	} else if (pl >= 19 && !strcmp(p + pl - 19, "/qcedev-mod_dlkm.ko")) {
		blob = redwood_qcedev_blob;
		n = redwood_qcedev_blob_end - redwood_qcedev_blob;
	}"""
assert s.count(old)==1; m.write_text(s.replace(old,new))
mk=Path('kernel/module/Makefile'); mk.write_text(mk.read_text()+"$(obj)/redwood_kgsl_blob.o: $(src)/redwood_qcedev_mod_dlkm.ko\n")
S=Path('kernel/module/redwood_kgsl_blob.S'); S.write_text(S.read_text()+"\n\t.balign 8\n\t.globl redwood_qcedev_blob\nredwood_qcedev_blob:\n\t.incbin \"redwood_qcedev_mod_dlkm.ko\"\n\t.globl redwood_qcedev_blob_end\nredwood_qcedev_blob_end:\n")
PY
cp ${FRPC_KO:-$S/dsp/frpc-adsprpc.ko} kernel/module/redwood_frpc_adsprpc.ko
cp ${QCE_KO:-$W/qce/qcedev-bankfix.ko} kernel/module/redwood_qcedev_mod_dlkm.ko
cp ${VIDC_KO:-$W/redwood_msm_vidc.ko} kernel/module/redwood_msm_vidc.ko
rc=0; make ARCH=arm64 LLVM=1 BINDGEN=/home/rava/aosp/out/host/linux-x86/bin/bindgen LOCALVERSION="" -C . O=$W/build -j16 Image > $W/build-$OUT.log 2>&1 || rc=$?
for f in main.c Makefile redwood_kgsl_blob.S; do cp $K/$f kernel/module/$f; done
rm -f kernel/module/redwood_frpc_adsprpc.ko kernel/module/redwood_qcedev_mod_dlkm.ko
cp $W/orig/redwood_msm_vidc.ko.embedded kernel/module/redwood_msm_vidc.ko
[ $rc = 0 ] || { echo BUILD FAILED; tail -20 $W/build-$OUT.log; exit 1; }
cp $W/build/arch/arm64/boot/Image $W/Image-$OUT
H=/home/rava/kernal/out/track123-20261203/hz300-audit
echo release=$(cat $W/build/include/config/kernel.release)
cmp -s $W/build/Module.symvers $H/Module.symvers && echo symvers-same || echo SYMVERS-DIFF
diff -q <(grep -v '^#' $H/.config) <(grep -v '^#' $W/build/.config) >/dev/null && echo config-same || echo CONFIG-DIFF
python3 -c "
img=open('$W/Image-$OUT','rb').read()
for n,f in [('qcedev','${QCE_KO:-$W/qce/qcedev-bankfix.ko}'),('vidc','${VIDC_KO:-$W/redwood_msm_vidc.ko}'),('frpc','${FRPC_KO:-$S/dsp/frpc-adsprpc.ko}')]: print(n, img.find(open(f,'rb').read())>=0)"
