// SPDX-License-Identifier: GPL-2.0
/*
 * Deferred dmabuf freeing helper
 * Based on the ION page pool code
 * Copyright (C) 2011 Google, Inc.
 * Copyright (C) 2020 Linaro, Ltd.
 * Copyright (c) 2025 Qualcomm Innovation Center, Inc. All rights reserved.
 */

#include <linux/freezer.h>
#include <linux/list.h>
#include <linux/slab.h>
#include <linux/swap.h>
#include <linux/sched/signal.h>
#include <linux/shrinker.h>

#include "deferred-free-helper.h"

static LIST_HEAD(free_list);
static size_t list_nr_pages;
static DECLARE_WAIT_QUEUE_HEAD(freelist_waitqueue);
static DEFINE_SPINLOCK(free_list_lock);

void deferred_free(struct deferred_freelist_item *item,
		   void (*free)(struct deferred_freelist_item*,
				enum df_reason),
		   size_t nr_pages)
{
	unsigned long flags;

	INIT_LIST_HEAD(&item->list);
	item->nr_pages = nr_pages;
	item->free = free;

	spin_lock_irqsave(&free_list_lock, flags);
	list_add(&item->list, &free_list);
	list_nr_pages += nr_pages;
	spin_unlock_irqrestore(&free_list_lock, flags);
	wake_up(&freelist_waitqueue);
}
EXPORT_SYMBOL_GPL(deferred_free);

static size_t free_one_item(enum df_reason reason)
{
	unsigned long flags;
	size_t nr_pages;
	struct deferred_freelist_item *item;

	spin_lock_irqsave(&free_list_lock, flags);
	if (list_empty(&free_list)) {
		spin_unlock_irqrestore(&free_list_lock, flags);
		return 0;
	}
	item = list_first_entry(&free_list, struct deferred_freelist_item, list);
	list_del(&item->list);
	nr_pages = item->nr_pages;
	list_nr_pages -= nr_pages;
	spin_unlock_irqrestore(&free_list_lock, flags);

	item->free(item, reason);
	return nr_pages;
}

static unsigned long get_freelist_nr_pages(void)
{
	unsigned long nr_pages;
	unsigned long flags;

	spin_lock_irqsave(&free_list_lock, flags);
	nr_pages = list_nr_pages;
	spin_unlock_irqrestore(&free_list_lock, flags);
	return nr_pages;
}

static unsigned long freelist_shrink_count(struct shrinker *shrinker,
					   struct shrink_control *sc)
{
	return get_freelist_nr_pages();
}

static unsigned long freelist_shrink_scan(struct shrinker *shrinker,
					  struct shrink_control *sc)
{
	unsigned long total_freed = 0;

	if (sc->nr_to_scan == 0)
		return 0;

	while (total_freed < sc->nr_to_scan) {
		size_t pages_freed = free_one_item(DF_UNDER_PRESSURE);

		if (!pages_freed)
			break;

		total_freed += pages_freed;
	}

	return total_freed;
}

static struct shrinker *freelist_shrinker;

static int deferred_free_thread(void *data)
{
	while (true) {
		wait_event_freezable(freelist_waitqueue,
				     get_freelist_nr_pages() > 0);

		free_one_item(DF_NORMAL);
	}

	return 0;
}

static int __init deferred_freelist_init(void)
{
	struct task_struct *task;

	freelist_shrinker = shrinker_alloc(0, "dmabuf-deferred-free-shrinker");
	if (!freelist_shrinker) {
		pr_err("Failed to allocate deferred free shrinker\n");
		return -ENOMEM;
	}

	/* The thread never exits, so start it once nothing else can fail. */
	task = kthread_run(deferred_free_thread, NULL,
			   "dmabuf-deferred-free-worker");
	if (IS_ERR(task)) {
		pr_err("Creating thread for deferred free failed\n");
		shrinker_free(freelist_shrinker);
		return PTR_ERR(task);
	}
	sched_set_normal(task, 19);

	freelist_shrinker->count_objects = freelist_shrink_count;
	freelist_shrinker->scan_objects = freelist_shrink_scan;
	freelist_shrinker->seeks = DEFAULT_SEEKS;

	shrinker_register(freelist_shrinker);

	return 0;
}
module_init(deferred_freelist_init);
MODULE_DESCRIPTION("Deferred freelist helper for Qualcomm DMA-BUF Heaps");
MODULE_LICENSE("GPL");
