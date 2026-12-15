// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2012-2020, The Linux Foundation. All rights reserved.
 */

#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/fcntl.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/ion.h>
#include <linux/iommu.h>
#include <linux/qcom-dma-mapping.h>
#include "msm_vidc.h"
#include "msm_vidc_debug.h"
#include "msm_vidc_resources.h"

MODULE_IMPORT_NS("DMA_BUF");

/* Diagnostic only: separate the ownership change from firmware access. */
static unsigned int cp_handoff_delay_ms;
module_param(cp_handoff_delay_ms, uint, 0644);
MODULE_PARM_DESC(cp_handoff_delay_ms, "Protected-buffer handoff delay, capped at 1000 ms");
static bool cp_keep_hlos;
static unsigned int cp_persist_vmid;
module_param(cp_persist_vmid, uint, 0644);
MODULE_PARM_DESC(cp_persist_vmid, "Diagnostic (boot161): map the encoder persist buffer in the secure bank with this VMID instead of non-pixel");
static unsigned int cp_alias_vmid;
module_param(cp_alias_vmid, uint, 0644);
MODULE_PARM_DESC(cp_alias_vmid, "Diagnostic (boot160): also map protected non-pixel buffers at the same IOVA in the secure bank with this VMID and share ownership with it");
module_param(cp_keep_hlos, bool, 0644);
/*
 * 2026-11-15 (boot164 hypothesis): the encoder's failing access may arrive on SID 0x2185, which the SMMU
 * routes to the bitstream bank (0x2181 mask 0x4) while TZ treats it as non-pixel (VMID 11). With
 * cp_alias_vmid set, map the buffer at the same IOVA in that bank but keep the pages owned by the bank's
 * own VMID only (no {11, alias} sharing, which TZ refused in boot160).
 */
static bool cp_alias_map_only;
module_param(cp_alias_map_only, bool, 0644);
MODULE_PARM_DESC(cp_alias_map_only, "Diagnostic (boot164): with cp_alias_vmid, map the alias IOVA but leave ownership with the primary VMID only");
MODULE_PARM_DESC(cp_keep_hlos, "Diagnostic: retain HLOS access to non-pixel buffers");

static int msm_dma_get_device_address(struct dma_buf *dbuf, unsigned long align,
	dma_addr_t *iova, unsigned long *buffer_size,
	unsigned long flags, enum hal_buffer buffer_type,
	unsigned long session_type, struct msm_vidc_platform_resources *res,
	struct dma_mapping_info *mapping_info, u32 sid)
{
	int rc = 0;
	struct dma_buf_attachment *attach;
	struct sg_table *table = NULL;
	struct context_bank_info *cb = NULL;

	if (!dbuf || !iova || !buffer_size || !mapping_info) {
		s_vpr_e(sid, "%s: invalid params: %pK, %pK, %pK, %pK\n",
			__func__, dbuf, iova, buffer_size, mapping_info);
		return -EINVAL;
	}

	if (is_iommu_present(res)) {
		cb = msm_smem_get_context_bank(
				session_type, (flags & SMEM_SECURE),
				res, buffer_type, sid);
		if (!cb) {
			s_vpr_e(sid, "%s: Failed to get context bank device\n",
				 __func__);
			rc = -EIO;
			goto mem_map_failed;
		}

		/* Check if the dmabuf size matches expected size */
		if (dbuf->size < *buffer_size) {
			rc = -EINVAL;
			s_vpr_e(sid,
				"Size mismatch: Dmabuf size: %zu Expected Size: %lu",
				dbuf->size, *buffer_size);
			msm_vidc_res_handle_fatal_hw_error(res,
					true);
			goto mem_buf_size_mismatch;
		}

		/* Prepare a dma buf for dma on the given device */
		attach = dma_buf_attach(dbuf, cb->dev);
		if (IS_ERR_OR_NULL(attach)) {
			rc = PTR_ERR(attach) ? PTR_ERR(attach) : -ENOMEM;
			s_vpr_e(sid, "Failed to attach dmabuf\n");
			goto mem_buf_attach_failed;
		}

		/*
		 * Get the scatterlist for the given attachment
		 * Mapping of sg is taken care by map attachment
		 */
		attach->dma_map_attrs = DMA_ATTR_DELAYED_UNMAP;
		/*
		 * We do not need dma_map function to perform cache operations
		 * on the whole buffer size and hence pass skip sync flag.
		 * We do the required cache operations separately for the
		 * required buffer size
		 */
		attach->dma_map_attrs |= DMA_ATTR_SKIP_CPU_SYNC;
		if (res->sys_cache_present)
			attach->dma_map_attrs |=
				DMA_ATTR_SYS_CACHE;

		table = dma_buf_map_attachment(attach, DMA_BIDIRECTIONAL);
		if (IS_ERR_OR_NULL(table)) {
			rc = PTR_ERR(table) ? PTR_ERR(table) : -ENOMEM;
			s_vpr_e(sid, "Failed to map table\n");
			goto mem_map_table_failed;
		}

		/* debug trace's need to be updated later */
		trace_msm_smem_buffer_iommu_op_start("MAP", 0, 0,
			align, *iova, *buffer_size);

		if (table->sgl) {
			*iova = table->sgl->dma_address;
			*buffer_size = table->sgl->dma_length;
		} else {
			s_vpr_e(sid, "sgl is NULL\n");
			rc = -ENOMEM;
			goto mem_map_sg_failed;
		}

		mapping_info->dev = cb->dev;
		mapping_info->domain = cb->domain;
		mapping_info->table = table;
		mapping_info->attach = attach;
		mapping_info->buf = dbuf;
		mapping_info->cb_info = (void *)cb;

		trace_msm_smem_buffer_iommu_op_end("MAP", 0, 0,
			align, *iova, *buffer_size);
	} else {
		s_vpr_h(sid, "iommu not present, use phys mem addr\n");
	}

