Copied 2026-11-14 from android_kernel_xiaomi_redwood-6.12/drivers/thermal/qcom (qmi_cooling.c, qmi_sensors.[ch],
thermal_mitigation_device_service_v01.[ch], thermal_sensor_service_v01.[ch]). Changes for 6.18 are in
patches/20261114-thermal-qmi-6.18.patch. Build: tools/build-thermal-6.18.sh (compile only).
Also 2026-11-14: qti_bcl_pmic5.c, qti_bcl_stats.c, qti_bcl_common.h from src/qcom-6.12/drivers/thermal/qcom
(PMIC battery current/voltage limit sensors). Builds only with THERMAL_BCL=1 on the make line
(bcl_pmic5.ko, logs/build-bcl3-20261114.log); no DT nodes, not packed in any image. bcl_soc was not ported.
