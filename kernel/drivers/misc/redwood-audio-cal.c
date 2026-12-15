// SPDX-License-Identifier: GPL-2.0
/*
 * redwood m4-cal: /dev/msm_audio_cal stand-in (phase 1) for the QTI audio HAL
 *
 * With the voice stub (redwood-voice-stub.c) answering the "CVD Version"
 * read, libacdbloader proceeds to acdb_loader_init_v4 and opens
 * /dev/msm_audio_cal. Without the node that init fails and the vendor
 * cleanup (acdb_loader_deallocate_ACDB on a NULL handle) keeps audio.service
 * in its boot SEGV loop (reports/audio-kernel-ifaces.md 5.2).
 *
 * Stock reference: src/audio-6.0/dsp/audio_calibration.c. The uapi is copied
 * verbatim to redwood-audio-cal-uapi.h and the header validation below
 * mirrors its audio_cal_shared_ioctl: size in [sizeof(audio_cal_basic),
 * MAX_IOCTL_CMD_SIZE], cal_type in range, cal_type_size in
 * [sizeof(audio_cal_type_basic), get_user_cal_type_size(cal_type)],
 * buffer_number >= 0 and cal_type_size + hdr within the user buffer.
 * Phase 1 accepts and ignores every payload and returns 0: no calibration
 * reaches the ADSP, which then runs at firmware defaults (boot unblock).
 *
 * The audio HAL is 32-bit (audio.service is arm32), so the stock compat
 * ioctl table is reproduced: a 32-bit process encodes sizeof(void *) = 4
 * in the ioctl command while this 64-bit kernel registers 8, and the
 * *_32 commands (compat_uptr_t) carry the 32-bit encoding. Payload structs
 * are ABI-neutral: every member of the uapi is a fixed-width __u8/__u16/
 * __u32/__u64/__s32 (verified with -m32/-m64 offsetof/sizeof compiles;
 * only the ioctl encoding differs), so the raw copies are valid for both
 * ABIs without per-struct conversion.
 */
#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/compat.h>

#include "redwood-audio-cal-uapi.h"