	return 0;
mem_map_sg_failed:
	dma_buf_unmap_attachment(attach, table, DMA_BIDIRECTIONAL);
mem_map_table_failed:
	dma_buf_detach(dbuf, attach);
mem_buf_size_mismatch:
mem_buf_attach_failed:
mem_map_failed:
	return rc;
}

static int msm_dma_put_device_address(u32 flags,
	struct dma_mapping_info *mapping_info,
	enum hal_buffer buffer_type, u32 sid)
{
	int rc = 0;
	struct sg_table *table = NULL;
	dma_addr_t iova;
	unsigned long buffer_size;

	if (!mapping_info) {
		s_vpr_e(sid, "Invalid mapping_info\n");
		return -EINVAL;
	}

	if (!mapping_info->dev || !mapping_info->table ||
		!mapping_info->buf || !mapping_info->attach ||
		!mapping_info->cb_info) {
		s_vpr_e(sid, "%s: invalid params\n", __func__);
		return -EINVAL;
	}

	table = mapping_info->table;
	iova = table->sgl->dma_address;
	buffer_size = table->sgl->dma_length;
	trace_msm_smem_buffer_iommu_op_start("UNMAP", 0, 0,
			0, iova, buffer_size);
	dma_buf_unmap_attachment(mapping_info->attach,
		mapping_info->table, DMA_BIDIRECTIONAL);
	dma_buf_detach(mapping_info->buf, mapping_info->attach);
	trace_msm_smem_buffer_iommu_op_end("UNMAP", 0, 0, 0, 0, 0);

	mapping_info->dev = NULL;
	mapping_info->domain = NULL;
	mapping_info->table = NULL;
	mapping_info->attach = NULL;
	mapping_info->buf = NULL;
	mapping_info->cb_info = NULL;

	return rc;
}

struct dma_buf *msm_smem_get_dma_buf(int fd, u32 sid)
{
	struct dma_buf *dma_buf;

	dma_buf = dma_buf_get(fd);
	if (IS_ERR_OR_NULL(dma_buf)) {
		s_vpr_e(sid, "Failed to get dma_buf for %d, error %ld\n",
				fd, PTR_ERR(dma_buf));
		dma_buf = NULL;
	}

	return dma_buf;
}

void msm_smem_put_dma_buf(void *dma_buf, u32 sid)
{
	if (!dma_buf) {
		s_vpr_e(sid, "%s: NULL dma_buf\n", __func__);
		return;
	}

	dma_buf_put((struct dma_buf *)dma_buf);
}

