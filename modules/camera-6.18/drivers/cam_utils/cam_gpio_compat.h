/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * redwood 6.18: struct gpio (legacy gpio_request_array() table entry) is gone from <linux/gpio.h>.
 * The camera driver only uses it as its own GPIO table type.
 */
#ifndef _CAM_GPIO_COMPAT_H_
#define _CAM_GPIO_COMPAT_H_

#include <linux/version.h>
#include <linux/gpio.h>

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 13, 0)
struct gpio {
	unsigned int	gpio;
	unsigned long	flags;
	const char	*label;
};
#endif

#endif /* _CAM_GPIO_COMPAT_H_ */
