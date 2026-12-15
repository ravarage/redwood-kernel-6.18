// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood: port of the 5.4 downstream smp2p_sleepstate (drivers/soc/qcom/smp2p_sleepstate.c).
 * Tells the ADSP sensor framework (SEE) the AP supports sleep-state signalling (AWAKE bit in the
 * "sleepstate" smp2p entry) and holds a short wakeup source when SEE raises "sleepstate_see",
 * so wake-up sensor events reach the HAL before the AP suspends again.
 */
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeup.h>
#include <linux/soc/qcom/smem_state.h>
#include <linux/suspend.h>
#include <linux/delay.h>

#define AWAKE_BIT	BIT(12)

static struct wakeup_source *notify_ws;

static int sleepstate_pm_notifier(struct notifier_block *nb, unsigned long event, void *unused)
{
	if (event == PM_SUSPEND_PREPARE)
		usleep_range(10000, 10500);	/* 5.4: tuned for SMP2P latency */
	return NOTIFY_DONE;
}

static struct notifier_block sleepstate_pm_nb = {
	.notifier_call = sleepstate_pm_notifier,
	.priority = INT_MAX,
};

static irqreturn_t smp2p_sleepstate_handler(int irq, void *ctxt)
{
	__pm_wakeup_event(notify_ws, 100);	/* 5.4 CONFIG_MACH_XIAOMI value */
	return IRQ_HANDLED;
}

static int smp2p_sleepstate_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct qcom_smem_state *state;
	unsigned int bit;
	int irq, ret;

	state = devm_qcom_smem_state_get(dev, NULL, &bit);
	if (IS_ERR(state))
		return dev_err_probe(dev, PTR_ERR(state), "no sleepstate smem state\n");

	irq = of_irq_get_byname(dev->of_node, "smp2p-sleepstate-in");
	if (irq <= 0)
		return dev_err_probe(dev, irq ? irq : -ENXIO, "no smp2p-sleepstate-in irq\n");

	notify_ws = wakeup_source_register(dev, "smp2p-sleepstate");
	if (!notify_ws)
		return -ENOMEM;

	ret = devm_request_threaded_irq(dev, irq, NULL, smp2p_sleepstate_handler,
					IRQF_ONESHOT | IRQF_TRIGGER_RISING, "smp2p_sleepstate", dev);
	if (ret) {
		wakeup_source_unregister(notify_ws);
		return ret;
	}

	ret = register_pm_notifier(&sleepstate_pm_nb);
	if (ret) {
		wakeup_source_unregister(notify_ws);
		return ret;
	}

	qcom_smem_state_update_bits(state, AWAKE_BIT, AWAKE_BIT);
	dev_info(dev, "redwood: sleepstate AWAKE set, see irq %d\n", irq);
	return 0;
}

static const struct of_device_id smp2p_sleepstate_match[] = {
	{ .compatible = "qcom,smp2p-sleepstate" },
	{}
};

static struct platform_driver smp2p_sleepstate_driver = {
	.probe = smp2p_sleepstate_probe,
	.driver = {
		.name = "smp2p_sleepstate",
		.of_match_table = smp2p_sleepstate_match,
		.suppress_bind_attrs = true,
	},
};
builtin_platform_driver(smp2p_sleepstate_driver);