int msm_smem_map_dma_buf(struct msm_vidc_inst *inst, struct msm_smem *smem)
{
	int rc = 0;

	dma_addr_t iova = 0;
	u32 temp = 0;
	unsigned long buffer_size = 0;
	unsigned long align = SZ_4K;
	struct dma_buf *dbuf;
	unsigned long ion_flags = 0;
	u32 b_type = HAL_BUFFER_INPUT | HAL_BUFFER_OUTPUT | HAL_BUFFER_OUTPUT2;

	if (!inst || !smem) {
		d_vpr_e("%s: invalid params: %pK %pK\n",
				__func__, inst, smem);
		rc = -EINVAL;
		goto exit;
	}

	if (smem->refcount) {
		smem->refcount++;
		goto exit;
	}

	dbuf = msm_smem_get_dma_buf(smem->fd, inst->sid);
	if (!dbuf) {
		rc = -EINVAL;
		goto exit;
	}

	smem->dma_buf = dbuf;

	rc = dma_buf_get_flags(dbuf, &ion_flags);
	if (rc) {
		s_vpr_e(inst->sid, "Failed to get dma buf flags: %d\n", rc);
		goto fail_map_dma_buf;
	}
	/* Generic exporters do not expose ION flags; let their CPU-access
	 * callbacks decide whether cache maintenance is needed.
	 */
	if (!dbuf->ops->get_flags || (ion_flags & ION_FLAG_CACHED))
		smem->flags |= SMEM_CACHED;

	if (ion_flags & ION_FLAG_SECURE)
		smem->flags |= SMEM_SECURE;

	if ((smem->buffer_type & b_type) &&
		!!(smem->flags & SMEM_SECURE) ^ !!(inst->flags & VIDC_SECURE)) {
		s_vpr_e(inst->sid, "Failed to map %s buffer with %s session\n",
			smem->flags & SMEM_SECURE ? "secure" : "non-secure",
			inst->flags & VIDC_SECURE ? "secure" : "non-secure");
		rc = -EINVAL;
		goto fail_map_dma_buf;
	}
	buffer_size = smem->size;

	rc = msm_dma_get_device_address(dbuf, align, &iova, &buffer_size,
			smem->flags, smem->buffer_type,	inst->session_type,
			&(inst->core->resources), &smem->mapping_info,
			inst->sid);
	if (rc) {
		s_vpr_e(inst->sid, "Failed to get device address: %d\n", rc);
		goto fail_map_dma_buf;
	}
	temp = (u32)iova;
	if ((dma_addr_t)temp != iova) {
		s_vpr_e(inst->sid, "iova(%pa) truncated to %#x", &iova, temp);
		rc = -EINVAL;
		goto fail_iova_truncation;
	}

	smem->device_addr = (u32)iova + smem->offset;

	smem->refcount++;
	return 0;

fail_iova_truncation:
	msm_dma_put_device_address(smem->flags, &smem->mapping_info,
			smem->buffer_type, inst->sid);
fail_map_dma_buf:
	msm_smem_put_dma_buf(dbuf, inst->sid);
exit:
	return rc;
}

int msm_smem_unmap_dma_buf(struct msm_vidc_inst *inst, struct msm_smem *smem)
{
	int rc = 0;

	if (!inst || !smem) {
		d_vpr_e("%s: invalid params: %pK %pK\n",
				__func__, inst, smem);
		rc = -EINVAL;
		goto exit;
	}

	if (smem->refcount) {
		smem->refcount--;
	} else {
		s_vpr_e(inst->sid,
			"unmap called while refcount is zero already\n");
		return -EINVAL;
	}

	if (smem->refcount)
		goto exit;

	rc = msm_dma_put_device_address(smem->flags, &smem->mapping_info,
		smem->buffer_type, inst->sid);
	if (rc) {
		s_vpr_e(inst->sid, "Failed to put device address: %d\n", rc);
		goto exit;
	}

	msm_smem_put_dma_buf(smem->dma_buf, inst->sid);

	smem->device_addr = 0x0;
	smem->dma_buf = NULL;

exit:
	return rc;
}

static int get_secure_flag_for_buffer_type(
	u32 session_type, enum hal_buffer buffer_type)
{
	switch (buffer_type) {
	case HAL_BUFFER_INPUT:
		if (session_type == MSM_VIDC_ENCODER)
			return ION_FLAG_CP_PIXEL;
		else
			return ION_FLAG_CP_BITSTREAM;
	case HAL_BUFFER_OUTPUT:
	case HAL_BUFFER_OUTPUT2:
		if (session_type == MSM_VIDC_ENCODER)
			return ION_FLAG_CP_BITSTREAM;
		else
			return ION_FLAG_CP_PIXEL;
	case HAL_BUFFER_INTERNAL_SCRATCH:
		return ION_FLAG_CP_BITSTREAM;
	case HAL_BUFFER_INTERNAL_SCRATCH_1:
		return ION_FLAG_CP_NON_PIXEL;
	case HAL_BUFFER_INTERNAL_SCRATCH_2:
		return ION_FLAG_CP_PIXEL;
	case HAL_BUFFER_INTERNAL_PERSIST:
		if (session_type == MSM_VIDC_ENCODER)
			return ION_FLAG_CP_NON_PIXEL;
		else
			return ION_FLAG_CP_BITSTREAM;
	case HAL_BUFFER_INTERNAL_PERSIST_1:
		return ION_FLAG_CP_NON_PIXEL;
	default:
		WARN(1, "No matching secure flag for buffer type : %x\n",
				buffer_type);
		return -EINVAL;
	}
}


/*
 * 6.18 has no ION: buffers come from the DMA-BUF system heaps (as the redwood audio port does).
 *
 * Content-protected memory is ordinary heap memory whose ownership is moved to a protection VMID
 * (vidc_cp_assign() below), which is what the stock "secure" ION heap did. Only the non-pixel class is
 * accepted: the encoder needs it for its persist buffer in every session. Bitstream/pixel protection belongs
 * to secure sessions, which need the TEE and stay refused.
 */
static struct dma_buf *vidc_dma_heap_alloc(size_t size, u32 ion_flags)
{
	static struct dma_heap *heaps[2];
	bool cached = ion_flags & ION_FLAG_CACHED;

