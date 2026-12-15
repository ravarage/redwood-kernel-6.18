/* SPDX-License-Identifier: GPL-2.0-only */
/* redwood 6.18: no ION in android17-6.18. The audio stack only needs dma-buf; msm_audio_ion.c allocates
 * from the DMA-BUF system heap instead of ion_alloc(). */
#ifndef _REDWOOD_COMPAT_MSM_ION_H
#define _REDWOOD_COMPAT_MSM_ION_H
#include <linux/dma-buf.h>
#include <linux/scatterlist.h>
#define ION_SYSTEM_HEAP_ID	25
#define ION_HEAP(bit)		(1UL << (bit))
#define ION_FLAG_SECURE		(1U << 31)	/* downstream uapi msm_ion.h */
#endif
