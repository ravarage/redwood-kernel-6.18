/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * redwood (sm7325) SDE on android17-6.18: the Qualcomm vendor-kernel functions SDE calls that
 * mainline does not have. Force-included through config/gki_redwooddispconf.h.
 */
#ifndef __REDWOOD_SDE_COMPAT_H
#define __REDWOOD_SDE_COMPAT_H

#include <linux/errno.h>
#include <linux/types.h>

struct device;
struct llcc_slice_desc;

/*
 * Vendor wrapper; the mainline call refuses DMA API domains (WARN), and this one is one. The handler
 * only adds log lines, arm-smmu reports context faults itself.
 */
#define qcom_iommu_set_fault_handler(domain, handler, token)	do { (void)(handler); } while (0)

/* no secure display on this port: SDE reports the error and stays non-secure */
static inline int qcom_scm_mem_protect_sd_ctrl(u32 devid, phys_addr_t addr, size_t size, u32 flags)
{
	return -EOPNOTSUPP;
}

/* socinfo part info: "not available", SDE treats the display part as present */
#define PART_DISPLAY	0
static inline int socinfo_get_part_info(int part)
{
	return -ENODEV;
}

static inline int socinfo_get_part_count(int part)
{
	return 0;
}

static inline int socinfo_get_subpart_info(int part, u32 *info, int count)
{
	return -ENODEV;
}

/* SDE_FEATURE_SYS_CACHE_STALING is not set on yupik, these never run */
struct llcc_staling_mode_params {
	int unused;
};

static inline int llcc_configure_staling_mode(struct llcc_slice_desc *slice,
					      struct llcc_staling_mode_params *params)
{
	return -EOPNOTSUPP;
}

static inline int llcc_notif_staling_inc_counter(struct llcc_slice_desc *slice)
{
	return -EOPNOTSUPP;
}

/*
 * Display RSC needs vendor rpmh solver calls that mainline does not have. Only reachable with an
 * sde_rsc node in the DT; the redwood bring-up DT has none.
 */
static inline int rpmh_mode_solver_set(const struct device *dev, bool enable)
{
	return 0;
}

static inline int rpmh_write_sleep_and_wake(const struct device *dev)
{
	return 0;
}

#endif