	/*
	 * Non-pixel (encoder persist) and bitstream (secure decoder SCRATCH/PERSIST, bank VMID 9) are
	 * accepted; vidc_cp_assign() moves them to the bank's VMID. Pixel stays refused until the
	 * stock secure_pixel_cb (SID 0x2183, VMID 10) is qualified on its own.
	 */
	if ((ion_flags & ION_FLAG_SECURE) &&
	    !(ion_flags & (ION_FLAG_CP_NON_PIXEL | ION_FLAG_CP_BITSTREAM)))
		return ERR_PTR(-EOPNOTSUPP);
	/* HFI queues require an uncached CPU mapping: barriers alone cannot
	 * publish cached queue writes to the video firmware.
	 */
	if (!heaps[cached])
		heaps[cached] = dma_heap_find(cached ? "system" : "system-uncached");
	if (!heaps[cached])
		heaps[cached] = dma_heap_find(cached ? "qcom,system" : "qcom,system-uncached");
	if (!heaps[cached])
		return ERR_PTR(-ENODEV);
	return dma_heap_buffer_alloc(heaps[cached], size, O_RDWR, 0);
}

/*
 * Move the pages of a mapped buffer between HLOS and a content-protection VMID. While the VMID owns them
 * the kernel must not touch them (stage 2 fault), so this runs after the IOMMU mapping exists and before it
 * is torn down, and such buffers are never mapped into the kernel. On a partial failure the chunks already
 * moved are moved back; if that fails too the caller keeps the buffer alive forever.
 */
#define VIDC_CP_BATCH_REGIONS	32
#define VIDC_CP_BATCH_BYTES	SZ_2M

/*
 * One MP_ASSIGN call for up to VIDC_CP_BATCH_REGIONS physically contiguous runs (<= 2 MiB per call), as the
 * redwood secure heap does (#15). Was one call per 64 KB chunk: ~557 calls, ~0.6 s per secure session start.
 * Fills addr/size from *sg onwards; returns the number of regions and advances *sg / *idx past what it took.
 */
static unsigned int vidc_cp_batch(struct sg_table *table, struct scatterlist **sg, int *idx,
				  phys_addr_t *addr, size_t *size)
{
	unsigned int n = 0;
	size_t total = 0;

	while (*sg && *idx < (int)table->orig_nents) {
		phys_addr_t phys = sg_phys(*sg);
		size_t len = (*sg)->length;

		if (total + len > VIDC_CP_BATCH_BYTES && n)
			break;
		if (n && addr[n - 1] + size[n - 1] == phys) {
			size[n - 1] += len;
		} else {
			if (n == VIDC_CP_BATCH_REGIONS)
				break;
			addr[n] = phys;
			size[n] = len;
			n++;
		}
		total += len;
		*sg = sg_next(*sg);
		(*idx)++;
	}
	return n;
}

/*
 * Move the pages of a mapped buffer between HLOS and a content-protection VMID. While the VMID owns them
 * the kernel must not touch them (stage 2 fault), so this runs after the IOMMU mapping exists and before it
 * is torn down, and such buffers are never mapped into the kernel. On a partial failure the entries already
 * moved are moved back; if that fails too the caller keeps the buffer alive forever.
 */
static int vidc_cp_assign(struct sg_table *table, u32 vmid, bool protect,
			  bool keep_hlos, u32 alias, u32 sid)
{
	struct qcom_scm_vmperm to_cp[3] = { { vmid, QCOM_SCM_PERM_RW } };
	struct qcom_scm_vmperm to_hlos = { QCOM_SCM_VMID_HLOS, QCOM_SCM_PERM_RWX };
	unsigned int n_cp = 1;
	u64 cp_owners = BIT_ULL(vmid) |
		(keep_hlos ? BIT_ULL(QCOM_SCM_VMID_HLOS) : 0) |
		(alias ? BIT_ULL(alias) : 0);
	phys_addr_t addr[VIDC_CP_BATCH_REGIONS];
	size_t size[VIDC_CP_BATCH_REGIONS];
	struct scatterlist *sg;
	int idx = 0, done = 0, calls = 0, rc = 0;
	unsigned int n;

	if (alias)
		to_cp[n_cp++] = (struct qcom_scm_vmperm){ alias, QCOM_SCM_PERM_RW };
	if (keep_hlos)
		to_cp[n_cp++] = (struct qcom_scm_vmperm){ QCOM_SCM_VMID_HLOS, QCOM_SCM_PERM_RW };

	sg = table->sgl;
	while ((n = vidc_cp_batch(table, &sg, &idx, addr, size))) {
		u64 src = protect ? BIT_ULL(QCOM_SCM_VMID_HLOS) : cp_owners;

		rc = redwood_scm_assign_mem_regions(addr, size, n, &src,
						    protect ? to_cp : &to_hlos,
						    protect ? n_cp : 1);
		calls++;
		if (rc) {
			s_vpr_e(sid, "%s: entries %d..%d (%u regions) %s VMID %u failed: %d\n",
				__func__, done, idx - 1, n, protect ? "to" : "from", vmid, rc);
			break;
		}
		done = idx;
	}
	pr_debug("vidc-cp: sid=%u %d entries %s VMID %u in %d calls rc=%d\n",
		 sid, done, protect ? "to" : "from", vmid, calls, rc);
	if (!rc || !protect)
		return rc;
	/*
	 * Roll back [0, done). The batching is deterministic, so replaying it from the start gives the same
	 * batches, and 'done' is always the end of a successful one.
	 */
	sg = table->sgl;
	idx = 0;
	while (idx < done && (n = vidc_cp_batch(table, &sg, &idx, addr, size))) {
		u64 src = cp_owners;

		if (redwood_scm_assign_mem_regions(addr, size, n, &src, &to_hlos, 1))
			return -EADDRINUSE;	/* some memory is still owned by the VMID */
	}
	return rc;
}

