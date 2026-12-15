// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood (sm7325) KGSL on android17-6.18: the Qualcomm vendor-kernel functions KGSL needs,
 * on top of mainline. The GPU SMMU (qcom adreno-smmu) gives KGSL context bank 0 / ASID 0 for
 * the user context; per-process page tables use mainline io-pgtable like msm_iommu.c does.
 * DCVS: the msm-adreno-tz TZ calls are answered in software (redwood_dcvs()).
 */
#include <linux/clk.h>
#include <linux/clk/qcom.h>
#include <linux/errno.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/iommu.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/io-pgtable.h>
#include <linux/qcom-iommu-util.h>
#include <linux/scatterlist.h>

#include "redwood_compat.h"

int qcom_scm_kgsl_set_smmu_aperture(unsigned int num_context_bank)
{
	if (!qcom_scm_set_gpu_smmu_aperture_is_available())
		return -EOPNOTSUPP;
	return qcom_scm_set_gpu_smmu_aperture(num_context_bank);
}

int qcom_scm_kgsl_set_smmu_lpac_aperture(unsigned int num_context_bank)
{
	return -EOPNOTSUPP;
}

int qcom_scm_kgsl_init_regs(u32 gpu_req)
{
	return qcom_scm_gpu_init_regs(gpu_req);
}

int qcom_scm_kgsl_dcvs_tuning(u32 mingap, u32 penalty, u32 numbusy)
{
	return -EOPNOTSUPP;
}

int qcom_scm_pas_shutdown_retry(u32 peripheral)
{
	return qcom_scm_pas_shutdown(peripheral);
}

int qcom_scm_io_reset(void)
{
	return -EOPNOTSUPP;
}

/*
 * Software stand-in for the TZ GPU DCVS algorithm (msm-adreno-tz asks TZ for a level change; this
 * firmware call is not available on mainline). Returns the change of the power level index:
 * -1 = one level faster (index 0 is the fastest), +1 = one level slower, 0 = stay.
 */
#define REDWOOD_DCVS_UP_PCT	75
#define REDWOOD_DCVS_DOWN_PCT	30
#define REDWOOD_DCVS_JUMP_PCT	90

extern int redwood_display_get_refresh_rate(void);
static int (*redwood_get_fps_fn)(void);
static bool redwood_fps_probed;

static int redwood_dcvs(int level, s64 total_time, s64 busy_time)
{
	s64 pct;
	int (*get_fps)(void);
	int fps;

	if (total_time <= 0)
		return 0;

	if (unlikely(!READ_ONCE(redwood_fps_probed))) {
		WRITE_ONCE(redwood_get_fps_fn,
			   symbol_get(redwood_display_get_refresh_rate));
		WRITE_ONCE(redwood_fps_probed, true);
	}
	get_fps = READ_ONCE(redwood_get_fps_fn);
	fps = get_fps ? get_fps() : 120;
	if (fps >= 120)
		busy_time += (busy_time >> 1);
	else if (fps == 90)
		busy_time += (busy_time >> 2);

	pct = div64_s64(busy_time * 100, total_time);
	if (pct >= REDWOOD_DCVS_JUMP_PCT && level > 1)
		return -2;
	if (pct >= REDWOOD_DCVS_UP_PCT && level > 0)
		return -1;
	if (pct <= REDWOOD_DCVS_DOWN_PCT)
		return 1;
	return 0;
}

bool qcom_scm_dcvs_core_available(void)
{
	return true;	/* answered by redwood_dcvs() below, not by TZ */
}

bool qcom_scm_dcvs_ca_available(void)
{
	return false;
}

int qcom_scm_dcvs_reset(void)
{
	return 0;
}

int qcom_scm_dcvs_init_v2(phys_addr_t addr, size_t size, int *version)
{
	if (version)
		*version = 0;
	return 0;
}

int qcom_scm_dcvs_init_ca_v2(phys_addr_t addr, size_t size)
{
	return -EOPNOTSUPP;
}

int qcom_scm_dcvs_update(int level, s64 total_time, s64 busy_time)
{
	return redwood_dcvs(level, total_time, busy_time);
}

int qcom_scm_dcvs_update_v2(int level, s64 total_time, s64 busy_time)
{
	return redwood_dcvs(level, total_time, busy_time);
}

int qcom_scm_dcvs_update_ca_v2(int level, s64 total_time, s64 busy_time, int context_count)
{
	return redwood_dcvs(level, total_time, busy_time);
}

struct io_pgtable_ops *qcom_alloc_io_pgtable_ops(enum io_pgtable_fmt fmt,
						 struct qcom_io_pgtable_info *pgtbl_info,
						 void *cookie)
{
	if (fmt == QCOM_ARM_64_LPAE_S1)
		fmt = ARM_64_LPAE_S1;
	return alloc_io_pgtable_ops(fmt, &pgtbl_info->cfg, cookie);
}

void qcom_free_io_pgtable_ops(struct io_pgtable_ops *ops)
{
	free_io_pgtable_ops(ops);
}

int qcom_arm_lpae_map_sg(struct io_pgtable_ops *ops, unsigned long iova,
			 struct scatterlist *sg, unsigned int nents, int prot,
			 gfp_t gfp, size_t *mapped)
{
	struct scatterlist *s;
	unsigned int i;
	int ret = 0;

	*mapped = 0;
	for_each_sg(sg, s, nents, i) {
		phys_addr_t pa = sg_phys(s);
		size_t len = s->length, done;

		while (len) {
			/* largest page size that fits alignment and length */
			size_t pgsize = (IS_ALIGNED(iova | pa, SZ_2M) && len >= SZ_2M) ?
					SZ_2M : SZ_4K;
			size_t count = (pgsize == SZ_2M) ? len / SZ_2M : len / SZ_4K;

			done = 0;
			ret = ops->map_pages(ops, iova, pa, pgsize, count, prot, gfp, &done);
			iova += done;
			pa += done;
			len -= done;
			*mapped += done;
			if (ret)
				return ret;
			if (!done)
				return -EINVAL;
		}
	}
	return ret;
}

size_t qcom_arm_lpae_unmap_pages(struct io_pgtable_ops *ops, unsigned long iova,
				 size_t pgsize, size_t pgcount,
				 struct iommu_iotlb_gather *gather)
{
	return ops->unmap_pages(ops, iova, pgsize, pgcount, gather);
}

int qcom_skip_tlb_management(struct device *dev, bool skip)
{
	return 0;
}

int qcom_iommu_get_context_bank_nr(struct iommu_domain *domain)
{
	return 0;
}

int qcom_iommu_get_asid_nr(struct iommu_domain *domain)
{
	return 0;
}

int qcom_iommu_set_secure_vmid(struct iommu_domain *domain, enum vmid vmid)
{
	return -EOPNOTSUPP;
}

int qcom_iommu_set_fault_model(struct iommu_domain *domain, int fault_model)
{
	return 0;
}

/* vendor clock debug dump: nothing to dump on mainline */
void qcom_clk_dump(struct clk *clk, struct regulator *regulator, bool calltrace)
{
}
