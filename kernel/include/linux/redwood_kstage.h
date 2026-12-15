/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _LINUX_REDWOOD_KSTAGE_H
#define _LINUX_REDWOOD_KSTAGE_H

/*
 * redwood-kstage: numbered boot points for early-boot bisection.
 *
 * With redwood.kstage=N on the kernel command line, redwood_kstage(N)
 * acts at that point (power-off, hang, or dump+reboot depending on
 * redwood.kmode). Without the parameter every call returns immediately
 * (feature off). redwood.ktimeout=<seconds> dumps the log and restarts
 * after N seconds even if boot never reaches a kstage point.
 */
void redwood_kstage(int n);

#endif /* _LINUX_REDWOOD_KSTAGE_H */
