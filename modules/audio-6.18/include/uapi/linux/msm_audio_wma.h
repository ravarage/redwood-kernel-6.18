/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
#ifndef _UAPI_MSM_AUDIO_WMA_H
#define _UAPI_MSM_AUDIO_WMA_H

#include <linux/types.h>

/*
 * The vendor decoders are built against the 5.4 msm_audio.h, where
 * AUDIO_MAX_COMMON_IOCTL_NUM is 107. This tree's msm_audio.h says 113, which
 * would move every codec ioctl, so the 5.4 value is spelled out here.
 */
#ifndef MSM_AUDIO_CODEC_IOCTL_BASE
#define MSM_AUDIO_CODEC_IOCTL_BASE	107
#endif

#define AUDIO_GET_WMA_CONFIG  _IOR(AUDIO_IOCTL_MAGIC, \
	  (MSM_AUDIO_CODEC_IOCTL_BASE+0), unsigned int)
#define AUDIO_SET_WMA_CONFIG  _IOW(AUDIO_IOCTL_MAGIC, \
	  (MSM_AUDIO_CODEC_IOCTL_BASE+1), unsigned int)

#define AUDIO_GET_WMA_CONFIG_V2  _IOR(AUDIO_IOCTL_MAGIC, \
	  (MSM_AUDIO_CODEC_IOCTL_BASE+2), struct msm_audio_wma_config_v2)
#define AUDIO_SET_WMA_CONFIG_V2  _IOW(AUDIO_IOCTL_MAGIC, \
	  (MSM_AUDIO_CODEC_IOCTL_BASE+3), struct msm_audio_wma_config_v2)

struct msm_audio_wma_config {
	unsigned short	armdatareqthr;
	unsigned short	channelsdecoded;
	unsigned short	wmabytespersec;
	unsigned short	wmasamplingfreq;
	unsigned short	wmaencoderopts;
};

struct msm_audio_wma_config_v2 {
	unsigned short	format_tag;
	unsigned short	numchannels;
	__u32	samplingrate;
	__u32	avgbytespersecond;
	unsigned short	block_align;
	unsigned short  validbitspersample;
	__u32	channelmask;
	unsigned short	encodeopt;
};

#endif /* _UAPI_MSM_AUDIO_WMA_H */
