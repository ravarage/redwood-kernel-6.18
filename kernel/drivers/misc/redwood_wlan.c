// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood m4: /dev/wlan for the ROM's Wi-Fi HAL (WIFI_DRIVER_STATE_CTRL_PARAM). qcacld turns the
 * chip on and off when "ON"/"OFF" is written here; ath11k has no such switch, the interface is up
 * as soon as the WPSS runs, so the write only has to succeed.
 */
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>

static ssize_t rw_wlan_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
	return count;
}

static const struct file_operations rw_wlan_fops = {
	.owner = THIS_MODULE,
	.write = rw_wlan_write,
	.llseek = noop_llseek,
};

static struct miscdevice rw_wlan_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "wlan",
	.fops = &rw_wlan_fops,
	.mode = 0666,
};
module_misc_device(rw_wlan_dev);

MODULE_DESCRIPTION("redwood: Wi-Fi HAL driver state control for ath11k");
MODULE_LICENSE("GPL");
