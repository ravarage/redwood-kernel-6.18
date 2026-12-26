// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood: expose a power domain (e.g. a GPU GDSC from gpucc) as a regulator.
 *
 * Qualcomm's KGSL expects the GPU CX/GX GDSCs as regulators ("vddcx", "vdd"), as on the
 * vendor kernel. Mainline gpucc provides them as generic power domains. This driver holds
 * one power domain per node: regulator enable powers the domain on (runtime PM get),
 * disable releases it, is_enabled reports the genpd state.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>

struct genpd_reg {
	struct device *dev;
	struct regulator_desc desc;
	bool enabled;
};

static int genpd_reg_enable(struct regulator_dev *rdev)
{
	struct genpd_reg *g = rdev_get_drvdata(rdev);
	int ret = pm_runtime_resume_and_get(g->dev);

	if (!ret)
		g->enabled = true;
	return ret;
}

static int genpd_reg_disable(struct regulator_dev *rdev)
{
	struct genpd_reg *g = rdev_get_drvdata(rdev);

	/*
	 * The reference is dropped even if the domain cannot power off now, so
	 * this cannot fail: with an error the core would call disable again.
	 */
	g->enabled = false;
	pm_runtime_put_sync(g->dev);
	return 0;
}

static int genpd_reg_is_enabled(struct regulator_dev *rdev)
{
	struct genpd_reg *g = rdev_get_drvdata(rdev);

	return g->enabled;
}

static const struct regulator_ops genpd_reg_ops = {
	.enable = genpd_reg_enable,
	.disable = genpd_reg_disable,
	.is_enabled = genpd_reg_is_enabled,
};

static int genpd_reg_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct regulator_config cfg = { };
	struct regulator_dev *rdev;
	struct genpd_reg *g;

	g = devm_kzalloc(dev, sizeof(*g), GFP_KERNEL);
	if (!g)
		return -ENOMEM;

	g->dev = dev;
	g->desc.name = dev_name(dev);
	g->desc.type = REGULATOR_VOLTAGE;
	g->desc.owner = THIS_MODULE;
	g->desc.ops = &genpd_reg_ops;

	cfg.dev = dev;
	cfg.of_node = dev->of_node;
	cfg.driver_data = g;
	cfg.init_data = of_get_regulator_init_data(dev, dev->of_node, &g->desc);
	if (!cfg.init_data)
		return -ENOMEM;

	/* the single power domain in DT is attached by the platform bus */
	pm_runtime_enable(dev);

	rdev = devm_regulator_register(dev, &g->desc, &cfg);
	if (IS_ERR(rdev)) {
		pm_runtime_disable(dev);
		return dev_err_probe(dev, PTR_ERR(rdev), "regulator register failed\n");
	}
	return 0;
}

static void genpd_reg_remove(struct platform_device *pdev)
{
	pm_runtime_disable(&pdev->dev);
}

static const struct of_device_id genpd_reg_match[] = {
	{ .compatible = "xiaomi,redwood-genpd-regulator" },
	{ }
};
MODULE_DEVICE_TABLE(of, genpd_reg_match);

static struct platform_driver genpd_reg_driver = {
	.probe = genpd_reg_probe,
	.remove = genpd_reg_remove,
	.driver = {
		.name = "redwood-genpd-regulator",
		.of_match_table = genpd_reg_match,
	},
};
module_platform_driver(genpd_reg_driver);

MODULE_DESCRIPTION("Power domain as regulator (redwood KGSL GDSCs)");
MODULE_LICENSE("GPL");
