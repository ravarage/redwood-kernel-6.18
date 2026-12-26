// SPDX-License-Identifier: GPL-2.0-only
/*
 * Takes the place of the firmware behind qcom_scm_assign_mem() and redwood_scm_assign_mem_regions(). It knows the
 * owner of every page, and takes pages that Linux gave away out of the linear map: a wrong access is a kernel fault,
 * as it is on the phone.
 *
 * /proc/tztest: read "<pages given away> <errors> <calls> <failed on purpose>". Write "f <n>": one of n assignments
 * away from Linux fails, "F <n>": one of n of all of them. "b <fd> <vmid>": use that dma-buf as a driver does.
 * "p <pages> <vmid>": the page tables of the SMMU for a secure context bank, taken as dma_map_sg() does and given back.
 */
#include <linux/delay.h>
#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/dma-resv.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/iosys-map.h>
#include <linux/kprobes.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/random.h>
#include <linux/set_memory.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <linux/xarray.h>
#include <asm/tlbflush.h>
#include "arm-smmu.h"

#define HLOS BIT_ULL(QCOM_SCM_VMID_HLOS)

static DEFINE_XARRAY(owners);	/* pfn -> VMs, only while it is not Linux alone */
static DEFINE_MUTEX(lock);
static atomic_t away, errors, calls, failed;
static int fail_away, fail_all;
static struct platform_device *pdev;

static void wrong(const char *what, u64 a, u64 b)
{
	if (atomic_inc_return(&errors) < 10) {
		pr_err("ST BAD %s: %#llx %#llx\n", what, a, b);
		dump_stack();
	}
}

static u64 owner(unsigned long pfn)
{
	void *e = xa_load(&owners, pfn);

	return e ? xa_to_value(e) : HLOS;
}

static int fake_regions(const phys_addr_t *addr, const size_t *size, unsigned int n, u64 *srcvm,
			const struct qcom_scm_vmperm *newvm, unsigned int cnt)
{
	u64 next = 0, src = *srcvm;
	unsigned long pfn, end;
	unsigned int i;
	char c;

	might_sleep();
	guard(mutex)(&lock);
	atomic_inc(&calls);
	if (!n || !cnt)
		wrong("empty call", n, cnt);
	for (i = 0; i < cnt; i++)
		next |= BIT_ULL(newvm[i].vmid);
	if ((fail_all && !get_random_u32_below(fail_all)) ||
	    (fail_away && src == HLOS && !get_random_u32_below(fail_away))) {
		atomic_inc(&failed);
		return -EINVAL;
	}
	for (i = 0; i < n; i++) {
		if (!size[i] || !PAGE_ALIGNED(addr[i] | size[i]))
			wrong("region", addr[i], size[i]);
		end = PHYS_PFN(addr[i] + size[i]);
		for (pfn = PHYS_PFN(addr[i]); pfn < end; pfn++) {
			struct page *page = pfn_to_page(pfn);

			if (owner(pfn) != src)
				wrong("source is not the owner", owner(pfn), src);
			if (src == HLOS && !page_count(compound_head(page)))
				wrong("free page", pfn, 0);
			if (next == HLOS) {
				if (xa_erase(&owners, pfn))
					atomic_dec(&away);
				set_direct_map_default_noflush(page);
				continue;
			}
			if (!xa_store(&owners, pfn, xa_mk_value(next), GFP_KERNEL))
				atomic_inc(&away);
			if (!(next & HLOS)) {
				set_direct_map_invalid_noflush(page);
				flush_tlb_kernel_range((unsigned long)page_address(page),
						       (unsigned long)page_address(page) + PAGE_SIZE);
				if (!copy_from_kernel_nofault(&c, page_address(page), 1))
					wrong("the page is still mapped", pfn, 0);
			}
		}
	}
	*srcvm = next;
	return 0;
}

static int fake_one(phys_addr_t addr, size_t size, u64 *srcvm, const struct qcom_scm_vmperm *newvm, unsigned int cnt)
{
	return fake_regions(&addr, &size, 1, srcvm, newvm, cnt);
}

static int to_regions(struct kprobe *p, struct pt_regs *regs)
{
	instruction_pointer_set(regs, (unsigned long)fake_regions);
	return 1;
}

static int to_one(struct kprobe *p, struct pt_regs *regs)
{
	instruction_pointer_set(regs, (unsigned long)fake_one);
	return 1;
}

static struct kprobe probes[] = {
	{ .symbol_name = "redwood_scm_assign_mem_regions", .pre_handler = to_regions },
	{ .symbol_name = "qcom_scm_assign_mem", .pre_handler = to_one },
};

