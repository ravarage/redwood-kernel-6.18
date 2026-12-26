/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2020-2021, The Linux Foundation. All rights reserved.
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#ifndef _QCOM_SYSTEM_HEAP_H
#define _QCOM_SYSTEM_HEAP_H

#include <linux/dma-heap.h>
#include <linux/err.h>
#include <linux/mm.h>
#include "qcom_sg_ops.h"
#include "qcom_dynamic_page_pool.h"

struct qcom_system_heap {
	int uncached;
	struct dynamic_page_pool **pool_list;
};

/*
 * No buffer is that large. Without the limit, which ION had too, one wrong
 * length takes all memory and the OOM killer ends every process for it.
 */
static inline bool qcom_system_heap_too_big(unsigned long len)
{
	return len >> PAGE_SHIFT > totalram_pages() / 2;
}

void qcom_system_heap_create(const char *name, const char *system_alias, bool uncached);
void qcom_system_heap_free(struct qcom_sg_buffer *buffer);
struct page *qcom_sys_heap_alloc_largest_available(struct dynamic_page_pool **pools,
						   unsigned long size,
						   unsigned int max_order,
						   bool alloc_reclaim);
int system_qcom_sg_buffer_alloc(struct dma_heap *heap,
				struct qcom_sg_buffer *buffer,
				unsigned long len);
enum zone_type dynamic_pool_gfp_zone(gfp_t flags);

bool dynamic_pool_zone_watermark_ok_safe(struct zone *z, unsigned int order,
					unsigned long mark, int highest_zoneidx);

#endif /* _QCOM_SYSTEM_HEAP_H */
