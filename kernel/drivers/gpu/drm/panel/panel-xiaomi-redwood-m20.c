// SPDX-License-Identifier: GPL-2.0-only
/*
 * Xiaomi redwood (POCO X5 Pro 5G) "m20 36 02 0a" 1080x2400 DSC video mode AMOLED panel.
 * Init sequence, timings and DSC parameters from Xiaomi's
 * dsi-panel-m20-36-02-0a-dsc-vid.dtsi (redwood 5.4 kernel).
 */

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/regulator/consumer.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>

#include <drm/display/drm_dsc.h>
#include <drm/display/drm_dsc_helper.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>
#include <drm/drm_probe_helper.h>

#include <video/mipi_display.h>

struct xiaomi_m20 {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct drm_dsc_config dsc;
	struct gpio_desc *reset_gpio;
	struct regulator_bulk_data *supplies;
};

/* m3j bring-up: 1 = continuous HS clock lane instead of non-continuous */
static bool clk_cont;
module_param(clk_cont, bool, 0444);

static const struct regulator_bulk_data xiaomi_m20_supplies[] = {
	{ .supply = "vddio" },
	{ .supply = "dvdd" },
	{ .supply = "vdd" },
};

/*
 * Downstream sde_dsc_helper.c uses Novatek nt37703 RC tables for panel id
 * 0x4D3230003602 (this panel); row DSC_V12_444_10BPC_8BPP.
 */
static const u8 xiaomi_m20_rc_min_qp[DSC_NUM_BUF_RANGES] = {
	0, 4, 5, 5, 7, 7, 7, 7, 7, 8, 9, 9, 9, 12, 16 };
static const u8 xiaomi_m20_rc_max_qp[DSC_NUM_BUF_RANGES] = {
	8, 8, 9, 10, 11, 11, 11, 12, 13, 14, 14, 15, 15, 16, 17 };
static const s8 xiaomi_m20_rc_bpg[DSC_NUM_BUF_RANGES] = {
	2, 0, 0, -2, -4, -6, -8, -8, -8, -10, -10, -10, -12, -12, -12 };

static inline struct xiaomi_m20 *to_xiaomi_m20(struct drm_panel *panel)
{
	return container_of(panel, struct xiaomi_m20, panel);
}

/* Stock reset sequence: high 11 ms, low 1 ms, high 11 ms (reset-gpios is active low) */
static void xiaomi_m20_reset(struct xiaomi_m20 *ctx)
{
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	usleep_range(11000, 12000);
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	usleep_range(1000, 2000);
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	usleep_range(11000, 12000);
}

static int xiaomi_m20_on(struct xiaomi_m20 *ctx)
{
	struct mipi_dsi_device *dsi = ctx->dsi;
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = dsi };

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xff, 0xaa, 0x55, 0xa5, 0x80);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x17);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf4, 0x02);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xff, 0xaa, 0x55, 0xa5, 0x81);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x13);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf9, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x17, 0x03);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x71, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x8d, 0x00, 0x00, 0x04, 0x37, 0x00, 0x00, 0x09, 0x5f);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xff, 0xaa, 0x55, 0xa5, 0x81);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x3c);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf5, 0x81);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x03);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xc7, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb9, 0x00, 0x04, 0x38);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xbd, 0x09, 0x60);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x2a, 0x00, 0x00, 0x04, 0x37);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x2b, 0x00, 0x00, 0x09, 0x5f);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x90, 0x03, 0x03);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x91, 0xab, 0xa8, 0x00, 0x14, 0xd2, 0x00, 0x02, 0x25, 0x01, 0xd5, 0x00, 0x07, 0x05, 0x7a, 0x05, 0x16, 0x10, 0xf0);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x93, 0xab, 0xa8, 0x00, 0x14, 0xd2, 0x00, 0x02, 0x25, 0x01, 0xd5, 0x00, 0x07, 0x05, 0x7a, 0x05, 0x16, 0x10, 0xf0);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x95, 0xab, 0xa8, 0x00, 0x14, 0xd2, 0x00, 0x02, 0x25, 0x01, 0xd5, 0x00, 0x07, 0x05, 0x7a, 0x05, 0x16, 0x10, 0xf0);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x97, 0xab, 0xa8, 0x00, 0x14, 0xd2, 0x00, 0x02, 0x25, 0x01, 0xd5, 0x00, 0x07, 0x05, 0x7a, 0x05, 0x16, 0x10, 0xf0);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x53, 0x20);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x3b, 0x00, 0x0c, 0x00, 0x14);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x35, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x51, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb2, 0x08);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x05);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb2, 0x04, 0x04);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x2f, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x5f, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x26, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x03);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xc0, 0x20);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xbe, 0x47, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x05);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xbe, 0x18);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x0f);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xbe, 0xfb, 0xfb);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xff, 0xaa, 0x55, 0xa5, 0x80);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x31);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0x30);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x0a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xe4, 0x90);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xe8, 0x30);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xff, 0xaa, 0x55, 0xa5, 0x84);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x21);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf4, 0xff, 0xff, 0xf9, 0xff, 0xff, 0xff);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x9c);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf4, 0xff, 0xc0);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x53, 0x20);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x11, 0x00);
	mipi_dsi_msleep(&dsi_ctx, 120);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x29, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x6f, 0x03);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xc7, 0x47);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x08, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xbe, 0x47, 0xc5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x55, 0xaa, 0x52, 0x00, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xff, 0xaa, 0x55, 0xa5, 0x00);

	return dsi_ctx.accum_err;
}