static int alloc_dma_mem(size_t size, u32 align, u32 flags,
	enum hal_buffer buffer_type, int map_kernel,
	struct msm_vidc_platform_resources *res, u32 session_type,
	struct msm_smem *mem, u32 sid)
{
	dma_addr_t iova = 0;
	unsigned long buffer_size = 0;
	unsigned long heap_mask = 0;
	int rc = 0;
	int ion_flags = 0;
	struct dma_buf *dbuf = NULL;

	if (!res) {
		s_vpr_e(sid, "%s: NULL res\n", __func__);
		return -EINVAL;
	}

	align = ALIGN(align, SZ_4K);
	size = ALIGN(size, SZ_4K);

	if (is_iommu_present(res)) {
		if (flags & SMEM_ADSP) {
			s_vpr_h(sid, "Allocating from ADSP heap\n");
			heap_mask = ION_HEAP(ION_ADSP_HEAP_ID);
		} else {
			heap_mask = ION_HEAP(ION_SYSTEM_HEAP_ID);
		}
	} else {
		s_vpr_h(sid,
			"allocate shared memory from adsp heap size %zx align %d\n",
			size, align);
		heap_mask = ION_HEAP(ION_ADSP_HEAP_ID);
	}

	if (flags & SMEM_CACHED)
		ion_flags |= ION_FLAG_CACHED;

	/*
	 * As stock: the encoder's persist buffer is always non-pixel protected memory. A normal buffer
	 * there makes the codec fault on it (boot137: NOC error, VCODEC access fault, phone reset).
	 */
	if ((flags & SMEM_SECURE) ||
		(buffer_type == HAL_BUFFER_INTERNAL_PERSIST &&
		 session_type == MSM_VIDC_ENCODER)) {
		int secure_flag =
			get_secure_flag_for_buffer_type(
				session_type, buffer_type);
		if (secure_flag < 0) {
			rc = secure_flag;
			goto fail_shared_mem_alloc;
		}

		ion_flags |= ION_FLAG_SECURE | secure_flag;
		heap_mask = ION_HEAP(ION_SECURE_HEAP_ID);

		if (res->slave_side_cp) {
			heap_mask = ION_HEAP(ION_CP_MM_HEAP_ID);
			size = ALIGN(size, SZ_1M);
			align = ALIGN(size, SZ_1M);
		}
		flags |= SMEM_SECURE;
	}

	trace_msm_smem_buffer_dma_op_start("ALLOC", (u32)buffer_type,
		heap_mask, size, align, flags, map_kernel);
	if (flags & SMEM_SECURE)
		pr_debug("vidc-cp: sid=%u allocating %zu bytes type=%#x map_kernel=%d\n",
			sid, size, buffer_type, map_kernel);
	dbuf = vidc_dma_heap_alloc(size, ion_flags);
	if (IS_ERR_OR_NULL(dbuf)) {
		rc = IS_ERR(dbuf) ? PTR_ERR(dbuf) : -ENOMEM;
		s_vpr_e(sid, "Failed to allocate shared memory = %zx, %#x: %d\n",
			size, flags, rc);
		goto fail_shared_mem_alloc;
	}
	trace_msm_smem_buffer_dma_op_end("ALLOC", (u32)buffer_type,
		heap_mask, size, align, flags, map_kernel);

	mem->flags = flags;
	mem->buffer_type = buffer_type;
	mem->offset = 0;
	mem->size = size;
	mem->dma_buf = dbuf;
	mem->kvaddr = NULL;

