// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood 6.18: hyp_assign_table() for the built-in Qualcomm DMA-BUF heaps.
 *
 * The 6.12 secure_buffer.c batches through downstream SCM calls
 * (qcom_scm_assign_mem_regions) that mainline does not have. Without
 * CONFIG_QCOM_SECURE_BUFFER the header stub returned -EINVAL, so the
 * qcom,secure-* heaps could never hand memory to a content-protection VMID.
 * This assigns one scatterlist entry at a time with mainline
 * qcom_scm_assign_mem(), the call msm-vidc already uses for VMIDs 9 and 11.
 *
 * Only the heap objects are built against this (per-object
 * -DCONFIG_QCOM_SECURE_BUFFER); the mem-buf lend path keeps its stub.
 * Nothing is exported: no module can collide with these symbols.
 */
#include <linux/bits.h>
#include <linux/errno.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/printk.h>
#include <linux/scatterlist.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <soc/qcom/secure_buffer.h>

#define REDWOOD_BATCH_MAX_SIZE		SZ_2M	/* 6.12 secure_buffer.c BATCH_MAX_SIZE */
#define REDWOOD_BATCH_MAX_SECTIONS	32	/* 6.12 BATCH_MAX_SECTIONS */

/*
 * Assign the first @nents entries in batches: physically contiguous entries are merged
 * into one section, and up to 32 sections (2 MiB, a single larger entry goes alone)
 * share one SCM call. A failed call is taken to have moved none of its batch, so
 * *done counts the whole sg entries of the batches that succeeded (rollback input).
 */
static int redwood_assign_sg(struct sg_table *table, unsigned int nents, u64 src,
			     struct qcom_scm_vmperm *newvm, int dest_nelems,
			     unsigned int *done)
{
	phys_addr_t addr[REDWOOD_BATCH_MAX_SECTIONS];
	size_t size[REDWOOD_BATCH_MAX_SECTIONS];
	unsigned int nsec = 0, batch_ents = 0, i;
	struct scatterlist *sg;
	size_t batch_bytes = 0;
	int ret = 0;

	*done = 0;
	for_each_sg(table->sgl, sg, nents, i) {
		phys_addr_t pa = sg_phys(sg);
		bool merge = nsec && addr[nsec - 1] + size[nsec - 1] == pa;

		if (batch_ents && batch_bytes + sg->length > REDWOOD_BATCH_MAX_SIZE)
			goto flush;
		if (!merge && nsec == REDWOOD_BATCH_MAX_SECTIONS)
			goto flush;
		goto add;
flush:
		{
			u64 cur = src;

			ret = redwood_scm_assign_mem_regions(addr, size, nsec, &cur,
							     newvm, dest_nelems);
			if (ret)
				goto fail;
			*done += batch_ents;
			nsec = batch_ents = 0;
			batch_bytes = 0;
			merge = false;
		}
add:
		if (merge) {
			size[nsec - 1] += sg->length;
		} else {
			addr[nsec] = pa;
			size[nsec] = sg->length;
			nsec++;
		}
		batch_ents++;
		batch_bytes += sg->length;
	}
	if (nsec) {
		u64 cur = src;

		ret = redwood_scm_assign_mem_regions(addr, size, nsec, &cur, newvm,
						     dest_nelems);
		if (ret)
			goto fail;
		*done += batch_ents;
	}
	return 0;
fail:
	pr_err_ratelimited("redwood-hyp-assign: batch of %u entries (%u sections) after %u src %#llx failed: %d\n",
			   batch_ents, nsec, *done, src, ret);
	return ret;
}

int hyp_assign_table(struct sg_table *table,
		     u32 *source_vm_list, int source_nelems,
		     int *dest_vmids, int *dest_perms,
		     int dest_nelems)
{
	struct qcom_scm_vmperm *newvm, back = {
		.vmid = QCOM_SCM_VMID_HLOS,
		.perm = QCOM_SCM_PERM_RWX,
	};
	unsigned int done, undone;
	u64 src = 0, dst = 0;
	int i, ret;

	if (!table || !table->sgl || !table->nents || !source_vm_list ||
	    source_nelems <= 0 || !dest_vmids || !dest_perms || dest_nelems <= 0)
		return -EINVAL;

	for (i = 0; i < source_nelems; i++) {
		if (source_vm_list[i] >= 64)
			return -EINVAL;
		src |= BIT_ULL(source_vm_list[i]);
	}

	newvm = kcalloc(dest_nelems, sizeof(*newvm), GFP_KERNEL);
	if (!newvm)
		return -ENOMEM;
	for (i = 0; i < dest_nelems; i++) {
		if (dest_vmids[i] < 0 || dest_vmids[i] >= 64) {
			ret = -EINVAL;
			goto out;
		}
		newvm[i].vmid = dest_vmids[i];
		newvm[i].perm = dest_perms[i];
		dst |= BIT_ULL(dest_vmids[i]);
	}

	ret = redwood_assign_sg(table, table->nents, src, newvm, dest_nelems, &done);
	if (!ret || !done)
		goto out;

	/* As 6.12: give the entries already moved back to HLOS. */
	if (redwood_assign_sg(table, done, dst, &back, 1, &undone) || undone != done) {
		pr_err("redwood-hyp-assign: rollback failed after %u of %u entries\n",
		       undone, done);
		ret = -EADDRNOTAVAIL;	/* memory may be unusable: callers leak it */
	}
out:
	kfree(newvm);
	return ret;
}

u32 msm_secure_get_vmid_perms(u32 vmid)
{
	/* 6.12 default: camera preview is read-only only with a DT property redwood lacks */
	if (vmid == VMID_CP_SEC_DISPLAY)
		return PERM_READ;
	if (vmid == VMID_CP_CDSP)
		return PERM_READ | PERM_WRITE | PERM_EXEC;
	return PERM_READ | PERM_WRITE;
}
