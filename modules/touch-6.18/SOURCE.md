Copied 2026-11-14: focaltech_3680/ and xiaomi/ from android_kernel_xiaomi_redwood-6.12/techpack/touch,
panel_event_notifier.c from src/qcom-6.12/drivers/soc/qcom. Only change: the xiaomi_touch.h include path.
Build: tools/build-touch-6.18.sh (compile only; three modules link with no unresolved symbols).
Not in any image and not in the DT: the 6.18 touch node only has the mainline Goodix compatible. A FocalTech
unit is needed to wire and test it (stock node: compatible "goodix,brl-d", "focaltech,3680-spi" + focaltech,* props,
rom-live.dts xiaomi_m20_touch@0). The SDE port must be built with CONFIG_QCOM_PANEL_EVENT_NOTIFIER to send
blank/unblank events to it.