	if (flags & SMEM_SECURE)
		pr_debug("vidc-cp: sid=%u heap allocated, mapping bank\n", sid);
	rc = msm_dma_get_device_address(dbuf, align, &iova,
			&buffer_size, flags, buffer_type,
			session_type, res, &mem->mapping_info, sid);
	if (rc) {
		s_vpr_e(sid, "Failed to get device address: %d\n",
			rc);
		goto fail_device_address;
	}
	mem->device_addr = (u32)iova;
	if ((dma_addr_t)mem->device_addr != iova) {
		s_vpr_e(sid, "iova(%pa) truncated to %#x",
			&iova, mem->device_addr);
		goto fail_device_address;
	}

	if (flags & SMEM_SECURE) {
		struct context_bank_info *cb = mem->mapping_info.cb_info;
		struct scatterlist *sg;
		unsigned long mapped = 0, off;
		bool keep_hlos = READ_ONCE(cp_keep_hlos);
		u32 alias;
		int i;

		pr_debug("vidc-cp: sid=%u bank mapped at %#x, assigning ownership\n",
			sid, mem->device_addr);
		if (map_kernel || !cb || !cb->secure_vmid) {
			s_vpr_e(sid, "%s: no protection VMID for buffer type %#x\n",
				__func__, buffer_type);
			rc = -EINVAL;
			goto fail_cp_assign;
		}
		for_each_sgtable_sg(mem->mapping_info.table, sg, i) {
			for (off = 0; off < sg->length; off += PAGE_SIZE) {
				phys_addr_t expected = sg_phys(sg) + off;
				phys_addr_t actual = iommu_iova_to_phys(cb->domain,
						mem->device_addr + mapped);

				if (actual != expected) {
					pr_err("vidc-cp: IOVA %#lx maps to %pa, expected %pa\n",
						mem->device_addr + mapped, &actual, &expected);
					rc = -EFAULT;
					goto fail_cp_assign;
				}
				mapped += PAGE_SIZE;
			}
		}
		pr_debug("vidc-cp: sid=%u verified %lu mapped pages at %#x\n",
			sid, mapped / PAGE_SIZE, mem->device_addr);
		pr_debug("vidc-cp: sid=%u retaining HLOS access=%d\n", sid, keep_hlos);
		alias = READ_ONCE(cp_alias_vmid);
		if (alias && alias != cb->secure_vmid) {
			struct context_bank_info *acb, *found = NULL;
			unsigned long aoff = 0;

			list_for_each_entry(acb, &res->context_banks, list)
				if (acb->secure_vmid == alias && acb->domain)
					found = acb;
			if (!found) {
				pr_err("vidc-cp: sid=%u no bank with VMID %u for alias\n", sid, alias);
				alias = 0;
			} else {
				for_each_sgtable_sg(mem->mapping_info.table, sg, i) {
					rc = iommu_map(found->domain, mem->device_addr + aoff, sg_phys(sg),
						       sg->length, IOMMU_READ | IOMMU_WRITE, GFP_KERNEL);
					if (rc)
						break;
					aoff += sg->length;
				}
				pr_debug("vidc-cp: sid=%u alias %lu bytes at %#x in %s (VMID %u) rc=%d\n",
					sid, aoff, mem->device_addr, found->name, alias, rc);
				if (rc) {
					if (aoff)
						iommu_unmap(found->domain, mem->device_addr, aoff);
					goto fail_cp_assign;
				}
				mem->alias_cb = found;
			}
		}
		if (mem->alias_cb && READ_ONCE(cp_alias_map_only)) {
			pr_debug("vidc-cp: sid=%u alias map-only: ownership stays VMID %u\n",
				sid, cb->secure_vmid);
			alias = 0;
		}
		rc = vidc_cp_assign(mem->mapping_info.table, cb->secure_vmid, true,
				    keep_hlos, alias, sid);
		if (rc && mem->alias_cb) {
			iommu_unmap(((struct context_bank_info *)mem->alias_cb)->domain,
				    mem->device_addr, size);
			mem->alias_cb = NULL;
		}
		if (rc == -EADDRINUSE) {
			/* part of it is still owned by the VMID: never free or reuse this memory */
			s_vpr_e(sid, "%s: leaking %zu bytes stuck in VMID %u\n",
				__func__, size, cb->secure_vmid);
			return rc;
		}
		if (rc)
			goto fail_cp_assign;
		mem->assigned_vmid = cb->secure_vmid;
		mem->assigned_hlos = keep_hlos;
		mem->alias_vmid = alias;
		s_vpr_h(sid, "%s: %zu bytes at %#x owned by VMID %u\n",
			__func__, size, mem->device_addr, cb->secure_vmid);
		if (cp_handoff_delay_ms) {
			unsigned int delay = min(cp_handoff_delay_ms, 1000U);

			pr_debug("vidc-cp: sid=%u ownership complete, delaying firmware %u ms\n",
				sid, delay);
			msleep(delay);
			pr_debug("vidc-cp: sid=%u handoff delay complete\n", sid);
		}
	}