static int xiaomi_m20_off(struct xiaomi_m20 *ctx)
{
	struct mipi_dsi_device *dsi = ctx->dsi;
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = dsi };

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	mipi_dsi_dcs_set_display_off_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 20);
	mipi_dsi_dcs_enter_sleep_mode_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 120);

	return dsi_ctx.accum_err;
}

static int xiaomi_m20_prepare(struct drm_panel *panel)
{
	struct xiaomi_m20 *ctx = to_xiaomi_m20(panel);
	struct device *dev = &ctx->dsi->dev;
	struct drm_dsc_picture_parameter_set pps;
	int ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(xiaomi_m20_supplies), ctx->supplies);
	if (ret < 0)
		return ret;
	usleep_range(10000, 11000);

	xiaomi_m20_reset(ctx);

	ret = xiaomi_m20_on(ctx);
	if (ret < 0) {
		dev_err(dev, "Failed to initialize panel: %d\n", ret);
		goto err;
	}

	/* Stock sends the standard PPS after the on-commands and no compression-mode command */
	drm_dsc_pps_payload_pack(&pps, &ctx->dsc);
	print_hex_dump(KERN_INFO, "xiaomi-m20 pps: ", DUMP_PREFIX_OFFSET, 16, 1,
		       &pps, sizeof(pps), false);

	ret = mipi_dsi_picture_parameter_set(ctx->dsi, &pps);
	if (ret < 0) {
		dev_err(dev, "Failed to transmit PPS: %d\n", ret);
		goto err;
	}

	return 0;

err:
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	regulator_bulk_disable(ARRAY_SIZE(xiaomi_m20_supplies), ctx->supplies);
	return ret;
}

static int xiaomi_m20_unprepare(struct drm_panel *panel)
{
	struct xiaomi_m20 *ctx = to_xiaomi_m20(panel);
	struct device *dev = &ctx->dsi->dev;
	int ret;

	ret = xiaomi_m20_off(ctx);
	if (ret < 0)
		dev_err(dev, "Failed to un-initialize panel: %d\n", ret);

	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	regulator_bulk_disable(ARRAY_SIZE(xiaomi_m20_supplies), ctx->supplies);

	return 0;
}

/* timing@0: 120 Hz, h fp/pw/bp 48/4/64, v fp/pw/bp 20/2/10 */
static const struct drm_display_mode xiaomi_m20_mode = {
	.clock = (1080 + 48 + 4 + 64) * (2400 + 20 + 2 + 10) * 120 / 1000,
	.hdisplay = 1080,
	.hsync_start = 1080 + 48,
	.hsync_end = 1080 + 48 + 4,
	.htotal = 1080 + 48 + 4 + 64,
	.vdisplay = 2400,
	.vsync_start = 2400 + 20,
	.vsync_end = 2400 + 20 + 2,
	.vtotal = 2400 + 20 + 2 + 10,
	.width_mm = 70,
	.height_mm = 154,
	.type = DRM_MODE_TYPE_DRIVER,
};

static int xiaomi_m20_get_modes(struct drm_panel *panel,
				struct drm_connector *connector)
{
	return drm_connector_helper_get_modes_fixed(connector, &xiaomi_m20_mode);
}

static const struct drm_panel_funcs xiaomi_m20_panel_funcs = {
	.prepare = xiaomi_m20_prepare,
	.unprepare = xiaomi_m20_unprepare,
	.get_modes = xiaomi_m20_get_modes,
};

/* qcom,mdss-dsi-bl-inverted-dbv: 12-bit level sent high byte first */
static int xiaomi_m20_bl_update_status(struct backlight_device *bl)
{
	struct mipi_dsi_device *dsi = bl_get_data(bl);
	u16 brightness = backlight_get_brightness(bl);
	int ret;

	dsi->mode_flags &= ~MIPI_DSI_MODE_LPM;

	ret = mipi_dsi_dcs_set_display_brightness_large(dsi, brightness);
	if (ret < 0)
		return ret;

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	return 0;
}

