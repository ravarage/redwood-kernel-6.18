# m3l: load the display stack (run via /tmp/rootcmd)
MOD_DIR=${MOD_DIR:-/lib/modules}
echo m3l: insmod dispcc-sc7280.ko > /dev/kmsg; insmod "$MOD_DIR/dispcc-sc7280.ko" || echo m3l: insmod dispcc-sc7280.ko failed $? > /dev/kmsg
echo m3l: insmod gpi.ko > /dev/kmsg; insmod "$MOD_DIR/gpi.ko" || echo m3l: insmod gpi.ko failed $? > /dev/kmsg
echo m3l: insmod spi-geni-qcom.ko > /dev/kmsg; insmod "$MOD_DIR/spi-geni-qcom.ko" || echo m3l: insmod spi-geni-qcom.ko failed $? > /dev/kmsg
echo m3l: insmod goodix_berlin_core.ko > /dev/kmsg; insmod "$MOD_DIR/goodix_berlin_core.ko" || echo m3l: insmod goodix_berlin_core.ko failed $? > /dev/kmsg
echo m3l: insmod goodix_berlin_spi.ko > /dev/kmsg; insmod "$MOD_DIR/goodix_berlin_spi.ko" || echo m3l: insmod goodix_berlin_spi.ko failed $? > /dev/kmsg
echo m3l: insmod pdr_interface.ko > /dev/kmsg; insmod "$MOD_DIR/pdr_interface.ko" || echo m3l: insmod pdr_interface.ko failed $? > /dev/kmsg
echo m3l: insmod pmic_glink.ko > /dev/kmsg; insmod "$MOD_DIR/pmic_glink.ko" || echo m3l: insmod pmic_glink.ko failed $? > /dev/kmsg
echo m3l: insmod qcom_battmgr.ko > /dev/kmsg; insmod "$MOD_DIR/qcom_battmgr.ko" xm_legacy_usb_name=1 xm_legacy_battery_name=1 xm_auth_enable=1 xm_fastchg_enable=1 xm_fastchg_max_s=3600 xm_usb_uevent=1 || echo m3l: insmod qcom_battmgr.ko failed $? > /dev/kmsg
echo m3l: insmod aux-hpd-bridge.ko > /dev/kmsg; insmod "$MOD_DIR/aux-hpd-bridge.ko" || echo m3l: insmod aux-hpd-bridge.ko failed $? > /dev/kmsg
echo m3l: insmod pmic_glink_altmode.ko > /dev/kmsg; insmod "$MOD_DIR/pmic_glink_altmode.ko" || echo m3l: insmod pmic_glink_altmode.ko failed $? > /dev/kmsg
echo m3l: insmod ucsi_glink.ko > /dev/kmsg; insmod "$MOD_DIR/ucsi_glink.ko" || echo m3l: insmod ucsi_glink.ko failed $? > /dev/kmsg
echo m3l: insmod i2c-qcom-geni.ko > /dev/kmsg; insmod "$MOD_DIR/i2c-qcom-geni.ko" || echo m3l: insmod i2c-qcom-geni.ko failed $? > /dev/kmsg
echo m3l: insmod redwood-genpd-regulator.ko > /dev/kmsg; insmod "$MOD_DIR/redwood-genpd-regulator.ko" || echo m3l: insmod redwood-genpd-regulator.ko failed $? > /dev/kmsg
grep -q '^panel_event_notifier .* Live ' /proc/modules || insmod "$MOD_DIR/panel_event_notifier.ko" || grep -q '^panel_event_notifier .* Live ' /proc/modules || exit 1
echo m3l: insmod xiaomi_touch.ko > /dev/kmsg; insmod "$MOD_DIR/xiaomi_touch.ko" || echo m3l: insmod xiaomi_touch.ko failed $? > /dev/kmsg
echo m3l: insmod focaltech_touch.ko > /dev/kmsg; insmod "$MOD_DIR/focaltech_touch.ko" || echo m3l: insmod focaltech_touch.ko failed $? > /dev/kmsg
echo m3l: insmod redwood_tz_qup.ko > /dev/kmsg; insmod "$MOD_DIR/redwood_tz_qup.ko" || echo m3l: insmod redwood_tz_qup.ko failed $? > /dev/kmsg
echo m3l: insmod rq_stats.ko > /dev/kmsg; insmod "$MOD_DIR/rq_stats.ko" || echo m3l: insmod rq_stats.ko failed $? > /dev/kmsg
echo m3l: insmod mi_thermal_interface.ko > /dev/kmsg; insmod "$MOD_DIR/mi_thermal_interface.ko" || echo m3l: insmod mi_thermal_interface.ko failed $? > /dev/kmsg
echo m3l: insmod goodix_fp.ko > /dev/kmsg; insmod "$MOD_DIR/goodix_fp.ko" || echo m3l: insmod goodix_fp.ko failed $? > /dev/kmsg
echo m3l: insmod xiaomi_fp.ko > /dev/kmsg; insmod "$MOD_DIR/xiaomi_fp.ko" || echo m3l: insmod xiaomi_fp.ko failed $? > /dev/kmsg
(
echo m4a: insmod q6_pdr_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/q6_pdr_dlkm.ko" || echo m4a: insmod q6_pdr_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod q6_notifier_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/q6_notifier_dlkm.ko" || echo m4a: insmod q6_notifier_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod snd_event_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/snd_event_dlkm.ko" || echo m4a: insmod snd_event_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod apr_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/apr_dlkm.ko" || echo m4a: insmod apr_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod q6_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/q6_dlkm.ko" || echo m4a: insmod q6_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod aw882xx_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/aw882xx_dlkm.ko" || echo m4a: insmod aw882xx_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod platform_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/platform_dlkm.ko" || echo m4a: insmod platform_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod swr_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/swr_dlkm.ko" || echo m4a: insmod swr_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod swr_ctrl_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/swr_ctrl_dlkm.ko" || echo m4a: insmod swr_ctrl_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod wcd_core_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/wcd_core_dlkm.ko" || echo m4a: insmod wcd_core_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod wcd9xxx_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/wcd9xxx_dlkm.ko" || echo m4a: insmod wcd9xxx_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod pinctrl_lpi_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/pinctrl_lpi_dlkm.ko" || echo m4a: insmod pinctrl_lpi_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod mbhc_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/mbhc_dlkm.ko" || echo m4a: insmod mbhc_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod stub_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/stub_dlkm.ko" || echo m4a: insmod stub_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod bolero_cdc_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/bolero_cdc_dlkm.ko" || echo m4a: insmod bolero_cdc_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod va_macro_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/va_macro_dlkm.ko" || echo m4a: insmod va_macro_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod rx_macro_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/rx_macro_dlkm.ko" || echo m4a: insmod rx_macro_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod tx_macro_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/tx_macro_dlkm.ko" || echo m4a: insmod tx_macro_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod wcd938x_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/wcd938x_dlkm.ko" || echo m4a: insmod wcd938x_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod wcd938x_slave_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/wcd938x_slave_dlkm.ko" || echo m4a: insmod wcd938x_slave_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod wcd937x_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/wcd937x_dlkm.ko" || echo m4a: insmod wcd937x_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod wsa883x_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/wsa883x_dlkm.ko" || echo m4a: insmod wsa883x_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod machine_dlkm.ko > /dev/kmsg; insmod "$MOD_DIR/machine_dlkm.ko" || echo m4a: insmod machine_dlkm.ko failed $? > /dev/kmsg
echo m4a: insmod frpc-adsprpc.ko > /dev/kmsg; insmod "$MOD_DIR/frpc-adsprpc.ko" || echo m4a: insmod frpc-adsprpc.ko failed $? > /dev/kmsg
echo m4a: insmod gsim.ko > /dev/kmsg; insmod "$MOD_DIR/gsim.ko" || echo m4a: insmod gsim.ko failed $? > /dev/kmsg
echo m4a: insmod rmnet_mem.ko > /dev/kmsg; insmod "$MOD_DIR/rmnet_mem.ko" || echo m4a: insmod rmnet_mem.ko failed $? > /dev/kmsg
echo m4a: insmod ipam.ko > /dev/kmsg; insmod "$MOD_DIR/ipam.ko" || echo m4a: insmod ipam.ko failed $? > /dev/kmsg
echo m4a: insmod ipanetm.ko > /dev/kmsg; insmod "$MOD_DIR/ipanetm.ko" || echo m4a: insmod ipanetm.ko failed $? > /dev/kmsg
echo m4a: insmod rmnet_ctl.ko > /dev/kmsg; insmod "$MOD_DIR/rmnet_ctl.ko" || echo m4a: insmod rmnet_ctl.ko failed $? > /dev/kmsg
echo m4a: insmod rmnet_core.ko > /dev/kmsg; insmod "$MOD_DIR/rmnet_core.ko" || echo m4a: insmod rmnet_core.ko failed $? > /dev/kmsg
echo m4a: insmod btpower.ko > /dev/kmsg; insmod "$MOD_DIR/btpower.ko" || echo m4a: insmod btpower.ko failed $? > /dev/kmsg
echo m4a: insmod msm-vidc.ko > /dev/kmsg; insmod "$MOD_DIR/msm-vidc.ko" || echo m4a: insmod msm-vidc.ko failed $? > /dev/kmsg
echo m4a: insmod camera.ko > /dev/kmsg; insmod "$MOD_DIR/camera.ko" || echo m4a: insmod camera.ko failed $? > /dev/kmsg
echo m4a: insmod qti_qmi_cdev.ko > /dev/kmsg; insmod "$MOD_DIR/qti_qmi_cdev.ko" || echo m4a: insmod qti_qmi_cdev.ko failed $? > /dev/kmsg
echo m4a: insmod qti_qmi_sensor.ko > /dev/kmsg; insmod "$MOD_DIR/qti_qmi_sensor.ko" || echo m4a: insmod qti_qmi_sensor.ko failed $? > /dev/kmsg
echo m4a: all audio modules loaded > /dev/kmsg
) &
echo m3l: display modules loaded > /dev/kmsg
