MOD_DIR=${MOD_DIR:-/lib/modules}
grep -q '^redwood_genpd_regulator ' /proc/modules || { echo m3n: insmod redwood-genpd-regulator.ko > /dev/kmsg; insmod "$MOD_DIR/redwood-genpd-regulator.ko"; }
echo m3n: insmod msm_kgsl.ko > /dev/kmsg; insmod "$MOD_DIR/msm_kgsl.ko"
