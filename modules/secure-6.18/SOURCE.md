Copied from android_kernel_xiaomi_redwood-6.12/techpack/securemsm on 2026-11-13.
Mechanical compile changes only: external Kbuild/trace include roots, timer_container_of and quoted module namespaces. No runtime port or compatibility stubs.
Not in any image or module list. See reports/secure-stack-plan-20261113.md.

2026-11-14: IQSEEComCompat.h / IQSEEComCompatAppLoader.h copied unchanged from src/vajra-5.4/drivers/soc/qcom
(the stock kernel's interface headers; same op ids). shmbridge/qtee_shmbridge_redwood.c is new: qtee_shmbridge API on
mainline qcom_tzmem. virt_to_phys() on bridge buffers replaced by the buffer's own paddr (tzmem memory is remapped).
Kbuild defines CONFIG_QSEECOM_MODULE / CONFIG_QTEE_SHM_BRIDGE for the sources. All five modules link; still not in any
image. mem_buf_* (secure dma-buf ownership) remain the vendor header's error stubs.
