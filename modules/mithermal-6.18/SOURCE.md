mi_thermal_interface.c from android_kernel_xiaomi_redwood-6.12 (Vajra-Neo 6.12) drivers/thermal/, ported to 6.18
on 2026-11-21: panel-event path dropped (redwood DT has no qcom,display-panels), DT node optional (default
VIRTUAL-SENSOR), USB psy name qcom-battmgr-usb, kernfs __parent via rcu_access_pointer (kernfs_get_parent not exported).
Build: tools/build-mithermal-6.18.sh (compile-only), image: MITHERMAL=1 tools/build-redwood-m4.sh.
