// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood: qtee_shmbridge API (linux/qtee_shmbridge.h) for the downstream
 * securemsm modules on top of the mainline 6.18 qcom_tzmem allocator.
 *
 * Follows the Qualcomm 6.12 vendor wrapper (drivers/firmware/qcom/
 * qtee_shmbridge.c), with the vendor-only tzmem extensions replaced:
 *  - Bridge state follows whether firmware enabled SHM bridge. With
 *    the generic mode no bridge exists and QTEE accepts plain addresses,
 *    so register/deregister do nothing (as the stock 5.4 driver does when
 *    the bridge is disabled).
 *  - Mainline creates bridges for HLOS read/write only. Any other VM list
 *    is refused instead of being silently narrowed.
 *  - Pool memory comes from dma_alloc_coherent() on the SCM device, so the
 *    flush/invalidate calls have nothing to do.
 */
#define pr_fmt(fmt) "shmbridge-redwood: " fmt

#include <linux/module.h>
#include <linux/list.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/io.h>
#include <linux/dma-mapping.h>
#include <linux/platform_device.h>
#include <linux/genalloc.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/firmware/qcom/qcom_tzmem.h>
#include <linux/qtee_shmbridge.h>

struct rw_bridge {
	struct list_head list;
	phys_addr_t paddr;
	size_t size;
	u64 qtee_handle;
	u32 index;
	int refs;
};

static struct qcom_tzmem_pool *rw_pool;
/* redwood: 1 = 5.4 semantics: zeroed Normal-WB pages, flush/inv do real dcache clean/invalidate to PoC
 * (through a non-coherent dummy DMA device) - the eSE TA needs cacheable buffers (12-08) and keymaster needs
 * the maintenance (12-11 SIGABRT without it); 0 = stock non-cacheable tzmem pool, zeroed. */
static bool cacheable = true;
static struct platform_device *rw_dma_pdev;
/* redwood: bridge mode = stock 5.4 model: one cacheable 4 MiB pool registered once as an HLOS RW SHM bridge,
 * sub-allocated with genalloc; QTEE maps bridged memory cacheable, so the mainline non-cacheable tzmem pool
 * gives stale reads (smcinvoke "not a callback object 0", 2026-12-11 #63). */
#define RW_BRIDGE_POOL_SIZE	SZ_4M
static struct gen_pool *rw_bridge_pool;
static void *rw_bridge_vaddr;
static u64 rw_bridge_handle;
module_param(cacheable, bool, 0444);
static LIST_HEAD(rw_bridges);
static DEFINE_MUTEX(rw_lock);
static u32 rw_next_index = 1;

static struct rw_bridge *rw_find_paddr(phys_addr_t paddr)
{
	struct rw_bridge *b;

	list_for_each_entry(b, &rw_bridges, list)
		if (b->paddr == paddr)
			return b;
	return NULL;
}

bool qtee_shmbridge_is_enabled(void)
{
	return qcom_tzmem_shm_bridge_is_enabled();
}
EXPORT_SYMBOL(qtee_shmbridge_is_enabled);

/* Vendor semantics: 0 = no bridge starts at paddr, -EEXIST = one does. */
int32_t qtee_shmbridge_query(phys_addr_t paddr)
{
	int32_t ret;

	mutex_lock(&rw_lock);
	ret = rw_find_paddr(paddr) ? -EEXIST : 0;
	mutex_unlock(&rw_lock);
	return ret;
}
EXPORT_SYMBOL(qtee_shmbridge_query);

