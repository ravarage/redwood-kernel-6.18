// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood-kstage: numbered boot points for early-boot bisection.
 *
 * With redwood.kstage=N on the kernel command line, redwood_kstage(N)
 * acts at that numbered boot point. The action is selected with
 * redwood.kmode=:
 *   (unset)  power the machine off (phone stays off = point reached)
 *   hang     disable IRQs and spin forever (phone freezes = reached)
 *   reboot   dump the kernel log to pstore and restart cleanly
 *            (warm reset keeps RAM so the 5.4 kernel can read the
 *            ramoops record; only safe from point 2 onwards, point 1
 *            falls back to power-off)
 *
 * redwood.ktimeout=<seconds> independently dumps the log and restarts
 * after N seconds even if boot never reaches a kstage point (use this
 * to capture the log of a boot that hangs late). Arming is best-effort:
 * a hard hang before the timer is set will still not fire.
 *
 * Without either parameter every call is a no-op.
 */
#include <linux/arm-smccc.h>
#include <linux/delay.h>
#include <linux/hrtimer.h>
#include <linux/init.h>
#include <linux/irqflags.h>
#include <linux/kmsg_dump.h>
#include <linux/kernel.h>
#include <linux/pm.h>
#include <linux/printk.h>
#include <linux/reboot.h>
#include <linux/redwood_kstage.h>
#include <uapi/linux/psci.h>

static int redwood_kstage_point;
static bool redwood_kstage_hang;
static bool redwood_kstage_reboot;
static unsigned int redwood_ktimeout_secs;

static int __init early_redwood_kstage(char *arg)
{
	int val;

	if (!arg)
		return -EINVAL;
	if (kstrtoint(arg, 0, &val))
		return -EINVAL;
	redwood_kstage_point = val;
	return 0;
}
early_param("redwood.kstage", early_redwood_kstage);

static int __init early_redwood_kmode(char *arg)
{
	if (arg && !strcmp(arg, "hang"))
		redwood_kstage_hang = true;
	else if (arg && !strcmp(arg, "reboot"))
		redwood_kstage_reboot = true;
	return 0;
}
early_param("redwood.kmode", early_redwood_kmode);

static int __init early_redwood_ktimeout(char *arg)
{
	unsigned int val;

	if (!arg)
		return -EINVAL;
	if (kstrtouint(arg, 0, &val))
		return -EINVAL;
	redwood_ktimeout_secs = val;
	return 0;
}
early_param("redwood.ktimeout", early_redwood_ktimeout);

/*
 * Dump the kernel log to pstore (ramoops records reason <= max-reason 4;
 * KMSG_DUMP_SHUTDOWN is 4) and restart. reboot=warm on the cmdline keeps
 * DDR contents so the running 5.4 kernel can read the record afterwards.
 * Safe from mm_core_init() onwards (point 2). Must not allocate.
 */
static void __noreturn redwood_kdump_restart(const char *why)
{
	pr_emerg("redwood-kstage: %s, dumping klog to pstore and restarting\n",
		 why);

	/*
	 * Explicit SHUTDOWN dump first so ramoops gets reason 4 even if the
	 * emergency path below races or only records EMERG (3). Both are
	 * <= 4 so either is kept.
	 */
	kmsg_dump(KMSG_DUMP_SHUTDOWN);

	/*
	 * emergency_restart(): kmsg_dump(EMERG), machine_emergency_restart().
	 * Safe in interrupt context, does not allocate, skips reboot notifiers
	 * (those could hang on a half-dead boot).
	 */
	emergency_restart();

	/* Restart failed: hang rather than fall back into the boot. */
	for (;;)
		cpu_relax();
}

/* Time-based trigger: dump + restart after redwood.ktimeout seconds. */
static enum hrtimer_restart redwood_ktimeout_fn(struct hrtimer *t)
{
	char why[48];

	snprintf(why, sizeof(why), "timeout %u s reached", redwood_ktimeout_secs);
	redwood_kdump_restart(why);
	return HRTIMER_NORESTART;
}

static struct hrtimer redwood_ktimeout_timer;

static int __init redwood_ktimeout_arm(void)
{
	if (!redwood_ktimeout_secs)
		return 0;

	/*
	 * 2026-11-17: BOOTTIME so suspended time counts (MONOTONIC stops in
	 * suspend: boot237 outlived its 360 s timer while asleep). A suspended
	 * phone still needs a wakeup for this to fire; init holds a wakelock.
	 */
	hrtimer_setup(&redwood_ktimeout_timer, redwood_ktimeout_fn,
		      CLOCK_BOOTTIME, HRTIMER_MODE_REL);
	hrtimer_start(&redwood_ktimeout_timer,
		      ktime_set(redwood_ktimeout_secs, 0), HRTIMER_MODE_REL);
	pr_emerg("redwood-kstage: ktimeout armed, restart in %u s\n",
		 redwood_ktimeout_secs);
	return 0;
}
/*
 * early_initcall runs from kernel_init_freeable() -> do_pre_smp_initcalls(),
 * after time_init() so the hrtimer works, and before the bulk of the
 * initcalls, so a stuck probe still gets the dump.
 */
early_initcall(redwood_ktimeout_arm);

void redwood_kstage(int n)
{
	struct arm_smccc_res res;
	char why[48];

	/* Feature off, or this is not the selected point. */
	if (redwood_kstage_point != n)
		return;

	if (redwood_kstage_hang) {
		local_irq_disable();
		pr_emerg("redwood-kstage: point %d reached, hanging\n", n);
		for (;;)
			cpu_relax();
	}

	/*
	 * Reboot mode: clean restart with a pstore dump. Only safe after
	 * mm_core_init(); point 1 sits right after setup_arch() where the
	 * dump path may allocate, so it falls back to power-off below.
	 */
	if (redwood_kstage_reboot && n >= 2) {
		snprintf(why, sizeof(why), "kstage point %d reached", n);
		redwood_kdump_restart(why);
	}

	pr_emerg("redwood-kstage: point %d reached, powering off\n", n);

	/*
	 * Prefer machine_power_off(): local_irq_disable, smp_send_stop,
	 * do_kernel_power_off() -> pm_power_off() (PSCI SYSTEM_OFF after
	 * psci_dt_init() in setup_arch).
	 *
	 * do_kernel_power_off() registers a temporary sys-off handler and
	 * therefore allocates memory. That is only safe after mm_core_init(),
	 * i.e. from point 2 onwards. Point 1 sits right after setup_arch()
	 * and must take the direct path below.
	 */
	if (n >= 2) {
		machine_power_off();
		/* Only reached if the power-off call chain did not run. */
	}

	if (pm_power_off) {
		pm_power_off();
	} else {
		/* PSCI 0.2 SYSTEM_OFF (0x84000008) via SMC. */
		arm_smccc_smc(PSCI_0_2_FN_SYSTEM_OFF, 0, 0, 0, 0, 0, 0, 0, &res);
	}

	/* Power-off failed: hang rather than fall back into the boot. */
	for (;;)
		cpu_relax();
}
