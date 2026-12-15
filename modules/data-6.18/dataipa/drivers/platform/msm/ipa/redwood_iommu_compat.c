// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood m4-data: the QTI qcom-iommu-util query the downstream IPA uses to learn a context bank's mapping mode.
 * android17-6.18 has the mainline arm-smmu only (no qcom_iommu_ops), so answer from the generic domain type:
 * identity domain = S1 bypass, everything else = normal translated mapping (not "fast", not atomic).
 */
#include <linux/iommu.h>
#include <linux/qcom-iommu-util.h>

int qcom_iommu_get_mappings_configuration(struct iommu_domain *domain)
{
	if (!domain)
		return -EINVAL;
	return domain->type == IOMMU_DOMAIN_IDENTITY ? QCOM_IOMMU_MAPPING_CONF_S1_BYPASS : 0;
}
