// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2026 genie1997 <genie1997.dev@gmail.com>.
 *
 * From the CASS module of the Vajra-Neo 6.12 kernel, called by schedutil
 * directly instead of through the vendor hook.
 *
 * A game frame runs through a chain of threads on different CPUs. Each CPU is
 * idle while the others work, so each one alone asks for a low clock and the
 * frame is late. The busy time of the whole cluster shows the real need.
 */

#include <linux/cpufreq.h>
#include <linux/moduleparam.h>
#include <linux/sched/clock.h>
#include <trace/events/sched.h>

#include "sched.h"

static unsigned int window_ms = 8;
module_param(window_ms, uint, 0644);
MODULE_PARM_DESC(window_ms, "Clock floor from a cluster's busy share of a window, 0 off");

struct busy_win {
	u64 win_start;
	u64 busy_since;
	u64 cur;
	u64 prev;
};

static DEFINE_PER_CPU(struct busy_win, busy_win);

static u64 busy_win_start(u64 now, u64 win)
{
	u64 rem;

	div64_u64_rem(now, win, &rem);
	return now - rem;
}

/* Account busy time up to @now; @prev keeps the busy time of the last complete window */
static void busy_win_update(struct busy_win *b, u64 now, u64 win)
{
	u64 start = b->win_start, end = start + win, prev = b->prev, cur = b->cur;

	if (!start || now - start >= 2 * win) {
		/* A whole window passed with no event, so it was all busy or all idle */
		prev = b->busy_since ? win : 0;
		start = busy_win_start(now, win);
		cur = b->busy_since ? now - start : 0;
	} else if (now >= end) {
		if (b->busy_since)
			cur += end - max(b->busy_since, start);
		prev = min(cur, win);
		start = end;
		cur = b->busy_since ? now - end : 0;
	} else if (b->busy_since) {
		cur += now - max(b->busy_since, start);
	}

	WRITE_ONCE(b->prev, prev);
	WRITE_ONCE(b->cur, cur);
	WRITE_ONCE(b->win_start, start);
}

static void busy_sched_switch(void *unused, bool preempt, struct task_struct *prev,
			      struct task_struct *next, unsigned int prev_state)
{
	struct busy_win *b = this_cpu_ptr(&busy_win);
	u64 win = (u64)READ_ONCE(window_ms) * NSEC_PER_MSEC;
	u64 now;

	if (!win || is_idle_task(prev) == is_idle_task(next))
		return;

	now = sched_clock();
	busy_win_update(b, now, win);
	WRITE_ONCE(b->busy_since, is_idle_task(next) ? 0 : now);
}

/* Busy time of @cpu in the last complete window. Lockless: a torn read costs one wrong clock pick */
static u64 busy_last_window(int cpu, u64 now, u64 win)
{
	struct busy_win *b = per_cpu_ptr(&busy_win, cpu);
	u64 start = READ_ONCE(b->win_start);
	u64 since = READ_ONCE(b->busy_since);

	if (!start || (now >= start && now - start >= 2 * win))
		return since ? win : 0;
	if (now >= start + win)
		return min(READ_ONCE(b->cur) +
			   (since ? start + win - min(max(since, start), start + win) : 0), win);
	return min(READ_ONCE(b->prev), win);
}

/* The work the cluster of @cpu did in the last window, in units of CPU capacity */
unsigned long sched_busy_floor(int cpu)
{
	u64 win = (u64)READ_ONCE(window_ms) * NSEC_PER_MSEC;
	struct cpufreq_policy *policy = cpufreq_cpu_get_raw(cpu);
	unsigned long cap = arch_scale_cpu_capacity(cpu);
	u64 now, busy = 0;
	int i;

	/* Not on the little cores: games do not run there, and small jobs on four CPUs would add up */
	if (!win || !policy || cap < SCHED_CAPACITY_SCALE / 2)
		return 0;

	now = sched_clock();
	for_each_cpu(i, policy->cpus)
		busy += busy_last_window(i, now, win);
	busy = min(busy, win);

	return min_t(u64, cap, div64_u64(busy * cap * arch_scale_freq_capacity(cpu),
					 win * SCHED_CAPACITY_SCALE));
}

static int __init busy_floor_init(void)
{
	return register_trace_sched_switch(busy_sched_switch, NULL);
}
late_initcall(busy_floor_init);
