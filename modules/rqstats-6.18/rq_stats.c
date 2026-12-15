// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood 6.18: /sys/devices/system/cpu/cpu0/rq-stats/def_timer_ms for the vendor msm_irqbalance
 * (it opens that node and polls it for its balancing period; without it the service exits 0 and init
 * restarts it every few seconds: 46 restarts in logs/realdata-20261121-092018-live.txt).
 *
 * Based on the QTI driver (drivers/soc/qcom/rq_stats.c in Vajra 5.4 / Vajra-Neo 6.12). That one notifies from
 * android_vh_jiffies_update, which 6.18 only calls from tick_periodic (kernel/time/tick-common.c:100), not on
 * the NO_HZ path, so it would almost never fire. This version uses a deferrable timer re-armed every
 * def_timer_ms: it runs while the system is busy and never wakes an idle CPU, as the tick hook did.
 *  read  = ms since the last write (as the QTI driver)
 *  write = new period in ms (also resets the start time)
 */
#include <linux/jiffies.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/cpu.h>
#include <linux/sysfs.h>
#include <linux/timer.h>
#include <linux/workqueue.h>
#include <linux/ktime.h>

#define DEFAULT_DEF_TIMER_JIFFIES 5

static struct {
	unsigned long period;		/* jiffies */
	u64 start_ns;
	struct kobject *kobj;
	struct timer_list timer;
	struct work_struct work;
	bool stopping;
} rq;

static void rq_work_fn(struct work_struct *work)
{
	sysfs_notify(rq.kobj, NULL, "def_timer_ms");
}

static void rq_timer_fn(struct timer_list *t)
{
	if (READ_ONCE(rq.stopping))
		return;
	schedule_work(&rq.work);
	mod_timer(&rq.timer, jiffies + max(READ_ONCE(rq.period), 1UL));
}

static ssize_t def_timer_ms_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	u64 diff = ktime_get_ns() - READ_ONCE(rq.start_ns);

	return sysfs_emit(buf, "%u\n", (unsigned int)div_u64(diff, NSEC_PER_MSEC));
}

static ssize_t def_timer_ms_store(struct kobject *kobj, struct kobj_attribute *attr,
				  const char *buf, size_t count)
{
	unsigned int val;

	if (kstrtouint(buf, 0, &val))
		return -EINVAL;
	WRITE_ONCE(rq.period, msecs_to_jiffies(val));
	WRITE_ONCE(rq.start_ns, ktime_get_ns());
	mod_timer(&rq.timer, jiffies + max(rq.period, 1UL));
	return count;
}

static struct kobj_attribute def_timer_ms_attr = __ATTR_RW(def_timer_ms);
static struct attribute *rq_attrs[] = { &def_timer_ms_attr.attr, NULL };
static const struct attribute_group rq_group = { .attrs = rq_attrs };

static int __init rq_stats_init(void)
{
	struct device *cpu0 = get_cpu_device(0);
	int ret;

	if (!cpu0)
		return -ENODEV;
	rq.period = DEFAULT_DEF_TIMER_JIFFIES;
	rq.start_ns = ktime_get_ns();
	INIT_WORK(&rq.work, rq_work_fn);
	timer_setup(&rq.timer, rq_timer_fn, TIMER_DEFERRABLE);
	rq.kobj = kobject_create_and_add("rq-stats", &cpu0->kobj);
	if (!rq.kobj)
		return -ENOMEM;
	ret = sysfs_create_group(rq.kobj, &rq_group);
	if (ret) {
		kobject_put(rq.kobj);
		return ret;
	}
	kobject_uevent(rq.kobj, KOBJ_ADD);
	mod_timer(&rq.timer, jiffies + rq.period);
	return 0;
}
module_init(rq_stats_init);

static void __exit rq_stats_exit(void)
{
	WRITE_ONCE(rq.stopping, true);
	timer_shutdown_sync(&rq.timer);
	cancel_work_sync(&rq.work);
	sysfs_remove_group(rq.kobj, &rq_group);
	kobject_put(rq.kobj);
}
module_exit(rq_stats_exit);

MODULE_DESCRIPTION("redwood: rq-stats def_timer_ms node for msm_irqbalance");
MODULE_LICENSE("GPL");
