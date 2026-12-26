// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2009 Rafael J. Wysocki <rjw@sisk.pl>, Novell Inc.
 *
 * This file contains power management functions related to interrupts.
 */

#include <linux/irq.h>
#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/suspend.h>
#include <linux/syscore_ops.h>
#include <linux/pstore.h>
#include <linux/kernel.h>
#include <linux/irq_work.h>

#include "internals.h"

void irq_pm_handle_wakeup(struct irq_desc *desc)
{
	irqd_clear(&desc->irq_data, IRQD_WAKEUP_ARMED);
	desc->istate |= IRQS_SUSPENDED | IRQS_PENDING;
	desc->depth++;
	irq_disable(desc);
	pm_system_irq_wakeup(irq_desc_get_irq(desc));
}

/*
 * Called from __setup_irq() with desc->lock held after @action has
 * been installed in the action chain.
 */
void irq_pm_install_action(struct irq_desc *desc, struct irqaction *action)
{
	desc->nr_actions++;

	if (action->flags & IRQF_FORCE_RESUME)
		desc->force_resume_depth++;

	WARN_ON_ONCE(desc->force_resume_depth &&
		     desc->force_resume_depth != desc->nr_actions);

	if (action->flags & IRQF_NO_SUSPEND)
		desc->no_suspend_depth++;
	else if (action->flags & IRQF_COND_SUSPEND)
		desc->cond_suspend_depth++;

	WARN_ON_ONCE(desc->no_suspend_depth &&
		     (desc->no_suspend_depth + desc->cond_suspend_depth) != desc->nr_actions);
}

/*
 * Called from __free_irq() with desc->lock held after @action has
 * been removed from the action chain.
 */
void irq_pm_remove_action(struct irq_desc *desc, struct irqaction *action)
{
	desc->nr_actions--;

	if (action->flags & IRQF_FORCE_RESUME)
		desc->force_resume_depth--;

	if (action->flags & IRQF_NO_SUSPEND)
		desc->no_suspend_depth--;
	else if (action->flags & IRQF_COND_SUSPEND)
		desc->cond_suspend_depth--;
}

static bool suspend_device_irq(struct irq_desc *desc)
{
	unsigned long chipflags = irq_desc_get_chip(desc)->flags;
	struct irq_data *irqd = &desc->irq_data;

	if (!desc->action || irq_desc_is_chained(desc) ||
	    desc->no_suspend_depth)
		return false;

	if (irqd_is_wakeup_set(irqd)) {
		irqd_set(irqd, IRQD_WAKEUP_ARMED);

		if ((chipflags & IRQCHIP_ENABLE_WAKEUP_ON_SUSPEND) &&
		     irqd_irq_disabled(irqd)) {
			/*
			 * Interrupt marked for wakeup is in disabled state.
			 * Enable interrupt here to unmask/enable in irqchip
			 * to be able to resume with such interrupts.
			 */
			__enable_irq(desc);
			irqd_set(irqd, IRQD_IRQ_ENABLED_ON_SUSPEND);
		}
		/*
		 * We return true here to force the caller to issue
		 * synchronize_irq(). We need to make sure that the
		 * IRQD_WAKEUP_ARMED is visible before we return from
		 * suspend_device_irqs().
		 */
		return true;
	}

	desc->istate |= IRQS_SUSPENDED;
	__disable_irq(desc);

	/*
	 * Hardware which has no wakeup source configuration facility
	 * requires that the non wakeup interrupts are masked at the
	 * chip level. The chip implementation indicates that with
	 * IRQCHIP_MASK_ON_SUSPEND.
	 */
	if (chipflags & IRQCHIP_MASK_ON_SUSPEND)
		mask_irq(desc);
	return true;
}

/**
 * suspend_device_irqs - disable all currently enabled interrupt lines
 *
 * During system-wide suspend or hibernation device drivers need to be
 * prevented from receiving interrupts and this function is provided
 * for this purpose.
 *
 * So we disable all interrupts and mark them IRQS_SUSPENDED except
 * for those which are unused, those which are marked as not
 * suspendable via an interrupt request with the flag IRQF_NO_SUSPEND
 * set and those which are marked as active wakeup sources.
 *
 * The active wakeup sources are handled by the flow handler entry
 * code which checks for the IRQD_WAKEUP_ARMED flag, suspends the
 * interrupt and notifies the pm core about the wakeup.
 */
void suspend_device_irqs(void)
{
	struct irq_desc *desc;
	int irq;

	for_each_irq_desc(irq, desc) {
		bool sync;

		if (irq_settings_is_nested_thread(desc))
			continue;
		scoped_guard(raw_spinlock_irqsave, &desc->lock)
			sync = suspend_device_irq(desc);

		if (sync)
			synchronize_irq(irq);
	}
}

/*
 * Redwood: an edge IRQ that latched while device IRQs were suspended is replayed by
 * __enable_irq() through the GIC hardware retrigger, i.e. on the line's affinity CPU,
 * while the PM thread is still between noirq and early resume (power back, clocks and
 * ICC votes not yet).  5.4 replayed these later from a tasklet on the resuming CPU.
 * Hold the replay until dpm_resume_end() so every driver has restored its clocks.
 */

#define REDWOOD_DEFER_MAX 32
static unsigned int redwood_deferred[REDWOOD_DEFER_MAX];
static unsigned int redwood_ndeferred;
static DEFINE_RAW_SPINLOCK(redwood_defer_lock);