int32_t qtee_shmbridge_register(phys_addr_t paddr, size_t size,
				uint32_t *ns_vmid_list,
				uint32_t *ns_vm_perm_list,
				uint32_t ns_vmid_num, uint32_t tz_perm,
				uint64_t *handle)
{
	struct rw_bridge *b;
	int ret = 0;

	if (!handle || !ns_vmid_list || !ns_vm_perm_list)
		return -EINVAL;

	if (!qtee_shmbridge_is_enabled()) {
		*handle = 0;
		return 0;
	}

	if (ns_vmid_num != 1 || ns_vmid_list[0] != VMID_HLOS ||
	    ns_vm_perm_list[0] != (PERM_READ | PERM_WRITE) ||
	    tz_perm != (PERM_READ | PERM_WRITE)) {
		pr_err("unsupported bridge: %u VMs, vmid %u perm %#x tz %#x\n",
		       ns_vmid_num, ns_vmid_list[0], ns_vm_perm_list[0],
		       tz_perm);
		return -EOPNOTSUPP;
	}

	mutex_lock(&rw_lock);
	/*
	 * As 5.4: a buffer inside an existing bridge (qseecom bridges its whole reserved heaps
	 * at probe; TA-image dma-bufs come from those heaps) is already shared: -EEXIST, which
	 * the callers treat as success without a handle. Was -EINVAL (size mismatch on the heap
	 * base): smcinvoke failed the TA load mem region, eSE gpqese not loaded, 2026-12-11.
	 */
	list_for_each_entry(b, &rw_bridges, list) {
		if (paddr >= b->paddr && paddr - b->paddr < b->size) {
			pr_info_ratelimited("%pa+%zx inside bridge %u (%pa+%zx)\n",
					    &paddr, size, b->index, &b->paddr, b->size);
			ret = -EEXIST;
			goto out;
		}
	}
	b = NULL;
	{
		b = kzalloc(sizeof(*b), GFP_KERNEL);
		if (!b) {
			ret = -ENOMEM;
			goto out;
		}
		ret = qcom_tzmem_shm_bridge_create(paddr, size,
						   &b->qtee_handle);
		pr_info_ratelimited("bridge %pa+%zx ret %d\n", &paddr, size, ret);
		if (ret) {
			kfree(b);
			goto out;
		}
		b->paddr = paddr;
		b->size = size;
		b->index = rw_next_index++;
		list_add_tail(&b->list, &rw_bridges);
	}
	b->refs = 1;
	*handle = b->index;
out:
	mutex_unlock(&rw_lock);
	return ret;
}
EXPORT_SYMBOL(qtee_shmbridge_register);

int32_t qtee_shmbridge_deregister(uint64_t handle)
{
	struct rw_bridge *b;

	if (!qtee_shmbridge_is_enabled())
		return 0;

	mutex_lock(&rw_lock);
	list_for_each_entry(b, &rw_bridges, list) {
		if (b->index != handle)
			continue;
		if (--b->refs == 0) {
			qcom_tzmem_shm_bridge_delete(b->qtee_handle);
			list_del(&b->list);
			kfree(b);
		}
		mutex_unlock(&rw_lock);
		return 0;
	}
	mutex_unlock(&rw_lock);
	pr_err("no bridge for handle %llx\n", handle);
	return 0;
}
EXPORT_SYMBOL(qtee_shmbridge_deregister);

int32_t qtee_shmbridge_allocate_shm(size_t size, struct qtee_shm *shm)
{
	if (!shm || !size)
		return -EINVAL;

	shm->size = PAGE_ALIGN(size);
	if (cacheable && rw_dma_pdev && !qtee_shmbridge_is_enabled()) {
		shm->vaddr = alloc_pages_exact(shm->size,
					       GFP_KERNEL | __GFP_ZERO);
		if (!shm->vaddr)
			return -ENOMEM;
		shm->paddr = virt_to_phys(shm->vaddr);
		return 0;
	}

	if (rw_bridge_pool) {
		unsigned long va = gen_pool_alloc(rw_bridge_pool, shm->size);

		if (!va)
			return -ENOMEM;
		shm->vaddr = (void *)va;
		memset(shm->vaddr, 0, shm->size);
		shm->paddr = gen_pool_virt_to_phys(rw_bridge_pool, va);
		return 0;
	}

	shm->vaddr = qcom_tzmem_alloc(rw_pool, shm->size, GFP_KERNEL);
	if (!shm->vaddr)
		return -ENOMEM;
	memset(shm->vaddr, 0, shm->size);
	shm->paddr = qcom_tzmem_to_phys(shm->vaddr);
	return 0;
}
EXPORT_SYMBOL(qtee_shmbridge_allocate_shm);

void qtee_shmbridge_free_shm(struct qtee_shm *shm)
{
	if (IS_ERR_OR_NULL(shm) || !shm->vaddr)
		return;
	if (cacheable && rw_dma_pdev && !qtee_shmbridge_is_enabled())
		free_pages_exact(shm->vaddr, shm->size);
	else if (rw_bridge_pool)
		gen_pool_free(rw_bridge_pool, (unsigned long)shm->vaddr, shm->size);
	else
		qcom_tzmem_free(shm->vaddr);
	shm->vaddr = NULL;
}
EXPORT_SYMBOL(qtee_shmbridge_free_shm);

static bool rw_cached(struct qtee_shm *shm)
{
	if (!rw_dma_pdev || !shm || !shm->vaddr)
		return false;
	return rw_bridge_pool || (cacheable && !qtee_shmbridge_is_enabled());
}

void qtee_shmbridge_flush_shm_buf(struct qtee_shm *shm)
{
	if (rw_cached(shm))	/* clean to PoC before QTEE reads it */
		dma_sync_single_for_device(&rw_dma_pdev->dev, shm->paddr, shm->size,
					   DMA_BIDIRECTIONAL);
}
EXPORT_SYMBOL(qtee_shmbridge_flush_shm_buf);

