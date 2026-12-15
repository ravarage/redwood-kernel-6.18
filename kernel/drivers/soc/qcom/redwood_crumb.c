// SPDX-License-Identifier: GPL-2.0
/*
 * redwood_crumb: boot-window CPU breadcrumbs for silent hard resets (diagnostic, 2026-12-03).
 *
 * Silent resets ~20 s after boot leave no panic and the lockup detectors never fire, so we sample
 * every CPU from a pinned hrtimer in a fixed uptime window and printk the interrupted task and PC.
 * The console goes to ramoops (pstore), so after a reset the last samples per CPU show what each CPU
 * was executing just before the stall. Off by default outside the window; redwood_crumb.enable=0
 * disables it entirely.
 */
#include <linux/cpu.h>
#include <linux/hrtimer.h>
#include <linux/init.h>
#include <asm/irq_regs.h>
#include <linux/kernel.h>
#include <linux/moduleparam.h>
#include <linux/percpu.h>
#include <linux/printk.h>
#include <linux/ptrace.h>
#include <linux/sched.h>
#include <linux/smp.h>
#include <linux/timekeeping.h>

static bool enable = true;
module_param(enable, bool, 0444);
static unsigned int start_ms = 14000;
module_param(start_ms, uint, 0444);
static unsigned int end_ms = 60000;
module_param(end_ms, uint, 0444);
static unsigned int period_ms = 250;
module_param(period_ms, uint, 0444);

static DEFINE_PER_CPU(struct hrtimer, crumb_timer);

static enum hrtimer_restart crumb_fn(struct hrtimer *t)
{
	u64 up_ms = ktime_get_boottime_ns() / NSEC_PER_MSEC;
	struct pt_regs *regs = get_irq_regs();

	if (up_ms >= end_ms)
		return HRTIMER_NORESTART;
	if (up_ms >= start_ms) {
		if (regs && !user_mode(regs))
			pr_info("crumb c%d %s/%d k %pS\n", smp_processor_id(),
				current->comm, current->pid,
				(void *)instruction_pointer(regs));
		else
			pr_info("crumb c%d %s/%d %s\n", smp_processor_id(),
				current->comm, current->pid,
				regs ? "user" : "idle?");
	}
	hrtimer_forward_now(t, ms_to_ktime(period_ms));
	return HRTIMER_RESTART;
}

static void crumb_start_cpu(void *unused)
{
	struct hrtimer *t = this_cpu_ptr(&crumb_timer);

	hrtimer_setup(t, crumb_fn, CLOCK_MONOTONIC, HRTIMER_MODE_REL_PINNED_HARD);
	hrtimer_start(t, ms_to_ktime(period_ms), HRTIMER_MODE_REL_PINNED_HARD);
}

static int __init redwood_crumb_init(void)
{
	if (!enable || !period_ms)
		return 0;
	on_each_cpu(crumb_start_cpu, NULL, 1);
	pr_info("crumb: armed %u..%u ms every %u ms on %u cpus\n",
		start_ms, end_ms, period_ms, num_online_cpus());
	return 0;
}
late_initcall(redwood_crumb_init);