	if (map_kernel) {
		dma_buf_begin_cpu_access(dbuf, DMA_BIDIRECTIONAL);
		rc = dma_buf_vmap_unlocked(dbuf, &mem->dmabuf_map);
		if (rc) {
			s_vpr_e(sid, "Failed to map shared mem in kernel\n");
			rc = -EIO;
			goto fail_map;
		}
		mem->kvaddr = mem->dmabuf_map.vaddr;
	}

	s_vpr_h(sid,
		"%s: dma_buf = %pK, inode = %lu, ref = %ld, device_addr = %x, size = %d, kvaddr = %pK, buffer_type = %#x, flags = %#lx\n",
		__func__, mem->dma_buf, (dbuf ? file_inode(dbuf->file)->i_ino : -1),
		(dbuf ? file_count(dbuf->file) : -1), mem->device_addr, mem->size,
		mem->kvaddr, mem->buffer_type, mem->flags);
	return rc;

fail_map:
	if (map_kernel)
		dma_buf_end_cpu_access(dbuf, DMA_BIDIRECTIONAL);
fail_cp_assign:
	if (mem->device_addr) {
		msm_dma_put_device_address(flags, &mem->mapping_info, buffer_type, sid);
		mem->device_addr = 0x0;
	}
fail_device_address:
	dma_buf_put(dbuf);
fail_shared_mem_alloc:
	return rc;
}

static int free_dma_mem(struct msm_smem *mem, u32 sid)
{
	struct dma_buf *dbuf = NULL;

	dbuf = (struct dma_buf *)mem->dma_buf;
	s_vpr_h(sid,
		"%s: dma_buf = %pK, inode = %lu, ref = %ld, device_addr = %x, size = %d, kvaddr = %pK, buffer_type = %#x\n",
		__func__, dbuf, (dbuf ? file_inode(dbuf->file)->i_ino : -1),
		(dbuf ? file_count(dbuf->file) : -1), mem->device_addr,
		mem->size, mem->kvaddr, mem->buffer_type);

	if (mem->assigned_vmid) {
		/* back to HLOS first: unmapping and freeing touch the pages */
		if (vidc_cp_assign(mem->mapping_info.table, mem->assigned_vmid, false,
				   mem->assigned_hlos, mem->alias_vmid, sid)) {
			s_vpr_e(sid, "%s: %u bytes stay owned by VMID %u, leaking the buffer\n",
				__func__, mem->size, mem->assigned_vmid);
			mem->device_addr = 0x0;
			mem->dma_buf = NULL;
			return 0;
		}
		mem->assigned_vmid = 0;
		mem->assigned_hlos = false;
		mem->alias_vmid = 0;
		if (mem->alias_cb) {
			iommu_unmap(((struct context_bank_info *)mem->alias_cb)->domain,
				    mem->device_addr, mem->size);
			mem->alias_cb = NULL;
		}
	}

	if (mem->device_addr) {
		msm_dma_put_device_address(mem->flags,
			&mem->mapping_info, mem->buffer_type, sid);
		mem->device_addr = 0x0;
	}

	if (mem->kvaddr) {
		dma_buf_vunmap_unlocked(dbuf, &mem->dmabuf_map);
		mem->kvaddr = NULL;
		dma_buf_end_cpu_access(dbuf, DMA_BIDIRECTIONAL);
	}

	if (dbuf) {
		trace_msm_smem_buffer_dma_op_start("FREE",
				(u32)mem->buffer_type, -1, mem->size, -1,
				mem->flags, -1);
		dma_buf_put(dbuf);
		mem->dma_buf = NULL;
		trace_msm_smem_buffer_dma_op_end("FREE", (u32)mem->buffer_type,
			-1, mem->size, -1, mem->flags, -1);
	}

	return 0;
}

int msm_smem_alloc(size_t size, u32 align, u32 flags,
	enum hal_buffer buffer_type, int map_kernel,
	void *res, u32 session_type, struct msm_smem *smem, u32 sid)
{
	int rc = 0;

	if (!smem || !size) {
		s_vpr_e(sid, "%s: NULL smem or %d size\n",
			__func__, (u32)size);
		return -EINVAL;
	}

	rc = alloc_dma_mem(size, align, flags, buffer_type, map_kernel,
				(struct msm_vidc_platform_resources *)res,
				session_type, smem, sid);

	return rc;
}

int msm_smem_free(struct msm_smem *smem, u32 sid)
{
	int rc = 0;

	if (!smem) {
		s_vpr_e(sid, "NULL smem passed\n");
		return -EINVAL;
	}
	rc = free_dma_mem(smem, sid);

	return rc;
};

