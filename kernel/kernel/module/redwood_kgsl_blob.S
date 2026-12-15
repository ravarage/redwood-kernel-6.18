/* SPDX-License-Identifier: GPL-2.0 */
/* redwood: fixed msm_kgsl.ko / msm_drm.ko embedded for redwood_kgsl_override=1 */
	.section .rodata.redwood_kgsl, "a"
	.balign 16
	.globl redwood_kgsl_blob
redwood_kgsl_blob:
#ifndef CONFIG_DEVTMPFS
	.incbin "redwood_msm_kgsl.ko"
#endif
	.globl redwood_kgsl_blob_end
redwood_kgsl_blob_end:
	.balign 16
	.globl redwood_drm_blob
redwood_drm_blob:
#ifndef CONFIG_DEVTMPFS
	.incbin "redwood_msm_drm.ko"
#endif
	.globl redwood_drm_blob_end
redwood_drm_blob_end:
	.balign 16
	.globl redwood_vidc_blob
redwood_vidc_blob:
#ifndef CONFIG_DEVTMPFS
	.incbin "redwood_msm_vidc.ko"
#endif
	.globl redwood_vidc_blob_end
redwood_vidc_blob_end:
	.balign 16
	.globl redwood_mithermal_blob
redwood_mithermal_blob:
#ifndef CONFIG_DEVTMPFS
	.incbin "redwood_mi_thermal.ko"
#endif
	.globl redwood_mithermal_blob_end
redwood_mithermal_blob_end:
	.balign 16
	.globl redwood_goodix_blob
redwood_goodix_blob:
#ifndef CONFIG_DEVTMPFS
	.incbin "redwood_goodix_berlin_core.ko"
#endif
	.globl redwood_goodix_blob_end
redwood_goodix_blob_end:
