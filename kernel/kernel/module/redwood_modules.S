/* SPDX-License-Identifier: GPL-2.0 */
/* redwood: the modules listed in redwood_modules.h, for redwood_kgsl_override=1 */
#ifndef CONFIG_DEVTMPFS		/* set only in the recovery kernel, which loads its own modules */
	.section .rodata.redwood_modules, "a"

#define RW_MODULE(id, file)		\
	.balign 16;			\
	.globl redwood_ko_##id;		\
redwood_ko_##id:			\
	.incbin file;			\
	.globl redwood_ko_##id##_end;	\
redwood_ko_##id##_end:
#include "redwood_modules.h"
#endif
