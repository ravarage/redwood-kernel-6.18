// SPDX-License-Identifier: GPL-2.0-only
/*
 * Edge interrupts of the GIC that are raised while the line is switched off and on again. The handler notes the number
 * of the last event. An event that the handler never sees is lost. /proc/irqtest runs the test when it is read.
 * "<ms>" written to it raises one event after that time, while the system suspends; "0" fails if that event was lost.
 * "-1" makes it a wake interrupt.
 */
#include <linux/delay.h>
#include <linux/hrtimer.h>
#include <linux/interrupt.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeirq.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>

static int irq;
static struct device *dev;
static atomic_t seq, seen, runs, both;
static atomic_t inside;

static irqreturn_t handler(int n, void *p)
{
	int now = atomic_read(&seq);	/* what the device has to say, read at the start */

	if (atomic_inc_return(&inside) > 1)
		atomic_inc(&both);
	atomic_inc(&runs);
	udelay(3);
	if (now > atomic_read(&seen))
		atomic_set(&seen, now);
	atomic_dec(&inside);
	return IRQ_HANDLED;
}

static void raise(void)
{
	atomic_inc(&seq);
	irq_set_irqchip_state(irq, IRQCHIP_STATE_PENDING, true);
}

static int device_thread(void *u)
{
	u32 r = 1;

	while (!kthread_should_stop()) {
		int n;

		for (n = 0; n < 1 + r % 4; n++) {
			raise();
			r = r * 1103515245 + 12345;
			ndelay((r >> 8) % 6000);
		}
		/* quiet: within some ms the last event has to arrive */
		for (n = 0; n < 200 && atomic_read(&seen) != atomic_read(&seq); n++)
			usleep_range(50, 100);
		if (n == 200) {
			(*(int *)u)++;
			atomic_set(&seen, atomic_read(&seq));
		}
	}
	return 0;
}

static int driver_thread(void *u)
{
	u32 r = 7;

	while (!kthread_should_stop()) {
		r = r * 1103515245 + 12345;
		disable_irq_nosync(irq);
		ndelay((r >> 8) % 4000);
		enable_irq(irq);
		if (r % 64 == 0)
			irq_set_affinity(irq, cpumask_of(r / 64 % num_online_cpus()));
		ndelay((r >> 16) % 6000);
		if (r % 128 == 1)
			usleep_range(20, 40);
		cond_resched();
	}
	return 0;
}

static int show(struct seq_file *m, void *u)
{
	struct task_struct *a, *b;
	int lost = 0;

	a = kthread_run(device_thread, &lost, "irqtest-device");
	b = kthread_run(driver_thread, NULL, "irqtest-driver");
	msleep(20000);
	if (!IS_ERR(a))
		kthread_stop(a);
	if (!IS_ERR(b))
		kthread_stop(b);
	seq_printf(m, "events=%d runs=%d lost=%d twice=%d\n", atomic_read(&seq), atomic_read(&runs), lost, atomic_read(&both));
	return 0;
}

static struct hrtimer timer;

static enum hrtimer_restart later(struct hrtimer *t)
{
	raise();
	return HRTIMER_NORESTART;
}

static int open(struct inode *i, struct file *f) { return single_open(f, show, NULL); }

static ssize_t write(struct file *f, const char __user *u, size_t n, loff_t *pos)
{
	int ms, i, ret = kstrtoint_from_user(u, n, 10, &ms);

	if (ret)
		return ret;
	if (ms < 0) {
		device_init_wakeup(dev, true);
		ret = dev_pm_set_wake_irq(dev, irq);
		return ret ?: n;
	}
	if (ms) {
		hrtimer_start(&timer, ms_to_ktime(ms), HRTIMER_MODE_REL_HARD);
		return n;
	}
	while (hrtimer_active(&timer))
		msleep(10);
	for (i = 0; i < 50 && atomic_read(&seen) != atomic_read(&seq); i++)
		msleep(5);
	if (atomic_read(&seen) == atomic_read(&seq))
		return n;
	atomic_set(&seen, atomic_read(&seq));
	return -EIO;
}

static const struct proc_ops ops = {
	.proc_open = open, .proc_read = seq_read, .proc_write = write, .proc_lseek = seq_lseek, .proc_release = single_release,
};

static int probe(struct platform_device *pdev)
{
	int ret;

	hrtimer_setup(&timer, later, CLOCK_MONOTONIC, HRTIMER_MODE_REL_HARD);
	dev = &pdev->dev;
	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	ret = devm_request_irq(&pdev->dev, irq, handler, IRQF_TRIGGER_RISING, "irqtest", pdev);
	if (!ret)
		proc_create("irqtest", 0600, NULL, &ops);
	return ret;
}

static void remove(struct platform_device *pdev)
{
	remove_proc_entry("irqtest", NULL);
	hrtimer_cancel(&timer);
	dev_pm_clear_wake_irq(dev);
	device_init_wakeup(dev, false);
}

static const struct of_device_id match[] = { { .compatible = "test,irq" }, { } };
static struct platform_driver irqtest_driver = { .probe = probe, .remove = remove, .driver = { .name = "irqtest", .of_match_table = match } };
module_platform_driver(irqtest_driver);
MODULE_DESCRIPTION("lost edge interrupts");
MODULE_LICENSE("GPL");
