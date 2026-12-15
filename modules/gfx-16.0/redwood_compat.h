/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * redwood (sm7325) KGSL on android17-6.18: declarations for the Qualcomm vendor-kernel
 * functions KGSL uses. They are implemented in redwood_compat.c on top of mainline
 * (qcom_scm, io-pgtable, adreno-smmu-priv). Force-included by config/gki_redwood.conf.
 */
#ifndef __REDWOOD_COMPAT_H
#define __REDWOOD_COMPAT_H

#include <linux/types.h>
#include <linux/mm.h>
#include <linux/qcom-io-pgtable.h>

/* removed in 6.18; KGSL only walks pages inside one allocation */
#ifndef nth_page
#define nth_page(page, n)	((page) + (n))
#endif

int qcom_scm_kgsl_set_smmu_aperture(unsigned int num_context_bank);
int qcom_scm_kgsl_set_smmu_lpac_aperture(unsigned int num_context_bank);
int qcom_scm_kgsl_init_regs(u32 gpu_req);
int qcom_scm_kgsl_dcvs_tuning(u32 mingap, u32 penalty, u32 numbusy);
int qcom_scm_pas_shutdown_retry(u32 peripheral);
int qcom_scm_io_reset(void);
bool qcom_scm_dcvs_core_available(void);
bool qcom_scm_dcvs_ca_available(void);
int qcom_scm_dcvs_reset(void);
int qcom_scm_dcvs_init_v2(phys_addr_t addr, size_t size, int *version);
int qcom_scm_dcvs_init_ca_v2(phys_addr_t addr, size_t size);
int qcom_scm_dcvs_update(int level, s64 total_time, s64 busy_time);
int qcom_scm_dcvs_update_v2(int level, s64 total_time, s64 busy_time);
int qcom_scm_dcvs_update_ca_v2(int level, s64 total_time, s64 busy_time, int context_count);



/*
 * m3n first-open trace: print a marker and wait so the adb dmesg stream gets it out before a
 * possible hard reset in the next step. Enable with KGSL_REDWOOD_TRACE=1.
 */
#include <linux/printk.h>
#include <linux/delay.h>
struct iommu_domain;
void arm_smmu_redwood_dump(struct iommu_domain *domain);
#ifdef KGSL_REDWOOD_TRACE
#define RWSTEP(s)	do { pr_emerg("rwgpu: %s: %s\n", __func__, s); msleep(300); } while (0)
#else
#define RWSTEP(s)	do { } while (0)
#endif

#endif
