/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
#ifndef _UAPI_MSM_AUDIO_WMAPRO_H
#define _UAPI_MSM_AUDIO_WMAPRO_H

#include <linux/types.h>

/*
 * The vendor decoders are built against the 5.4 msm_audio.h, where
 * AUDIO_MAX_COMMON_IOCTL_NUM is 107. This tree's msm_audio.h says 113, which
 * would move every codec ioctl, so the 5.4 value is spelled out here.
 */
#ifndef MSM_AUDIO_CODEC_IOCTL_BASE
#define MSM_AUDIO_CODEC_IOCTL_BASE	107
#endif

#define AUDIO_GET_WMAPRO_CONFIG  _IOR(AUDIO_IOCTL_MAGIC, \
	  (MSM_AUDIO_CODEC_IOCTL_BASE+0), struct msm_audio_wmapro_config)
#define AUDIO_SET_WMAPRO_CONFIG  _IOW(AUDIO_IOCTL_MAGIC, \
	  (MSM_AUDIO_CODEC_IOCTL_BASE+1), struct msm_audio_wmapro_config)

struct msm_audio_wmapro_config {
	unsigned short  armdatareqthr;
	__u8         validbitspersample;
	__u8         numchannels;
	unsigned short  formattag;
	__u32        samplingrate;
	__u32        avgbytespersecond;
	unsigned short  asfpacketlength;
	__u32        channelmask;
	unsigned short  encodeopt;
	unsigned short  advancedencodeopt;
	__u32        advancedencodeopt2;
};
#endif /* _UAPI_MSM_AUDIO_WMAPRO_H */
