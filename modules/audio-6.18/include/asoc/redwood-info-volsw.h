/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __REDWOOD_INFO_VOLSW_H
#define __REDWOOD_INFO_VOLSW_H

#include <linux/string.h>
#include <sound/soc.h>

/*
 * redwood 6.18: the 5.4 snd_soc_info_volsw, for the SOC_SINGLE_MULTI_EXT controls.
 * 6.18 picks BOOLEAN from max - min (= xcount = 1) instead of platform_max (xmax), so
 * "Voc VSID" (xmax 0xFFFFFFFF) became BOOLEAN, tinyalsa wrote !!vsid = 1 and
 * voc_start_record failed "Invalid session id:1": no in-call recording (BCR), 2026-12-11.
 */
static inline int redwood_info_volsw_54(struct snd_kcontrol *kcontrol,
					struct snd_ctl_elem_info *uinfo)
{
	struct soc_mixer_control *mc =
		(struct soc_mixer_control *)kcontrol->private_value;
	int platform_max = mc->platform_max ? mc->platform_max : mc->max;

	if (platform_max == 1 && !strstr(kcontrol->id.name, " Volume")) {
		uinfo->type = SNDRV_CTL_ELEM_TYPE_BOOLEAN;
		uinfo->value.integer.max = platform_max;
	} else {
		uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
		uinfo->value.integer.max = platform_max - mc->min;
	}
	uinfo->count = snd_soc_volsw_is_stereo(mc) ? 2 : 1;
	uinfo->value.integer.min = 0;
	return 0;
}

#endif