/* desc->lock held */
static void redwood_defer_replay_note(struct irq_desc *desc)
{
	if (!(desc->istate & IRQS_PENDING) ||
	    irq_settings_is_level(desc))
		return;

	guard(raw_spinlock)(&redwood_defer_lock);
	if (redwood_ndeferred >= REDWOOD_DEFER_MAX)
		return;		/* replay now, the old way */
	redwood_deferred[redwood_ndeferred++] = irq_desc_get_irq(desc);
	desc->istate &= ~IRQS_PENDING;
	pmring_log("DEFER irq=%u", irq_desc_get_irq(desc));
}

/*
 * Runs in hard-IRQ context (IRQ_WORK_INIT_HARD): call the handlers directly instead of
 * check_irq_resend(). A GIC/PDC hardware retrigger of a latched edge right after resume
 * stalls the whole SoC on redwood (Wi-Fi ce2/fingerprint/IPA; #69-#73 tests, 2026-12-11).
 */
static void redwood_replay_fn(struct irq_work *work)
{
	unsigned int irqs[REDWOOD_DEFER_MAX], n, i;

	scoped_guard(raw_spinlock, &redwood_defer_lock) {
		n = redwood_ndeferred;
		memcpy(irqs, redwood_deferred, n * sizeof(irqs[0]));
		redwood_ndeferred = 0;
	}

	for (i = 0; i < n; i++) {
		struct irq_desc *desc = irq_to_desc(irqs[i]);

		if (!desc)
			continue;
		guard(raw_spinlock)(&desc->lock);
		if (!desc->action || irqd_irq_inprogress(&desc->irq_data))
			continue;
		/* disabled: keep it, enable_irq() runs it through irq_replay(), not the GIC */
		if (irqd_irq_disabled(&desc->irq_data)) {
			desc->istate |= IRQS_PENDING;
			continue;
		}
		pmring_log("REPLAY irq=%u", irqs[i]);
		kstat_incr_irqs_this_cpu(desc);
		handle_irq_event(desc);
	}
}

static struct irq_work redwood_replay_work = IRQ_WORK_INIT_HARD(redwood_replay_fn);

/**
 * irq_pm_replay_deferred - replay edge IRQs held back by resume_device_irqs()
 *
 * Called after dpm_resume_end(), with every device fully resumed.
 */
void irq_pm_replay_deferred(void)
{
	irq_work_queue(&redwood_replay_work);
}

static void resume_irq(struct irq_desc *desc)
{
	struct irq_data *irqd = &desc->irq_data;

	irqd_clear(irqd, IRQD_WAKEUP_ARMED);

	if (irqd_is_enabled_on_suspend(irqd)) {
		/*
		 * Interrupt marked for wakeup was enabled during suspend
		 * entry. Disable such interrupts to restore them back to
		 * original state.
		 */
		__disable_irq(desc);
		irqd_clear(irqd, IRQD_IRQ_ENABLED_ON_SUSPEND);
	}

	if (desc->istate & IRQS_SUSPENDED)
		goto resume;

	/* Force resume the interrupt? */
	if (!desc->force_resume_depth)
		return;

	/* Pretend that it got disabled ! */
	desc->depth++;
	irq_state_set_disabled(desc);
	irq_state_set_masked(desc);
resume:
	desc->istate &= ~IRQS_SUSPENDED;
	redwood_defer_replay_note(desc);
	{
		unsigned int irqn = irq_desc_get_irq(desc);
		const char *act = (desc->action && desc->action->name) ?
				  desc->action->name : "-";
		pmring_log("RIRQ+ irq=%u istate=0x%x act=%s",
			   irqn, desc->istate, act);
		__enable_irq(desc);
		pmring_log("RIRQ- irq=%u istate=0x%x act=%s",
			   irqn, desc->istate, act);
	}
}

static void resume_irqs(bool want_early)
{
	struct irq_desc *desc;
	int irq;

	for_each_irq_desc(irq, desc) {
		bool is_early = desc->action &&	desc->action->flags & IRQF_EARLY_RESUME;

		if (!is_early && want_early)
			continue;
		if (irq_settings_is_nested_thread(desc))
			continue;

		guard(raw_spinlock_irqsave)(&desc->lock);
		resume_irq(desc);
	}
}

/**
 * rearm_wake_irq - rearm a wakeup interrupt line after signaling wakeup
 * @irq: Interrupt to rearm
 */
void rearm_wake_irq(unsigned int irq)
{
	scoped_irqdesc_get_and_buslock(irq, IRQ_GET_DESC_CHECK_GLOBAL) {
		struct irq_desc *desc = scoped_irqdesc;

		if (!(desc->istate & IRQS_SUSPENDED) || !irqd_is_wakeup_set(&desc->irq_data))
			return;

		desc->istate &= ~IRQS_SUSPENDED;
		irqd_set(&desc->irq_data, IRQD_WAKEUP_ARMED);
		__enable_irq(desc);
	}
}

/**
 * irq_pm_syscore_resume - enable interrupt lines early
 *
 * Enable all interrupt lines with %IRQF_EARLY_RESUME set.
 */
static void irq_pm_syscore_resume(void)
{
	resume_irqs(true);
}

static struct syscore_ops irq_pm_syscore_ops = {
	.resume		= irq_pm_syscore_resume,
};

static int __init irq_pm_init_ops(void)
{
	register_syscore_ops(&irq_pm_syscore_ops);
	return 0;
}

device_initcall(irq_pm_init_ops);

/**
 * resume_device_irqs - enable interrupt lines disabled by suspend_device_irqs()
 *
 * Enable all non-%IRQF_EARLY_RESUME interrupt lines previously
 * disabled by suspend_device_irqs() that have the IRQS_SUSPENDED flag
 * set as well as those with %IRQF_FORCE_RESUME.
 */
void resume_device_irqs(void)
{
	pmring_log("RDIRQ+");
	resume_irqs(false);
	pmring_log("RDIRQ-");
}