void qtee_shmbridge_inv_shm_buf(struct qtee_shm *shm)
{
	if (rw_cached(shm))	/* drop stale lines after QTEE wrote it */
		dma_sync_single_for_cpu(&rw_dma_pdev->dev, shm->paddr, shm->size,
					DMA_BIDIRECTIONAL);
}
EXPORT_SYMBOL(qtee_shmbridge_inv_shm_buf);

static int rw_bridge_pool_setup(void)
{
	phys_addr_t pa;
	int ret;

	rw_bridge_vaddr = (void *)__get_free_pages(GFP_KERNEL | __GFP_COMP | __GFP_ZERO,
						   get_order(RW_BRIDGE_POOL_SIZE));
	if (!rw_bridge_vaddr)
		return -ENOMEM;
	pa = virt_to_phys(rw_bridge_vaddr);
	/* zeroing went through the cache: push it out before QTEE sees the region */
	dma_sync_single_for_device(&rw_dma_pdev->dev, pa, RW_BRIDGE_POOL_SIZE, DMA_TO_DEVICE);

	rw_bridge_pool = gen_pool_create(PAGE_SHIFT, -1);
	if (!rw_bridge_pool) {
		ret = -ENOMEM;
		goto free_pages;
	}
	gen_pool_set_algo(rw_bridge_pool, gen_pool_best_fit, NULL);
	ret = gen_pool_add_virt(rw_bridge_pool, (unsigned long)rw_bridge_vaddr, pa,
				RW_BRIDGE_POOL_SIZE, -1);
	if (ret)
		goto destroy;
	ret = qcom_tzmem_shm_bridge_create(pa, RW_BRIDGE_POOL_SIZE, &rw_bridge_handle);
	if (ret)
		goto destroy;
	pr_info("cacheable 4M bridge pool at %pa registered\n", &pa);
	return 0;

destroy:
	gen_pool_destroy(rw_bridge_pool);
	rw_bridge_pool = NULL;
free_pages:
	free_pages((unsigned long)rw_bridge_vaddr, get_order(RW_BRIDGE_POOL_SIZE));
	rw_bridge_vaddr = NULL;
	return ret;
}

static int __init rw_shmbridge_init(void)
{
	struct qcom_tzmem_pool_config cfg = {
		.initial_size = SZ_512K,
		.policy = QCOM_TZMEM_POLICY_STATIC,
		.max_size = SZ_512K,
	};
	int ret;

	if (!qcom_scm_is_available())
		return -EPROBE_DEFER;

	if (cacheable) {
		rw_dma_pdev = platform_device_register_simple("redwood-shmbridge-dma",
							      PLATFORM_DEVID_NONE, NULL, 0);
		if (IS_ERR(rw_dma_pdev) ||
		    dma_coerce_mask_and_coherent(&rw_dma_pdev->dev, DMA_BIT_MASK(64))) {
			if (!IS_ERR(rw_dma_pdev))
				platform_device_unregister(rw_dma_pdev);
			rw_dma_pdev = NULL;
			cacheable = false;	/* fall back to the stock pool below */
			pr_warn("no DMA device for cache maintenance, using the tzmem pool\n");
		}
	}

	if (cacheable && !qtee_shmbridge_is_enabled()) {
		pr_info("cacheable pages with dcache maintenance, bridge not used\n");
		return 0;
	}

	if (cacheable) {
		ret = rw_bridge_pool_setup();
		if (!ret)
			return 0;
		pr_warn("bridge pool setup failed (%d), using the tzmem pool\n", ret);
	}

	rw_pool = qcom_tzmem_pool_new(&cfg);
	if (IS_ERR(rw_pool))
		return PTR_ERR(rw_pool);

	pr_info("512K pool ready, bridge %s\n",
		qtee_shmbridge_is_enabled() ? "enabled" : "not used");
	return 0;
}

static void __exit rw_shmbridge_exit(void)
{
	struct rw_bridge *b, *n;

	mutex_lock(&rw_lock);
	list_for_each_entry_safe(b, n, &rw_bridges, list) {
		qcom_tzmem_shm_bridge_delete(b->qtee_handle);
		list_del(&b->list);
		kfree(b);
	}
	mutex_unlock(&rw_lock);
	if (rw_pool)
		qcom_tzmem_pool_free(rw_pool);
	if (rw_bridge_pool) {
		qcom_tzmem_shm_bridge_delete(rw_bridge_handle);
		gen_pool_destroy(rw_bridge_pool);
		free_pages((unsigned long)rw_bridge_vaddr, get_order(RW_BRIDGE_POOL_SIZE));
	}
	if (rw_dma_pdev)
		platform_device_unregister(rw_dma_pdev);
}

module_init(rw_shmbridge_init);
module_exit(rw_shmbridge_exit);
MODULE_DESCRIPTION("qtee_shmbridge API on mainline qcom_tzmem (redwood)");
MODULE_LICENSE("GPL");
