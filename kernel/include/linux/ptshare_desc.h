/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_PTSHARE_DESC_H
#define _LINUX_PTSHARE_DESC_H

/*
 * redwood: only mm/ptshare.c needs this definition, but a file that sees it gets other CRCs for
 * its exported symbols than one that does not. It is included exactly where <linux/ptshare.h>
 * was in 6.18.39, and not from <asm-generic/tlb.h>, so the ROM's modules keep loading.
 */
#include <linux/android_kabi.h>
#include <linux/mmu_notifier.h>
#include <linux/ptshare.h>
#include <linux/refcount.h>
#include <linux/types.h>

struct ptshare_desc {
	/* The headless shadow MM for this domain */
	struct mm_struct *ptshare_mm;
	struct mmu_notifier mmu_notifier;
	struct mem_cgroup *memcg;
	refcount_t refcount;
	struct rcu_head rcu;

	ANDROID_BACKPORT_RESERVE(1);
	ANDROID_BACKPORT_RESERVE(2);
};

#endif
