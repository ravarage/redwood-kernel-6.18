// SPDX-License-Identifier: GPL-2.0
/* Calls functions on other CPUs from many tasks and checks that each has run where it should when the call returns. */
#include <linux/cpu.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/random.h>
#include <linux/seq_file.h>
#include <linux/smp.h>

#define WORKERS	8
#define STAY	2		/* CPUs below this one are never switched off */
#define LIVE	0x5ca1ab1e

struct call { unsigned int live; cpumask_t mask, ran; };
static atomic_t calls, gone, async, late, missing, wrong, failed;

static void hit(void *p)
{
	struct call *c = p;

	if (READ_ONCE(c->live) != LIVE)
		atomic_inc(&late);
	cpumask_set_cpu(smp_processor_id(), &c->ran);
}

static void count(void *p) { atomic_inc(&async); }
static bool odd(int cpu, void *p) { return cpu & 1; }

/* every CPU that stays and was asked, but for "less" of them, and none that was not */
static void check(struct call *c, int less)
{
	int cpu, n = 0;

	for (cpu = 0; cpu < STAY; cpu++)
		n += cpumask_test_cpu(cpu, &c->mask) && !cpumask_test_cpu(cpu, &c->ran);
	if (n > less)
		atomic_inc(&missing);
	if (!cpumask_subset(&c->ran, &c->mask))
		atomic_inc(&wrong);
}

static int worker(void *u)
{
	while (!kthread_should_stop()) {
		struct call c = { .live = LIVE };
		int cpu = get_random_u32_below(nr_cpu_ids), r;

		cpumask_bits(&c.mask)[0] = get_random_u32() & (BIT(nr_cpu_ids) - 1);
		switch (get_random_u32_below(6)) {
		case 0:
			on_each_cpu_mask(&c.mask, hit, &c, true);
			check(&c, 0);
			break;
		case 1:
			cpumask_copy(&c.mask, cpu_possible_mask);
			smp_call_function(hit, &c, true);
			check(&c, 1);		/* not on the CPU of the caller */
			break;
		case 2:
			on_each_cpu_cond_mask(odd, hit, &c, true, &c.mask);
			cpumask_bits(&c.mask)[0] &= 0xaaaaaaaa;
			check(&c, 0);
			break;
		case 3:
			cpumask_set_cpu(0, &c.mask);	/* one is always there */
			r = smp_call_function_any(&c.mask, hit, &c, true);
			if (r)
				atomic_inc(&failed);
			else if (cpumask_weight(&c.ran) != 1)
				atomic_inc(&missing);
			if (!cpumask_subset(&c.ran, &c.mask))
				atomic_inc(&wrong);
			break;
		case 4:
			cpumask_copy(&c.mask, cpumask_of(cpu));
			r = smp_call_function_single(cpu, hit, &c, true);
			if (r && cpu >= STAY)
				atomic_inc(&gone);
			else if (r)
				atomic_inc(&failed);
			else if (!cpumask_equal(&c.ran, &c.mask))
				atomic_inc(&missing);
			break;
		case 5:
			smp_call_function_single(cpu, count, NULL, false);
			on_each_cpu(count, NULL, false);
			break;
		}
		WRITE_ONCE(c.live, 0);
		atomic_inc(&calls);
		cond_resched();
	}
	return 0;
}

static int show(struct seq_file *m, void *u)
{
	struct task_struct *t[WORKERS];
	int i;

	for (i = 0; i < WORKERS; i++)
		t[i] = kthread_run(worker, NULL, "smptest/%d", i);
	msleep(20000);
	for (i = 0; i < WORKERS; i++)
		if (!IS_ERR(t[i]))
			kthread_stop(t[i]);
	seq_printf(m, "calls=%d to-no-cpu=%d async=%d late=%d missing=%d wrong=%d failed=%d\n", atomic_read(&calls), atomic_read(&gone),
		   atomic_read(&async), atomic_read(&late), atomic_read(&missing), atomic_read(&wrong), atomic_read(&failed));
	return 0;
}

/* How long an urgent task on CPU 0 waits for its turn while another one there waits for a slow function on CPU 1. */
static void slow(void *p) { mdelay(10); }

static int waiter(void *u)
{
	while (!kthread_should_stop()) {
		if ((long)u)
			on_each_cpu_mask(cpumask_of(1), slow, NULL, true);
		else
			smp_call_function_single(1, slow, NULL, true);
		cond_resched();
	}
	return 0;
}

static int urgent(void *u)
{
	int i, n = 0;

	sched_set_fifo(current);
	for (i = 0; i < 200; i++) {
		ktime_t t = ktime_get();

		usleep_range(3000, 3000);
		n += ktime_us_delta(ktime_get(), t) > 7000;
	}
	*(int *)u = n;
	while (!kthread_should_stop())
		msleep(20);
	return 0;
}

static int delays(struct seq_file *m, void *u)
{
	struct task_struct *w, *r;
	int kind, n;

	for (kind = 0; kind < 2; kind++) {
		n = -1;
		w = kthread_create(waiter, (void *)(long)kind, "smptest/wait");
		r = kthread_create(urgent, &n, "smptest/urgent");
		if (!IS_ERR(w) && !IS_ERR(r)) {
			kthread_bind(w, 0);
			kthread_bind(r, 0);
			wake_up_process(w);
			wake_up_process(r);
			while (READ_ONCE(n) < 0)
				msleep(50);
		}
		if (!IS_ERR(r))
			kthread_stop(r);
		if (!IS_ERR(w))
			kthread_stop(w);
		seq_printf(m, "%s=%d ", kind ? "many" : "single", n);
	}
	seq_puts(m, "of 200\n");
	return 0;
}

static int __init smptest_init(void)
{
	proc_create_single("smptest", 0400, NULL, show);
	proc_create_single("smpdelay", 0400, NULL, delays);
	return 0;
}

static void __exit smptest_exit(void)
{
	remove_proc_entry("smptest", NULL);
	remove_proc_entry("smpdelay", NULL);
}
module_init(smptest_init);
module_exit(smptest_exit);
MODULE_DESCRIPTION("function calls on other CPUs");
MODULE_LICENSE("GPL");
