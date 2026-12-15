/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * redwood m4: bits the 5.4 QTI NFC driver got from out-of-tree headers that
 * this kernel does not have (linux/nfcinfo.h, linux/ipc_logging.h).  Kept
 * local to the driver so nothing outside needs the QTI tree.
 */

#ifndef _NFC_QTI_COMPAT_H_
#define _NFC_QTI_COMPAT_H_

#include <linux/ioctl.h>
#include <linux/stdarg.h>

/* uapi/linux/nfc/nfcinfo.h (QTI): NFCC_GET_INFO and the chip/fw info union */
#define NFCC_MAGIC	0xE9
#define NFCC_GET_INFO	_IOW(NFCC_MAGIC, 0x09, unsigned int)

struct nqx_devinfo {
	unsigned char chip_type;
	unsigned char rom_version;
	unsigned char fw_major;
	unsigned char fw_minor;
};

union nqx_uinfo {
	unsigned int i;
	struct nqx_devinfo info;
};

/* linux/ipc_logging.h (QTI): no IPC logging on this kernel, NFCLOG_IPC
 * already falls back to dev_err/pr_err for the lines that matter */
static inline void *ipc_log_context_create(int max_num_pages,
					   const char *modname, int usr)
{
	return NULL;
}

static inline int ipc_log_string(void *ilctxt, const char *fmt, ...)
{
	return 0;
}

static inline int ipc_log_context_destroy(void *ctxt)
{
	return 0;
}

#endif /* _NFC_QTI_COMPAT_H_ */