/* stock dsp/audio_cal_utils.c get_user_cal_type_size() */
static size_t cal_type_max_size(int32_t cal_type)
{
	size_t size = 0;

	switch (cal_type) {
	case CVP_VOC_RX_TOPOLOGY_CAL_TYPE:
	case CVP_VOC_TX_TOPOLOGY_CAL_TYPE:
		size = sizeof(struct audio_cal_type_voc_top);
		break;
	case CVP_VOCPROC_STATIC_CAL_TYPE:
		size = sizeof(struct audio_cal_type_vocproc);
		break;
	case CVP_VOCPROC_DYNAMIC_CAL_TYPE:
		size = sizeof(struct audio_cal_type_vocvol);
		break;
	case CVS_VOCSTRM_STATIC_CAL_TYPE:
		size = sizeof(struct audio_cal_type_basic);
		break;
	case CVP_VOCDEV_CFG_CAL_TYPE:
		size = sizeof(struct audio_cal_type_vocdev_cfg);
		break;
	case CVP_VOCPROC_STATIC_COL_CAL_TYPE:
	case CVP_VOCPROC_DYNAMIC_COL_CAL_TYPE:
	case CVS_VOCSTRM_STATIC_COL_CAL_TYPE:
		size = sizeof(struct audio_cal_type_voc_col);
		break;
	case ADM_TOPOLOGY_CAL_TYPE:
	case ADM_LSM_TOPOLOGY_CAL_TYPE:
		size = sizeof(struct audio_cal_type_adm_top);
		break;
	case ADM_CUST_TOPOLOGY_CAL_TYPE:
	case CORE_CUSTOM_TOPOLOGIES_CAL_TYPE:
		size = sizeof(struct audio_cal_type_basic);
		break;
	case ADM_AUDPROC_CAL_TYPE:
	case ADM_LSM_AUDPROC_CAL_TYPE:
	case ADM_LSM_AUDPROC_PERSISTENT_CAL_TYPE:
	case ADM_AUDPROC_PERSISTENT_CAL_TYPE:
		size = sizeof(struct audio_cal_type_audproc);
		break;
	case ADM_AUDVOL_CAL_TYPE:
	case ADM_RTAC_AUDVOL_CAL_TYPE:
		size = sizeof(struct audio_cal_type_audvol);
		break;
	case ASM_TOPOLOGY_CAL_TYPE:
		size = sizeof(struct audio_cal_type_asm_top);
		break;
	case ASM_CUST_TOPOLOGY_CAL_TYPE:
		size = sizeof(struct audio_cal_type_basic);
		break;
	case ASM_AUDSTRM_CAL_TYPE:
		size = sizeof(struct audio_cal_type_audstrm);
		break;
	case AFE_TOPOLOGY_CAL_TYPE:
	case AFE_LSM_TOPOLOGY_CAL_TYPE:
		size = sizeof(struct audio_cal_type_afe_top);
		break;
	case AFE_CUST_TOPOLOGY_CAL_TYPE:
		size = sizeof(struct audio_cal_type_basic);
		break;
	case AFE_COMMON_RX_CAL_TYPE:
	case AFE_COMMON_TX_CAL_TYPE:
	case AFE_LSM_TX_CAL_TYPE:
	case ULP_AFE_CAL_TYPE:
		size = sizeof(struct audio_cal_type_afe);
		break;
	case AFE_FB_SPKR_PROT_CAL_TYPE:
		size = sizeof(struct audio_cal_type_fb_spk_prot_cfg);
		break;
	case AFE_FB_SPKR_PROT_TH_VI_CAL_TYPE:
		/* stock takes the max of the get and set parameter structs */
		size = sizeof(struct audio_cal_type_sp_th_vi_ftm_cfg) >
			sizeof(struct audio_cal_type_sp_th_vi_param) ?
			sizeof(struct audio_cal_type_sp_th_vi_ftm_cfg) :
			sizeof(struct audio_cal_type_sp_th_vi_param);
		break;
	case AFE_FB_SPKR_PROT_EX_VI_CAL_TYPE:
		size = sizeof(struct audio_cal_type_sp_ex_vi_ftm_cfg) >
			sizeof(struct audio_cal_type_sp_ex_vi_param) ?
			sizeof(struct audio_cal_type_sp_ex_vi_ftm_cfg) :
			sizeof(struct audio_cal_type_sp_ex_vi_param);
		break;
	case AFE_FB_SPKR_PROT_V4_EX_VI_CAL_TYPE:
		size = sizeof(struct audio_cal_type_sp_v4_ex_vi_param);
		break;
	case AFE_ANC_CAL_TYPE:
		size = 0;
		break;
	case AFE_AANC_CAL_TYPE:
		size = sizeof(struct audio_cal_type_aanc);
		break;
	case AFE_HW_DELAY_CAL_TYPE:
		size = sizeof(struct audio_cal_type_hw_delay);
		break;
	case AFE_SIDETONE_CAL_TYPE:
		size = sizeof(struct audio_cal_type_sidetone);
		break;
	case AFE_SIDETONE_IIR_CAL_TYPE:
		size = sizeof(struct audio_cal_type_sidetone_iir);
		break;
	case LSM_CUST_TOPOLOGY_CAL_TYPE:
		size = sizeof(struct audio_cal_type_basic);
		break;
	case LSM_TOPOLOGY_CAL_TYPE:
	case ULP_LSM_TOPOLOGY_ID_CAL_TYPE:
		size = sizeof(struct audio_cal_type_lsm_top);
		break;
	case LSM_CAL_TYPE:
	case ULP_LSM_CAL_TYPE:
		size = sizeof(struct audio_cal_type_lsm);
		break;
	case ADM_RTAC_INFO_CAL_TYPE:
	case VOICE_RTAC_INFO_CAL_TYPE:
	case ADM_RTAC_APR_CAL_TYPE:
	case ASM_RTAC_APR_CAL_TYPE:
	case VOICE_RTAC_APR_CAL_TYPE:
	case MAD_CAL_TYPE:
	case SRS_TRUMEDIA_CAL_TYPE:
		size = 0;
		break;
	case AUDIO_CORE_METAINFO_CAL_TYPE:
		size = sizeof(struct audio_cal_type_metainfo);
		break;
	default:
		pr_err("%s: invalid cal type %d\n", __func__, cal_type);
	}
	return size;
}

