// SPDX-License-Identifier: GPL-2.0-only
/*
 * Expose the two read-only binary NVMEM cells required by the Redwood
 * display HAL's /sys/devices/platform/soc/soc:qfprom@0 ABI.
 */
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/nvmem-consumer.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/sysfs.h>

#define QFPROM_CELL_BYTES 4

struct redwood_qfprom {
	u8 m7[QFPROM_CELL_BYTES];
	u8 m9[QFPROM_CELL_BYTES];
};

static ssize_t qfprom_bin_read(struct file *filp, struct kobject *kobj,
			       const struct bin_attribute *attr, char *buf,
			       loff_t off, size_t count)
{
	struct redwood_qfprom *fuses = dev_get_drvdata(kobj_to_dev(kobj));
	const u8 *data = (const u8 *)fuses + (size_t)attr->private;

	return memory_read_from_buffer(buf, count, &off, data, attr->size);
}

static const struct bin_attribute bin_attr_feat_conf_m7 = {
	.attr = { .name = "feat_conf_m7", .mode = 0444 },
	.read = qfprom_bin_read,
	.size = QFPROM_CELL_BYTES,
	.private = (void *)offsetof(struct redwood_qfprom, m7),
};

static const struct bin_attribute bin_attr_feat_conf_m9 = {
	.attr = { .name = "feat_conf_m9", .mode = 0444 },
	.read = qfprom_bin_read,
	.size = QFPROM_CELL_BYTES,
	.private = (void *)offsetof(struct redwood_qfprom, m9),
};

static const struct bin_attribute *redwood_qfprom_bin_attrs[] = {
	&bin_attr_feat_conf_m7,
	&bin_attr_feat_conf_m9,
	NULL,
};

static const struct attribute_group redwood_qfprom_group = {
	.bin_attrs = redwood_qfprom_bin_attrs,
};

static int redwood_qfprom_read_cell(struct device *dev, const char *name,
				   u8 *value)
{
	struct nvmem_cell *cell;
	size_t len;
	u8 *data;

	cell = devm_nvmem_cell_get(dev, name);
	if (IS_ERR(cell))
		return dev_err_probe(dev, PTR_ERR(cell), "failed to get %s\n", name);

	data = nvmem_cell_read(cell, &len);
	if (IS_ERR(data))
		return dev_err_probe(dev, PTR_ERR(data), "failed to read %s\n", name);
	if (len != QFPROM_CELL_BYTES) {
		kfree(data);
		return dev_err_probe(dev, -EINVAL, "invalid length for %s: %zu\n",
				     name, len);
	}

	memcpy(value, data, len);
	kfree(data);
	return 0;
}

static int redwood_qfprom_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct redwood_qfprom *fuses;
	int ret;

	fuses = devm_kzalloc(dev, sizeof(*fuses), GFP_KERNEL);
	if (!fuses)
		return -ENOMEM;

	ret = redwood_qfprom_read_cell(dev, "feat_conf_m7", fuses->m7);
	if (ret)
		return ret;
	ret = redwood_qfprom_read_cell(dev, "feat_conf_m9", fuses->m9);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, fuses);
	return devm_device_add_group(dev, &redwood_qfprom_group);
}

static const struct of_device_id redwood_qfprom_of_match[] = {
	{ .compatible = "xiaomi,redwood-qfprom-sys" },
	{ }
};
MODULE_DEVICE_TABLE(of, redwood_qfprom_of_match);

static struct platform_driver redwood_qfprom_driver = {
	.probe = redwood_qfprom_probe,
	.driver = {
		.name = "redwood-qfprom",
		.of_match_table = redwood_qfprom_of_match,
	},
};
module_platform_driver(redwood_qfprom_driver);

MODULE_DESCRIPTION("Redwood display feature fuses from NVMEM");
MODULE_LICENSE("GPL");