int msm_smem_cache_operations(struct dma_buf *dbuf,
	enum smem_cache_ops cache_op, unsigned long offset,
	unsigned long size, u32 sid)
{
	int rc = 0;
	unsigned long flags = 0;

	if (!dbuf) {
		s_vpr_e(sid, "%s: invalid params\n", __func__);
		return -EINVAL;
	}

	/* Only an exporter that supplies ION flags can identify an uncached
	 * buffer this way. System heaps have no get_flags callback.
	 */
	rc = dma_buf_get_flags(dbuf, &flags);
	if (rc) {
		s_vpr_e(sid, "%s: dma_buf_get_flags failed, err %d\n",
			__func__, rc);
		return rc;
	} else if (dbuf->ops->get_flags && !(flags & ION_FLAG_CACHED)) {
		return rc;
	}

	switch (cache_op) {
	case SMEM_CACHE_CLEAN:
	case SMEM_CACHE_CLEAN_INVALIDATE:
		if (dbuf->ops->begin_cpu_access_partial)
			rc = dma_buf_begin_cpu_access_partial(dbuf, DMA_TO_DEVICE,
					offset, size);
		else
			rc = dma_buf_begin_cpu_access(dbuf, DMA_TO_DEVICE);
		if (rc)
			break;
		if (dbuf->ops->end_cpu_access_partial)
			rc = dma_buf_end_cpu_access_partial(dbuf, DMA_TO_DEVICE,
					offset, size);
		else
			rc = dma_buf_end_cpu_access(dbuf, DMA_TO_DEVICE);
		break;
	case SMEM_CACHE_INVALIDATE:
		if (dbuf->ops->begin_cpu_access_partial)
			rc = dma_buf_begin_cpu_access_partial(dbuf, DMA_FROM_DEVICE,
					offset, size);
		else
			rc = dma_buf_begin_cpu_access(dbuf, DMA_FROM_DEVICE);
		if (rc)
			break;
		if (dbuf->ops->end_cpu_access_partial)
			rc = dma_buf_end_cpu_access_partial(dbuf, DMA_FROM_DEVICE,
					offset, size);
		else
			rc = dma_buf_end_cpu_access(dbuf, DMA_FROM_DEVICE);
		break;
	default:
		s_vpr_e(sid, "%s: cache (%d) operation not supported\n",
			__func__, cache_op);
		rc = -EINVAL;
		break;
	}

	return rc;
}

struct context_bank_info *msm_smem_get_context_bank(u32 session_type,
	bool is_secure, struct msm_vidc_platform_resources *res,
	enum hal_buffer buffer_type, u32 sid)
{
	struct context_bank_info *cb = NULL, *match = NULL;

	/*
	 * HAL_BUFFER_INPUT is directly mapped to bitstream CB in DT
	 * as the buffer type structure was initially designed
	 * just for decoder. For Encoder, input should be mapped to
	 * yuvpixel CB. Persist is mapped to nonpixel CB.
	 * So swap the buffer types just in this local scope.
	 */
	if (is_secure && session_type == MSM_VIDC_ENCODER) {
		if (buffer_type == HAL_BUFFER_INPUT)
			buffer_type = HAL_BUFFER_OUTPUT;
		else if (buffer_type == HAL_BUFFER_OUTPUT)
			buffer_type = HAL_BUFFER_INPUT;
		else if (buffer_type == HAL_BUFFER_INTERNAL_PERSIST)
			buffer_type = HAL_BUFFER_INTERNAL_PERSIST_1;
	}

	mutex_lock(&res->cb_lock);
	if (is_secure && session_type == MSM_VIDC_ENCODER &&
	    buffer_type == HAL_BUFFER_INTERNAL_PERSIST_1 && READ_ONCE(cp_persist_vmid)) {
		list_for_each_entry(cb, &res->context_banks, list)
			if (cb->is_secure && cb->secure_vmid == READ_ONCE(cp_persist_vmid))
				match = cb;
		if (match) {
			mutex_unlock(&res->cb_lock);
			pr_debug("vidc-cp: encoder persist -> %s (VMID %u) by cp_persist_vmid\n",
				match->name, match->secure_vmid);
			return match;
		}
	}
	list_for_each_entry(cb, &res->context_banks, list) {
		if (cb->is_secure == is_secure &&
				cb->buffer_type & buffer_type) {
			match = cb;
			break;
		}
	}
	mutex_unlock(&res->cb_lock);
	if (!match)
		s_vpr_e(sid,
			"%s: cb not found for buffer_type %x, is_secure %d\n",
			__func__, buffer_type, is_secure);

	return match;
}

int msm_smem_memory_prefetch(struct msm_vidc_inst *inst)
{
	/*
	 * 6.18 redwood: no ION secure heap (secure video needs the TEE, which is
	 * off), so there is nothing to prefetch or drain.
	 */
	if (!inst)
		return -EINVAL;
	return 0;
}

int msm_smem_memory_drain(struct msm_vidc_inst *inst)
{
	/*
	 * 6.18 redwood: no ION secure heap (secure video needs the TEE, which is
	 * off), so there is nothing to prefetch or drain.
	 */
	if (!inst)
		return -EINVAL;
	return 0;
}
