/* SPDX-License-Identifier: GPL-2.0-only */
/* Qualcomm's IPC logging does not exist in this kernel: same stubs as its header without CONFIG_IPC_LOGGING */
#ifndef __QTI_BCL_IPC_LOGGING_H__
#define __QTI_BCL_IPC_LOGGING_H__

#include <linux/types.h>

static inline void *ipc_log_context_create(int max_num_pages, const char *modname,
					   uint32_t feature_version)
{
	return NULL;
}

static inline __printf(2, 3) int ipc_log_string(void *ilctxt, const char *fmt, ...)
{
	return -EINVAL;
}

#endif
