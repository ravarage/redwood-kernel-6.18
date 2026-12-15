// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood (sm7325) SDE on android17-6.18: symbols SDE needs that exist only with HFI (newer SoCs,
 * never used on yupik) or in the vendor pinctrl driver.
 */
#include <linux/errno.h>
#include <linux/gpio.h>
#include <linux/gpio/driver.h>
#include <linux/ioport.h>
#include <linux/mm.h>
#include <linux/slab.h>
#include <linux/pinctrl/qcom-pinctrl.h>
#include <drm/drm_device.h>

#include <linux/clk/qcom.h>
#include <linux/qcom-iommu-util.h>
#include <linux/soc/qcom/spmi-pmic-arb.h>

#include "msm_drv.h"
#include "sde/hfi/hfi_kms.h"
#include "sde/sde_kms.h"
#include "hfi/hfi_msm_drv.h"
#include "hfi/hfi_utils.h"
#include "dsi/dsi_display.h"
#include "dsi/hfi/dsi_hfi.h"
#include "dsi/hfi/dsi_display_hfi.h"

/* sc7280 TLMM: one 4 KiB register tile per pin from the base of the tlmm node */
#define REDWOOD_TLMM_BASE	0x0f100000
#define REDWOOD_TLMM_PIN_SIZE	0x1000

bool msm_gpio_get_pin_address(unsigned int gpio, struct resource *res)
{
	struct gpio_desc *desc = gpio_to_desc(gpio);
	struct gpio_chip *chip = desc ? gpiod_to_chip(desc) : NULL;

	if (!chip || !res)
		return false;
	res->start = REDWOOD_TLMM_BASE + (gpio - chip->base) * REDWOOD_TLMM_PIN_SIZE;
	res->end = res->start + REDWOOD_TLMM_PIN_SIZE - 1;
	res->flags = IORESOURCE_MEM;
	return true;
}

int hfi_msm_drv_hfi_init(struct msm_drm_private *priv, bool in_trusted_vm)
{
	return -ENODEV;
}

int hfi_kms_reg_client(struct drm_device *dev)
{
	return -ENODEV;
}

int hfi_kms_get_catalog_data(struct hfi_kms *hfi_kms)
{
	return -ENODEV;
}

int hfi_kms_get_uidle_status(struct hfi_kms *hfi_kms, bool *uidle_enabled, u32 *uidle_state)
{
	return -ENODEV;
}

int hfi_kms_send_trace_cfg(struct hfi_kms *hfi_kms, u32 enable)
{
	return -ENODEV;
}

int hfi_kms_set_reg_dma_buffer(struct hfi_kms *hfi_kms, struct sde_reg_dma_buffer *buf)
{
	return -ENODEV;
}

int hfi_kms_set_uidle_disable(struct hfi_kms *hfi_kms, bool disable)
{
	return -ENODEV;
}

int hfi_kms_set_uidle_perf_cnt(struct hfi_kms *hfi_kms, u32 cnt)
{
	return -ENODEV;
}

int hfi_kms_set_vm_state(struct drm_crtc *crtc, struct drm_crtc_state *crtc_state,	enum hfi_device_res_state vm_state)
{
	return -ENODEV;
}

/* the MSM_DISP_OP_HWIO half of the HFI file's function; yupik never runs MSM_DISP_OP_HFI */
void dsi_display_setup_ops(struct dsi_display *display)
{
	display->display_ops.display_prepare[MSM_DISP_OP_HWIO] = dsi_display_prepare;
	display->display_ops.display_enable[MSM_DISP_OP_HWIO] = dsi_display_enable;
	display->display_ops.post_enable[MSM_DISP_OP_HWIO] = dsi_display_post_enable;
	display->display_ops.pre_disable[MSM_DISP_OP_HWIO] = dsi_display_pre_disable;
	display->display_ops.display_disable[MSM_DISP_OP_HWIO] = dsi_display_disable;
	display->display_ops.display_unprepare[MSM_DISP_OP_HWIO] = dsi_display_unprepare;
}

/* the call sites below are all behind disp_op == MSM_DISP_OP_HFI */
int dsi_hfi_host_transfer_sub(struct mipi_dsi_host *host, struct dsi_cmd_desc *cmd)
{
	return -ENODEV;
}

int dsi_display_hfi_setup_hfi(struct dsi_display *display, struct hfi_adapter_t *hfi_host)
{
	return -ENODEV;
}

int dsi_hfi_panel_init(struct dsi_display *display, struct dsi_panel *panel)
{
	return -ENODEV;
}

int dsi_hfi_add_dsi_cmd_remap(struct dsi_display *display, u32 *cmd_remap_table, u32 size, bool resp_req)
{
	return -ENODEV;
}

enum hfi_panel_esd_status_mode dsi_get_esd_status_mode_helper(enum esd_check_status_mode mode)
{
	return 0;
}

int hfi_util_u32_prop_helper_add_prop(struct hfi_util_u32_prop_helper *prop_helper, u32 prop_id,
				      enum hfi_util_prop_type type, const void *prop_value, u32 sz)
{
	return -ENODEV;
}

int hfi_util_u32_prop_helper_add_prop_by_obj(struct hfi_util_u32_prop_helper *prop_helper, u32 prop_id,
					     u32 obj_id, enum hfi_util_prop_type type,
					     const void *prop_value, u32 sz)
{
	return -ENODEV;
}

/* only with a "qcom,pmic-arb-address" DT property, which the redwood DT does not use */
int spmi_pmic_arb_map_address(const struct device *dev, u32 spmi_address, struct resource *res_out)
{
	return -ENODEV;
}

/* memory retention flags of the MDP clock: not available on the mainline branch clock ops */
int qcom_clk_set_flags(struct clk *clk, unsigned long flags)
{
	return 0;
}

int dsi_hfi_add_rt_custom_dcs_cmd(struct dsi_display *display, enum dsi_cmd_set_type cmd_type,
				  const u8 *data, u32 length, enum dsi_cmd_set_state state)
{
	return -ENODEV;
}

int dsi_hfi_send_dcs_cmd_set_replace_cmd(struct dsi_display *display, bool resp_req)
{
	return -ENODEV;
}

int dsi_hfi_exec_dcs_cmd_type(struct dsi_display *display, u32 cmd_type, bool resp_req)
{
	return -ENODEV;
}

/* hfi/hfi_msm_drv.c: the common driver allocates this on every target */
int hfi_msm_drv_init(struct drm_device *ddev)
{
	struct msm_drm_hfi_private *hfi_priv;
	struct msm_drm_private *priv;

	if (!ddev)
		return -EINVAL;

	hfi_priv = kvzalloc(sizeof(*hfi_priv), GFP_KERNEL);
	if (!hfi_priv)
		return -EINVAL;

	priv = ddev->dev_private;
	hfi_priv->base = priv;
	priv->hfi_priv = hfi_priv;

	return 0;
}

/*
 * Vendor SMMU calls for the display handoff to a trusted VM (no such VM here): the SIDs stay mapped
 * and the mainline attach already enables stage 1 translation.
 */
int qcom_iommu_sid_switch(struct device *dev, enum sid_switch_direction dir)
{
	return 0;
}

int qcom_iommu_enable_s1_translation(struct iommu_domain *domain)
{
	return 0;
}