static int use_buffer(int fd, int vmid)
{
	struct dma_buf_attachment *at;
	struct dma_buf *buf = dma_buf_get(fd);
	struct iosys_map map;
	struct scatterlist *sg;
	struct sg_table *t;
	unsigned long pfn, flags = 0;
	size_t size = 0;
	int i, ret = 0;

	if (IS_ERR(buf))
		return PTR_ERR(buf);
	if (dma_buf_get_flags(buf, &flags) || !(flags & BIT(31)))
		wrong("flags", flags, vmid);
	/* not dma_buf_vmap(), which warns when the answer is no */
	dma_resv_lock(buf->resv, NULL);
	if (buf->ops->vmap && !buf->ops->vmap(buf, &map)) {
		wrong("the kernel may map it", vmid, 0);
		buf->ops->vunmap(buf, &map);
	}
	dma_resv_unlock(buf->resv);
	at = dma_buf_attach(buf, &pdev->dev);
	if (IS_ERR(at)) {
		ret = PTR_ERR(at);
		goto put;
	}
	t = dma_buf_map_attachment_unlocked(at, DMA_BIDIRECTIONAL);
	if (IS_ERR(t)) {
		ret = PTR_ERR(t);
		goto detach;
	}
	dma_buf_begin_cpu_access(buf, DMA_BIDIRECTIONAL);
	dma_buf_end_cpu_access(buf, DMA_BIDIRECTIONAL);
	for_each_sgtable_sg(t, sg, i) {
		for (pfn = PHYS_PFN(sg_phys(sg)); pfn < PHYS_PFN(sg_phys(sg) + sg->length); pfn++)
			if (owner(pfn) != BIT_ULL(vmid))
				wrong("page of a buffer", owner(pfn), vmid);
		size += sg->length;
	}
	if (size != buf->size)
		wrong("size", size, buf->size);
	dma_buf_unmap_attachment_unlocked(at, t, DMA_BIDIRECTIONAL);
detach:
	dma_buf_detach(buf, at);
put:
	dma_buf_put(buf);
	return ret;
}

static void *symbol(const char *name)
{
	struct kprobe p = { .symbol_name = name };
	void *addr;

	if (register_kprobe(&p))
		return NULL;
	addr = p.addr;
	unregister_kprobe(&p);
	return addr;
}

static int use_tables(int n, int vmid)
{
	void *(*get)(void *, size_t, gfp_t) = symbol("qcom_smmu_vmid_pgtable_alloc");
	void (*put)(void *, void *, size_t) = symbol("qcom_smmu_vmid_pgtable_free");
	struct arm_smmu_domain *d __free(kfree) = kzalloc(sizeof(*d), GFP_KERNEL);
	void **t __free(kvfree) = kvcalloc(n, sizeof(*t), GFP_KERNEL);
	int i, got = 0;

	if (!get || !put || !d || !t)
		return -ENOMEM;
	d->qcom_secure_vmid = vmid;
	for (i = 0; i < n; i++) {
		/* the first ones may sleep (setup of the bank), the others come from dma_map_sg(), a buffer at a time */
		t[i] = get(d, PAGE_SIZE, i < 4 ? GFP_KERNEL : GFP_ATOMIC);
		if (!t[i])
			continue;
		got++;
		if (owner(virt_to_pfn(t[i])) != (HLOS | BIT_ULL(vmid)))
			wrong("table", owner(virt_to_pfn(t[i])), vmid);
		if (memchr_inv(t[i], 0, PAGE_SIZE))
			wrong("table is not empty", i, vmid);
		memset(t[i], 0x77, PAGE_SIZE);
		if (i % 8 == 7)
			usleep_range(1000, 2000);
	}
	for (i = 0; i < n; i++)
		if (t[i])
			put(d, t[i], PAGE_SIZE);
	return got;
}

static ssize_t tz_write(struct file *f, const char __user *u, size_t n, loff_t *pos)
{
	char b[32] = {};
	int x = 0, y = 0, ret;

	if (n >= sizeof(b) || copy_from_user(b, u, n))
		return -EINVAL;
	sscanf(b + 1, "%d %d", &x, &y);
	if (b[0] == 'b') {
		ret = use_buffer(x, y);
		return ret ?: n;
	}
	if (b[0] == 'p') {
		ret = use_tables(x, y);
		return ret == x ? n : ret < 0 ? ret : -ENOSPC;
	}
	fail_away = b[0] == 'f' ? x : 0;
	fail_all = b[0] == 'F' ? x : 0;
	return n;
}

static ssize_t tz_read(struct file *f, char __user *u, size_t n, loff_t *pos)
{
	char b[64];
	int l = scnprintf(b, sizeof(b), "%d %d %d %d\n", atomic_read(&away), atomic_read(&errors),
			  atomic_read(&calls), atomic_read(&failed));

	return simple_read_from_buffer(u, n, pos, b, l);
}

static const struct proc_ops tz_ops = { .proc_read = tz_read, .proc_write = tz_write };

static int __init tz_init(void)
{
	int i, ret;

	pdev = platform_device_register_simple("tztest", -1, NULL, 0);
	if (IS_ERR(pdev))
		return PTR_ERR(pdev);
	dma_coerce_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(64));
	for (i = 0; i < ARRAY_SIZE(probes); i++) {
		ret = register_kprobe(&probes[i]);
		if (ret)
			return ret;
	}
	return proc_create("tztest", 0600, NULL, &tz_ops) ? 0 : -ENOMEM;
}
module_init(tz_init);
MODULE_DESCRIPTION("fake owner table of the TrustZone for the secure heaps");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS("DMA_BUF");
