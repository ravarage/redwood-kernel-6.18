/* SPDX-License-Identifier: GPL-2.0 */
/*
 * redwood: modules embedded in the Image, used instead of the ROM's file of the same
 * name below /redwood_618/ (see redwood_module_swap() in main.c). One line per module;
 * the file is kernel/module/redwood/<name>. The Makefile reads the names from here too.
 */
RW_MODULE(btpower, "btpower.ko")
RW_MODULE(camera, "camera.ko")
RW_MODULE(focaltech_touch, "focaltech_touch.ko")
RW_MODULE(frpc_adsprpc, "frpc-adsprpc.ko")
RW_MODULE(goodix_berlin_core, "goodix_berlin_core.ko")
RW_MODULE(goodix_berlin_spi, "goodix_berlin_spi.ko")
RW_MODULE(gsim, "gsim.ko")
RW_MODULE(ipam, "ipam.ko")
RW_MODULE(mi_thermal_interface, "mi_thermal_interface.ko")
RW_MODULE(msm_drm, "msm_drm.ko")
RW_MODULE(msm_kgsl, "msm_kgsl.ko")
RW_MODULE(msm_vidc, "msm-vidc.ko")
RW_MODULE(platform_dlkm, "platform_dlkm.ko")
RW_MODULE(q6_dlkm, "q6_dlkm.ko")
RW_MODULE(qcedev_mod_dlkm, "qcedev-mod_dlkm.ko")
RW_MODULE(qcom_battmgr, "qcom_battmgr.ko")
RW_MODULE(qseecom_dlkm, "qseecom_dlkm.ko")
RW_MODULE(qtee_shmbridge_redwood, "qtee_shmbridge_redwood.ko")
RW_MODULE(smcinvoke_dlkm, "smcinvoke_dlkm.ko")
