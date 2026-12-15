/* SPDX-License-Identifier: GPL-2.0 */
#ifndef REDWOOD_VOICE_STUB_H
#define REDWOOD_VOICE_STUB_H

struct snd_soc_card;

#ifdef CONFIG_SND_SOC_REDWOOD_VOICE_STUB
int redwood_voice_stub_install(struct snd_soc_card *card);
#else
static inline int redwood_voice_stub_install(struct snd_soc_card *card)
{
	return 0;
}
#endif

#endif
