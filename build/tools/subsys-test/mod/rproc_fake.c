// SPDX-License-Identifier: GPL-2.0-only
/*
 * A remote processor without hardware for subsys-test. /proc/rproctest: read "<starts> <stops> <running>", write
 * "crash", "fail <n>" (the next n starts fail) or "slow <ms>" (time that a start takes).
 */
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/remoteproc.h>
#include <linux/uaccess.h>
#include "qcom_common.h"

static struct rproc *rproc;
static struct qcom_rproc_ssr ssr;
static int starts, stops, running, fail, slow;

static int fake_start(struct rproc *r)
{
	msleep(slow);
	if (fail > 0) {
		fail--;
		return -EIO;
	}
	WARN(running, "started twice\n");
	starts++;
	running = 1;
	return 0;
}

static int fake_stop(struct rproc *r)
{
	WARN(!running, "stopped twice\n");
	stops++;
	running = 0;
	return 0;
}

static int fake_load(struct rproc *r, const struct firmware *fw) { return 0; }
static const struct rproc_ops fake_ops = { .start = fake_start, .stop = fake_stop, .load = fake_load };

static ssize_t t_read(struct file *f, char __user *u, size_t n, loff_t *pos)
{
	char b[64];

	return simple_read_from_buffer(u, n, pos, b, scnprintf(b, sizeof(b), "%d %d %d\n", starts, stops, running));
}

static ssize_t t_write(struct file *f, const char __user *u, size_t n, loff_t *pos)
{
	char b[32] = {};

	if (n >= sizeof(b) || copy_from_user(b, u, n))
		return -EINVAL;
	if (!strncmp(b, "crash", 5))
		rproc_report_crash(rproc, RPROC_FATAL_ERROR);
	else if (sscanf(b, "fail %d", &fail) != 1 && sscanf(b, "slow %d", &slow) != 1)
		return -EINVAL;
	return n;
}
static const struct proc_ops t_ops = { .proc_read = t_read, .proc_write = t_write };

static int fake_probe(struct platform_device *pdev)
{
	int ret;

	rproc = devm_rproc_alloc(&pdev->dev, "modem", &fake_ops, "modem.fw", 0);
	if (!rproc)
		return -ENOMEM;
	rproc->auto_boot = false;
	qcom_add_ssr_subdev(rproc, &ssr, "mpss");
	device_init_wakeup(&pdev->dev, true);
	ret = devm_rproc_add(&pdev->dev, rproc);
	if (!ret)
		proc_create("rproctest", 0600, NULL, &t_ops);
	return ret;
}

static const struct of_device_id fake_match[] = { { .compatible = "test,rproc" }, { } };
static struct platform_driver fake_driver = {
	.probe = fake_probe,
	.driver = { .name = "rproc-fake", .of_match_table = fake_match, .suppress_bind_attrs = true },
};

static int __init fake_init(void) { return platform_driver_register(&fake_driver); }
module_init(fake_init);	/* never unloaded */
MODULE_DESCRIPTION("remote processor without hardware");
MODULE_LICENSE("GPL");
