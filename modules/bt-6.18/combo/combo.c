// SPDX-License-Identifier: GPL-2.0-only
/*
 * Redwood 6.18 combined Bluetooth module: see include/redwood_bt_combo.h.
 * btpower (BT power, /dev/btpower) is required; the SLIMbus audio path
 * (bus, BAM DMA, NGD controller, BT/FM codec) is optional: a failure there is
 * logged and leaves plain Bluetooth working.
 */
#include <linux/module.h>
#include <linux/init.h>

int redwood_combo_init_slimbus_init(void);
int redwood_combo_init_bam_dma_driver_init(void);
int redwood_combo_init_qcom_slim_ngd_init(void);
int redwood_combo_init_btpower_init(void);
int redwood_combo_init_btfm_slim_driver_init(void);
void redwood_combo_exit_slimbus_exit(void);
void redwood_combo_exit_bam_dma_driver_exit(void);
void redwood_combo_exit_qcom_slim_ngd_exit(void);
void redwood_combo_exit_btpower_exit(void);
void redwood_combo_exit_btfm_slim_driver_exit(void);

static bool bus_up, bam_up, ngd_up, btfm_up;

static int __init redwood_bt_combo_init(void)
{
	int ret;

	ret = redwood_combo_init_slimbus_init();
	bus_up = !ret;
	if (ret)
		pr_err("redwood-bt: slimbus bus init failed: %d\n", ret);
	if (bus_up) {
		ret = redwood_combo_init_bam_dma_driver_init();
		bam_up = !ret;
		if (ret)
			pr_err("redwood-bt: bam_dma init failed: %d\n", ret);
	}
	if (bam_up) {
		ret = redwood_combo_init_qcom_slim_ngd_init();
		ngd_up = !ret;
		if (ret)
			pr_err("redwood-bt: slim ngd init failed: %d\n", ret);
	}

	ret = redwood_combo_init_btpower_init();
	if (ret) {
		pr_err("redwood-bt: btpower init failed: %d\n", ret);
		goto unwind;
	}

	if (ngd_up) {
		ret = redwood_combo_init_btfm_slim_driver_init();
		btfm_up = !ret;
		if (ret)
			pr_err("redwood-bt: btfm slim init failed: %d\n", ret);
	}
	pr_info("redwood-bt: btpower up, slimbus audio %s\n",
		btfm_up ? "registered" : "unavailable");
	return 0;

unwind:
	if (ngd_up)
		redwood_combo_exit_qcom_slim_ngd_exit();
	if (bam_up)
		redwood_combo_exit_bam_dma_driver_exit();
	if (bus_up)
		redwood_combo_exit_slimbus_exit();
	return ret;
}

static void __exit redwood_bt_combo_exit(void)
{
	if (btfm_up)
		redwood_combo_exit_btfm_slim_driver_exit();
	redwood_combo_exit_btpower_exit();
	if (ngd_up)
		redwood_combo_exit_qcom_slim_ngd_exit();
	if (bam_up)
		redwood_combo_exit_bam_dma_driver_exit();
	if (bus_up)
		redwood_combo_exit_slimbus_exit();
}

module_init(redwood_bt_combo_init);
module_exit(redwood_bt_combo_exit);
MODULE_LICENSE("GPL v2");
