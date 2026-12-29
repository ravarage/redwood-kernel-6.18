MOD_DIR=${MOD_DIR:-/lib/modules}
# The RAM splash can load SDE before the rest of the display stack.
if [ -f "$MOD_DIR/panel_event_notifier.ko" ]; then
    grep -q '^panel_event_notifier .* Live ' /proc/modules ||
        insmod "$MOD_DIR/panel_event_notifier.ko" ||
        grep -q '^panel_event_notifier .* Live ' /proc/modules || exit 1
fi
# ABL identifies the fitted panel in the kernel command line. insmod
# does not pass boot arguments to a module.
set -f
IFS= read -r cmdline < /proc/cmdline || cmdline=
set --
for arg in $cmdline; do
    case "$arg" in
        msm_drm.dsi_display0=*)
            panel=${arg#msm_drm.dsi_display0=}
            case "${panel%%:*}" in
                qcom,mdss_dsi_m20_36_02_0a_dsc_vid|qcom,mdss_dsi_m20_42_0d_0b_dsc_vid)
                    set -- "dsi_display0=$panel"
                    ;;
            esac
            ;;
    esac
done
echo m3o: insmod msm_drm.ko > /dev/kmsg
insmod "$MOD_DIR/msm_drm.ko" "$@"
