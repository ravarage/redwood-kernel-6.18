/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_REDWOOD_BOOT_H
#define _LINUX_REDWOOD_BOOT_H

#include <linux/init.h>
#include <linux/string.h>

/*
 * redwood (recovery-as-boot): ABL adds androidboot.force_normal_boot=1 only for a
 * normal boot. In recovery the display driver (msm_drm, a ROM module) never loads,
 * so the boot-time display path (simple-framebuffer: MDSS GDSC, clocks, regulators,
 * MDP bandwidth) must not be cleaned up as "unused", or the recovery UI goes grey.
 */
static inline bool redwood_recovery_boot(void)
{
	return saved_command_line &&
	       !strstr(saved_command_line, "androidboot.force_normal_boot=1");
}

#endif