static const struct backlight_ops xiaomi_m20_bl_ops = {
	.update_status = xiaomi_m20_bl_update_status,
};

static struct backlight_device *
xiaomi_m20_create_backlight(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	const struct backlight_properties props = {
		.type = BACKLIGHT_RAW,
		.brightness = 307,
		.max_brightness = 4095,
	};

	return devm_backlight_device_register(dev, dev_name(dev), dev, dsi,
					      &xiaomi_m20_bl_ops, &props);
}

static int xiaomi_m20_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct xiaomi_m20 *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct xiaomi_m20, panel,
				   &xiaomi_m20_panel_funcs, DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	ret = devm_regulator_bulk_get_const(dev, ARRAY_SIZE(xiaomi_m20_supplies),
					    xiaomi_m20_supplies, &ctx->supplies);
	if (ret < 0)
		return ret;

	/* Deasserted: ABL left the panel running (continuous splash) */
	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio),
				     "Failed to get reset-gpios\n");

	ctx->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ctx);

	dsi->lanes = 4;
	/*
	 * qcom,mdss-dsi-bpp = <30>: downstream sizes the link for 30 bpp
	 * (bit clock = h_total_dce * v_total * fps * 30 / lanes = 884 Mbps).
	 * RGB888 gives only 707 Mbps and the DSI video FIFO overflows.
	 */
	dsi->format = MIPI_DSI_FMT_RGB101010;
	/* burst_mode, tx-eot-append (EoT sent), clock lane may drop to LP */
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_BURST;
	if (!clk_cont)
		dsi->mode_flags |= MIPI_DSI_CLOCK_NON_CONTINUOUS;

	ctx->panel.prepare_prev_first = true;
	ctx->panel.backlight = xiaomi_m20_create_backlight(dsi);
	if (IS_ERR(ctx->panel.backlight))
		return dev_err_probe(dev, PTR_ERR(ctx->panel.backlight),
				     "Failed to create backlight\n");

	drm_panel_add(&ctx->panel);

	/* qcom,mdss-dsc-*: DSC 1.2, 540x20 slices, 10 bpc, 8 bpp, block prediction */
	dsi->dsc = &ctx->dsc;
	ctx->dsc.dsc_version_major = 1;
	ctx->dsc.dsc_version_minor = 2;
	ctx->dsc.slice_height = 20;
	ctx->dsc.slice_width = 540;
	ctx->dsc.slice_count = 1080 / ctx->dsc.slice_width;
	ctx->dsc.bits_per_component = 10;
	ctx->dsc.bits_per_pixel = 8 << 4; /* 4 fractional bits */
	ctx->dsc.block_pred_enable = true;
	for (int i = 0; i < DSC_NUM_BUF_RANGES; i++) {
		ctx->dsc.rc_range_params[i].range_min_qp = xiaomi_m20_rc_min_qp[i];
		ctx->dsc.rc_range_params[i].range_max_qp = xiaomi_m20_rc_max_qp[i];
		ctx->dsc.rc_range_params[i].range_bpg_offset = xiaomi_m20_rc_bpg[i] & 0x3f;
	}

	ret = mipi_dsi_attach(dsi);
	if (ret < 0) {
		dev_err(dev, "Failed to attach to DSI host: %d\n", ret);
		drm_panel_remove(&ctx->panel);
		return ret;
	}

	return 0;
}

static void xiaomi_m20_remove(struct mipi_dsi_device *dsi)
{
	struct xiaomi_m20 *ctx = mipi_dsi_get_drvdata(dsi);
	int ret;

	ret = mipi_dsi_detach(dsi);
	if (ret < 0)
		dev_err(&dsi->dev, "Failed to detach from DSI host: %d\n", ret);

	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id xiaomi_m20_of_match[] = {
	{ .compatible = "xiaomi,redwood-m20-36-02-0a" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, xiaomi_m20_of_match);

static struct mipi_dsi_driver xiaomi_m20_driver = {
	.probe = xiaomi_m20_probe,
	.remove = xiaomi_m20_remove,
	.driver = {
		.name = "panel-xiaomi-redwood-m20",
		.of_match_table = xiaomi_m20_of_match,
	},
};
module_mipi_dsi_driver(xiaomi_m20_driver);

MODULE_DESCRIPTION("Xiaomi redwood m20 36 02 0a DSC video mode panel driver");
MODULE_LICENSE("GPL");
