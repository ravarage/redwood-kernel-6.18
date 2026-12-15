/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Redwood 6.18: btpower, the BT/FM SLIMbus codec and the SLIMbus stack it needs
 * (core, Qualcomm NGD controller, BAM DMA) are linked into one module, so the
 * ROM's single "insmod btpower.ko" brings up the whole Bluetooth audio path.
 * Included right before each driver's module_init/module_exit: turns them into
 * named entry points that combo/combo.c calls in order.
 */
#ifdef REDWOOD_BT_COMBO
#undef module_init
#undef module_exit
#define module_init(fn) \
	int __init redwood_combo_init_##fn(void); \
	int __init redwood_combo_init_##fn(void) { return fn(); }
#define module_exit(fn) \
	void redwood_combo_exit_##fn(void); \
	void redwood_combo_exit_##fn(void) { fn(); }
#endif
