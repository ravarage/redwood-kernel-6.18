// SPDX-License-Identifier: GPL-2.0
/*
 * redwood m4-cal: /dev/msm_rtac stand-in for the QTI audio HAL
 *
 * libacdbrtac.so opens /dev/msm_rtac for Real-Time Audio Calibration
 * (tuning-tool path) and logs "Cannot open /dev/msm_rtac" without the
 * node; the RTAC init/exit errors of audio.service reference it too
 * (reports/audio-kernel-ifaces.md 5.7). Stock reference:
 * src/audio-6.0/dsp/rtac.c (miscdev msm_rtac, rtac_ioctl_shared switch
 * on ioctls 'a' 207-218, compat table with the *_32 commands).
 *
 * Stub behaviour (phase 1): every ioctl returns 0; the two info ioctls
 * copy out a zeroed info struct ("no devices connected") instead of
 * stock's live ADM/voice tables. The cal round-trips (209-218) accept
 * and ignore their payloads - nothing reaches the ADSP. Stock returns
 * sizeof() from the info ioctls; 0 is kept per the brief and is a
 * follow-up tweak if a consumer turns out to check the byte count.
 *
 * The rtac info structs carry only u32/u16 fields (stock include/dsp/
 * rtac.h + dsp/rtac.c rtac_voice_data_t), so the zeroed copies are
 * layout-identical for the 32-bit HAL and this 64-bit kernel (verified
 * with -m32/-m64 sizeof/offsetof compiles: rtac_adm 1864, rtac_voice 76).
 * The compat table handles the ioctl encoding difference (sizeof(void *)
 * 4 vs 8) exactly like the stock driver and redwood-audio-cal.c.
 */
#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <linux/compat.h>

#include "redwood-audio-cal-uapi.h"

/* stock include/dsp/rtac.h and dsp/rtac.c (rtac_voice_data_t) */
#define RTAC_MAX_ACTIVE_DEVICES		15
#define RTAC_MAX_ACTIVE_POPP		8
#define RTAC_MAX_ACTIVE_VOICE_COMBOS	2

struct rtac_popp_data {
	u32 popp;
	u32 popp_topology;
	u32 app_type;
};

struct rtac_adm_data {
	u32 topology_id;
	u32 afe_topology;
	u32 afe_port;
	u32 copp;
	u32 num_of_popp;
	u32 app_type;
	u32 acdb_dev_id;
	struct rtac_popp_data popp[RTAC_MAX_ACTIVE_POPP];
};

struct rtac_adm {
	u32 num_of_dev;
	struct rtac_adm_data device[RTAC_MAX_ACTIVE_DEVICES];
};

struct rtac_voice_data_t {
	u32 tx_topology_id;
	u32 rx_topology_id;
	u32 tx_afe_topology;
	u32 rx_afe_topology;
	u32 tx_afe_port;
	u32 rx_afe_port;
	u16 cvs_handle;
	u16 cvp_handle;
	u32 tx_acdb_id;
	u32 rx_acdb_id;
};

struct rtac_voice {
	u32 num_of_voice_combos;
	struct rtac_voice_data_t voice[RTAC_MAX_ACTIVE_VOICE_COMBOS];
};

static long rtac_ioctl_shared(struct file *f, unsigned int cmd, void __user *arg)
{
	if (!arg) {
		pr_err("%s: no data sent to driver\n", __func__);
		return -EFAULT;
	}

	switch (cmd) {
	case AUDIO_GET_RTAC_ADM_INFO:
		/* zeroed: no ADM devices connected */
		if (clear_user(arg, sizeof(struct rtac_adm)))
			return -EFAULT;
		return 0;
	case AUDIO_GET_RTAC_VOICE_INFO:
		/* zeroed: no voice combos connected */
		if (clear_user(arg, sizeof(struct rtac_voice)))
			return -EFAULT;
		return 0;
	case AUDIO_GET_RTAC_ADM_CAL:
	case AUDIO_SET_RTAC_ADM_CAL:
	case AUDIO_GET_RTAC_ASM_CAL:
	case AUDIO_SET_RTAC_ASM_CAL:
	case AUDIO_GET_RTAC_CVS_CAL:
	case AUDIO_SET_RTAC_CVS_CAL:
	case AUDIO_GET_RTAC_CVP_CAL:
	case AUDIO_SET_RTAC_CVP_CAL:
	case AUDIO_GET_RTAC_AFE_CAL:
	case AUDIO_SET_RTAC_AFE_CAL:
		/* phase 1: accept and ignore the payload */
		return 0;
	default:
		pr_err("%s: invalid ioctl %u\n", __func__, cmd);
		return -EINVAL;
	}
}

