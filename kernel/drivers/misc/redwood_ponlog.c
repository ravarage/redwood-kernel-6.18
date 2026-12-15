// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood_ponlog: read-only dump of the PMK8350 SDAM5 PMIC PON log (0x7400-0x74ff, SID0)
 * through the SPMI arbiter. The stock yupik DT never enables qcom,pmic-pon-log, and Gen3 PON
 * has no PON/POFF reason registers, so this FIFO is the only PMIC record of resets.
 * Only spmi_ext_register_readl() is used: no writes, no MMIO. Built in, dumps once ~15 s after
 * boot. Decode with tools/ponlog-decode.py.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/spmi.h>
#include <linux/printk.h>
#include <linux/workqueue.h>
#include <linux/slab.h>

#define PONLOG_PMIC_PATH	"/soc/spmi@c440000/pmic@0"
#define SDAM_BASE		0x7400
#define SDAM_LEN		0x100

static const char *pmic_path = PONLOG_PMIC_PATH;

static int redwood_ponlog_dump(void)
{
	struct device_node *np;
	struct spmi_device *sdev;
	u8 *buf;
	int off, ret = 0;

	np = of_find_node_by_path(pmic_path);
	if (!np) {
		pr_err("redwood_ponlog: %s not found\n", pmic_path);
		return -ENODEV;
	}
	sdev = spmi_find_device_by_of_node(np);
	of_node_put(np);
	if (IS_ERR_OR_NULL(sdev)) {
		pr_err("redwood_ponlog: no spmi device for %s\n", pmic_path);
		return -ENODEV;
	}

	buf = kzalloc(SDAM_LEN, GFP_KERNEL);
	if (!buf) {
		put_device(&sdev->dev);
		return -ENOMEM;
	}

	for (off = 0; off < SDAM_LEN; off += 8) {
		ret = spmi_ext_register_readl(sdev, SDAM_BASE + off, buf + off, 8);
		if (ret) {
			pr_err("redwood_ponlog: read 0x%04x failed: %d\n", SDAM_BASE + off, ret);
			break;
		}
	}
	if (!ret) {
		pr_info("redwood_ponlog: usid=%u sdam=0x%04x push_ptr=0x%02x push_sdam=%u count=%u\n",
			sdev->usid, SDAM_BASE, buf[0x46], buf[0x47], buf[0x45]);
		for (off = 0; off < SDAM_LEN; off += 16)
			pr_info("redwood_ponlog: %02x: %16ph\n", off, buf + off);
	}

	kfree(buf);
	put_device(&sdev->dev);
	return ret;
}

/* Built in: dump once per boot, after SPMI has probed, so every log carries the last reset reason. */
static void redwood_ponlog_work_fn(struct work_struct *w)
{
	redwood_ponlog_dump();
}
static DECLARE_DELAYED_WORK(redwood_ponlog_work, redwood_ponlog_work_fn);

static int __init redwood_ponlog_init(void)
{
	schedule_delayed_work(&redwood_ponlog_work, 15 * HZ);
	return 0;
}
late_initcall_sync(redwood_ponlog_init);