static long audio_cal_shared_ioctl(struct file *file, unsigned int cmd,
				   void __user *arg)
{
	int ret = 0;
	int32_t size;
	struct audio_cal_basic *data = NULL;

	switch (cmd) {
	case AUDIO_ALLOCATE_CALIBRATION:
	case AUDIO_DEALLOCATE_CALIBRATION:
	case AUDIO_PREPARE_CALIBRATION:
	case AUDIO_SET_CALIBRATION:
	case AUDIO_GET_CALIBRATION:
	case AUDIO_POST_CALIBRATION:
		break;
	default:
		pr_err("%s: ioctl not found\n", __func__);
		return -EFAULT;
	}

	if (copy_from_user(&size, arg, sizeof(size))) {
		pr_err("%s: could not copy size from user\n", __func__);
		return -EFAULT;
	}
	if (size < sizeof(struct audio_cal_basic) || size > MAX_IOCTL_CMD_SIZE) {
		pr_err("%s: invalid size %d (min %zu max %d)\n", __func__,
		       size, sizeof(struct audio_cal_basic), MAX_IOCTL_CMD_SIZE);
		return -EINVAL;
	}

	data = kmalloc(size, GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	if (copy_from_user(data, arg, size)) {
		pr_err("%s: could not copy data from user\n", __func__);
		ret = -EFAULT;
		goto done;
	}
	if (data->hdr.cal_type < 0 || data->hdr.cal_type >= MAX_CAL_TYPES) {
		pr_err("%s: cal type %d is invalid\n", __func__,
		       data->hdr.cal_type);
		ret = -EINVAL;
		goto done;
	}
	if (data->hdr.cal_type_size < sizeof(struct audio_cal_type_basic) ||
	    data->hdr.cal_type_size > cal_type_max_size(data->hdr.cal_type)) {
		pr_err("%s: cal type size %d is invalid (max %zu)\n", __func__,
		       data->hdr.cal_type_size,
		       cal_type_max_size(data->hdr.cal_type));
		ret = -EINVAL;
		goto done;
	}
	if (data->cal_type.cal_hdr.buffer_number < 0) {
		pr_err("%s: cal type %d invalid buffer number %d\n", __func__,
		       data->hdr.cal_type, data->cal_type.cal_hdr.buffer_number);
		ret = -EINVAL;
		goto done;
	}
	if (data->hdr.cal_type_size + sizeof(data->hdr) > size) {
		pr_err("%s: hdr %zu + cal type size %d exceeds user size %d\n",
		       __func__, sizeof(data->hdr), data->hdr.cal_type_size,
		       size);
		ret = -EFAULT;
		goto done;
	}

	/*
	 * Phase 1: accept and ignore the payload. AUDIO_GET_CALIBRATION is an
	 * echo: the userspace buffer still holds the values it sent.
	 */
done:
	kfree(data);
	return ret;
}

static long audio_cal_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
	return audio_cal_shared_ioctl(f, cmd, (void __user *)arg);
}

#ifdef CONFIG_COMPAT
/* stock compat table: the 32-bit process encodes sizeof(void *) = 4 */
#define AUDIO_ALLOCATE_CALIBRATION32	_IOWR(CAL_IOCTL_MAGIC, \
							200, compat_uptr_t)
#define AUDIO_DEALLOCATE_CALIBRATION32	_IOWR(CAL_IOCTL_MAGIC, \
							201, compat_uptr_t)
#define AUDIO_PREPARE_CALIBRATION32	_IOWR(CAL_IOCTL_MAGIC, \
							202, compat_uptr_t)
#define AUDIO_SET_CALIBRATION32		_IOWR(CAL_IOCTL_MAGIC, \
							203, compat_uptr_t)
#define AUDIO_GET_CALIBRATION32		_IOWR(CAL_IOCTL_MAGIC, \
							204, compat_uptr_t)
#define AUDIO_POST_CALIBRATION32	_IOWR(CAL_IOCTL_MAGIC, \
							205, compat_uptr_t)

static long audio_cal_compat_ioctl(struct file *f, unsigned int cmd,
				   unsigned long arg)
{
	unsigned int cmd64;

	switch (cmd) {
	case AUDIO_ALLOCATE_CALIBRATION32:
		cmd64 = AUDIO_ALLOCATE_CALIBRATION;
		break;
	case AUDIO_DEALLOCATE_CALIBRATION32:
		cmd64 = AUDIO_DEALLOCATE_CALIBRATION;
		break;
	case AUDIO_PREPARE_CALIBRATION32:
		cmd64 = AUDIO_PREPARE_CALIBRATION;
		break;
	case AUDIO_SET_CALIBRATION32:
		cmd64 = AUDIO_SET_CALIBRATION;
		break;
	case AUDIO_GET_CALIBRATION32:
		cmd64 = AUDIO_GET_CALIBRATION;
		break;
	case AUDIO_POST_CALIBRATION32:
		cmd64 = AUDIO_POST_CALIBRATION;
		break;
	default:
		pr_err("%s: ioctl not found\n", __func__);
		return -EFAULT;
	}

	return audio_cal_shared_ioctl(f, cmd64, compat_ptr(arg));
}
#endif

static const struct file_operations audio_cal_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = audio_cal_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = audio_cal_compat_ioctl,
#endif
};

static struct miscdevice audio_cal_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "msm_audio_cal",
	.fops = &audio_cal_fops,
};

static int __init redwood_audio_cal_init(void)
{
	return misc_register(&audio_cal_misc);
}
module_init(redwood_audio_cal_init);

static void __exit redwood_audio_cal_exit(void)
{
	misc_deregister(&audio_cal_misc);
}
module_exit(redwood_audio_cal_exit);

MODULE_DESCRIPTION("redwood: /dev/msm_audio_cal stand-in for the QTI audio HAL");
MODULE_LICENSE("GPL");