static long rtac_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
	return rtac_ioctl_shared(f, cmd, (void __user *)arg);
}

#ifdef CONFIG_COMPAT
/* stock compat table: the 32-bit process encodes sizeof(void *) = 4 */
#define AUDIO_GET_RTAC_ADM_INFO_32	_IOR(CAL_IOCTL_MAGIC, 207, compat_uptr_t)
#define AUDIO_GET_RTAC_VOICE_INFO_32	_IOR(CAL_IOCTL_MAGIC, 208, compat_uptr_t)
#define AUDIO_GET_RTAC_ADM_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 209, compat_uptr_t)
#define AUDIO_SET_RTAC_ADM_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 210, compat_uptr_t)
#define AUDIO_GET_RTAC_ASM_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 211, compat_uptr_t)
#define AUDIO_SET_RTAC_ASM_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 212, compat_uptr_t)
#define AUDIO_GET_RTAC_CVS_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 213, compat_uptr_t)
#define AUDIO_SET_RTAC_CVS_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 214, compat_uptr_t)
#define AUDIO_GET_RTAC_CVP_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 215, compat_uptr_t)
#define AUDIO_SET_RTAC_CVP_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 216, compat_uptr_t)
#define AUDIO_GET_RTAC_AFE_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 217, compat_uptr_t)
#define AUDIO_SET_RTAC_AFE_CAL_32	_IOWR(CAL_IOCTL_MAGIC, 218, compat_uptr_t)

static long rtac_compat_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
	unsigned int cmd64;

	switch (cmd) {
	case AUDIO_GET_RTAC_ADM_INFO_32:
		cmd64 = AUDIO_GET_RTAC_ADM_INFO;
		break;
	case AUDIO_GET_RTAC_VOICE_INFO_32:
		cmd64 = AUDIO_GET_RTAC_VOICE_INFO;
		break;
	case AUDIO_GET_RTAC_ADM_CAL_32:
		cmd64 = AUDIO_GET_RTAC_ADM_CAL;
		break;
	case AUDIO_SET_RTAC_ADM_CAL_32:
		cmd64 = AUDIO_SET_RTAC_ADM_CAL;
		break;
	case AUDIO_GET_RTAC_ASM_CAL_32:
		cmd64 = AUDIO_GET_RTAC_ASM_CAL;
		break;
	case AUDIO_SET_RTAC_ASM_CAL_32:
		cmd64 = AUDIO_SET_RTAC_ASM_CAL;
		break;
	case AUDIO_GET_RTAC_CVS_CAL_32:
		cmd64 = AUDIO_GET_RTAC_CVS_CAL;
		break;
	case AUDIO_SET_RTAC_CVS_CAL_32:
		cmd64 = AUDIO_SET_RTAC_CVS_CAL;
		break;
	case AUDIO_GET_RTAC_CVP_CAL_32:
		cmd64 = AUDIO_GET_RTAC_CVP_CAL;
		break;
	case AUDIO_SET_RTAC_CVP_CAL_32:
		cmd64 = AUDIO_SET_RTAC_CVP_CAL;
		break;
	case AUDIO_GET_RTAC_AFE_CAL_32:
		cmd64 = AUDIO_GET_RTAC_AFE_CAL;
		break;
	case AUDIO_SET_RTAC_AFE_CAL_32:
		cmd64 = AUDIO_SET_RTAC_AFE_CAL;
		break;
	default:
		pr_err("%s: invalid ioctl %u\n", __func__, cmd);
		return -EINVAL;
	}

	return rtac_ioctl_shared(f, cmd64, compat_ptr(arg));
}
#endif

static const struct file_operations rtac_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = rtac_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = rtac_compat_ioctl,
#endif
};

static struct miscdevice rtac_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "msm_rtac",
	.fops = &rtac_fops,
};

static int __init redwood_rtac_init(void)
{
	return misc_register(&rtac_misc);
}
module_init(redwood_rtac_init);

static void __exit redwood_rtac_exit(void)
{
	misc_deregister(&rtac_misc);
}
module_exit(redwood_rtac_exit);

MODULE_DESCRIPTION("redwood: /dev/msm_rtac stand-in for the QTI audio HAL");
MODULE_LICENSE("GPL");
