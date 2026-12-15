// SPDX-License-Identifier: GPL-2.0
/*
 * redwood m4-voice: stock voice mixer control stubs for the QTI audio HAL
 *
 * The stock driver registers the voice/VoIP controls on its q6voice platform
 * component (audio-6.0 asoc/msm-pcm-voice-v2.c msm_voice_controls[] and
 * asoc/msm-pcm-voip-v2.c msm_voip_controls[]). This kernel has no q6voice,
 * so the QTI audio HAL's audio_hw_acdb acdb_init_v2 fails with "Could not get
 * ctl for mixer cmd - CVD Version" and sound_trigger's platform_stdev_init
 * SEGVs in libacdbloader (acdb_loader_deallocate_ACDB on a NULL handle) at
 * boot (logs/m4-boot24-live.txt ~t=48 s); audio_route logs "Control 'Voice Rx
 * Device Mute' doesn't exist" for every voice/voip control of
 * ref/audio/mixer_paths_yupikidp.xml (~t=51 s).
 *
 * These card-level controls mirror the stock names, types, ranges and counts
 * as inert stubs: put stores the values, get returns them. "CVD Version"
 * returns CVD_VERSION_DEFAULT zero-padded - the real string comes from the
 * voice DSP via voc_get_cvd_version. The info quirks of the stock
 * snd_soc_info_multi_ext/snd_soc_info_volsw are reproduced so userspace sees
 * what it sees on the stock kernel: max 1 without " Volume" in the name is
 * BOOLEAN, and VSID_MAX 0xFFFFFFFF truncates to int -1 in the stock
 * soc_multi_mixer_control.max field.
 */
#include <linux/module.h>
#include <sound/soc.h>

#include "redwood-voice-stub.h"

/* stock include/dsp/q6voice.h */
#define CVD_VERSION_STRING_MAX_SIZE	31
#define VSID_MAX			0xFFFFFFFF	/* ALL_SESSION_VSID */
/* stock asoc/msm-pcm-voip-v2.c */
#define MAX_RAMP_DURATION		5000
#define VOIP_MODE_MAX			15	/* MODE_G711A */
#define VOIP_RATE_MAX			23850
#define VOC_1_RATE			4	/* enum msm_audio_voc_rate */

#define STUB_MAX_VALUES	3		/* largest count in stub_ctls[] */

enum stub_kind {
	STUB_RANGE,	/* min 0 .. max, count values (stock multi/single ext) */
	STUB_ENUM,
	STUB_BYTES,	/* read-only */
};

struct stub_ctl {
	const char *name;
	enum stub_kind kind;
	int max;
	int count;
	const char *const *enum_texts;
	int enum_items;
	long vals[STUB_MAX_VALUES];
};

static const char *const tty_mode_texts[] = { "OFF", "HCO", "VCO", "FULL" };

/*
 * stock msm_voice_controls[] (msm-pcm-voice-v2.c:892) without the DTMF and
 * Voc Rec Config entries, then msm_voip_controls[] (msm-pcm-voip-v2.c:287),
 * in stock order. Counts and maxima are the stock macro arguments.
 */
static struct stub_ctl stub_ctls[] = {
	{ .name = "Voice Rx Device Mute", .kind = STUB_RANGE, .max = VSID_MAX,
	  .count = 3 },
	{ .name = "Voice Tx Device Mute", .kind = STUB_RANGE, .max = VSID_MAX,
	  .count = 3 },
	{ .name = "Voice Tx Mute", .kind = STUB_RANGE, .max = VSID_MAX,
	  .count = 3 },
	{ .name = "Voice Rx Gain", .kind = STUB_RANGE, .max = VSID_MAX,
	  .count = 3 },
	{ .name = "TTY Mode", .kind = STUB_ENUM, .count = 1,
	  .enum_texts = tty_mode_texts, .enum_items = 4 },
	{ .name = "Slowtalk Enable", .kind = STUB_RANGE, .max = VSID_MAX,
	  .count = 2 },
	{ .name = "Voice ECNS Enable", .kind = STUB_RANGE, .max = VSID_MAX,
	  .count = 3 },
	{ .name = "Voice Topology Disable", .kind = STUB_RANGE, .max = VSID_MAX,
	  .count = 2 },
	{ .name = "HD Voice Enable", .kind = STUB_RANGE, .max = VSID_MAX,
	  .count = 2 },
	{ .name = "CVD Version", .kind = STUB_BYTES },
	{ .name = "Voice Sidetone Enable", .kind = STUB_RANGE, .max = 1,
	  .count = 1 },
	{ .name = "Voice Mic Break Enable", .kind = STUB_RANGE, .max = 1,
	  .count = 1 },
	{ .name = "Voip Tx Mute", .kind = STUB_RANGE, .max = MAX_RAMP_DURATION,
	  .count = 2 },
	{ .name = "Voip Rx Gain", .kind = STUB_RANGE, .max = MAX_RAMP_DURATION,
	  .count = 2 },
	{ .name = "Voip Mode Config", .kind = STUB_RANGE, .max = VOIP_MODE_MAX,
	  .count = 1 },
	{ .name = "Voip Rate Config", .kind = STUB_RANGE, .max = VOIP_RATE_MAX,
	  .count = 1 },
	{ .name = "Voip Evrc Min Max Rate Config", .kind = STUB_RANGE,
	  .max = VOC_1_RATE, .count = 2 },
	{ .name = "Voip Dtx Mode", .kind = STUB_RANGE, .max = 1, .count = 1 },
};

static struct snd_kcontrol_new stub_controls[ARRAY_SIZE(stub_ctls)];

/* CVD_VERSION_DEFAULT zero-padded to CVD_VERSION_STRING_MAX_SIZE */
static const char cvd_version_default[CVD_VERSION_STRING_MAX_SIZE] = "";

static int stub_info(struct snd_kcontrol *kcontrol,
		     struct snd_ctl_elem_info *uinfo)
{
	struct stub_ctl *c = (struct stub_ctl *)kcontrol->private_value;

	switch (c->kind) {
	case STUB_RANGE:
		/* stock snd_soc_info_multi_ext/snd_soc_info_volsw */
		if (c->max == 1 && !strnstr(kcontrol->id.name, " Volume", 30))
			uinfo->type = SNDRV_CTL_ELEM_TYPE_BOOLEAN;
		else
			uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
		uinfo->count = c->count;
		uinfo->value.integer.min = 0;
		uinfo->value.integer.max = c->max;
		return 0;
	case STUB_ENUM:
		uinfo->type = SNDRV_CTL_ELEM_TYPE_ENUMERATED;
		uinfo->count = 1;
		uinfo->value.enumerated.items = c->enum_items;
		if (uinfo->value.enumerated.item >= c->enum_items)
			uinfo->value.enumerated.item = c->enum_items - 1;
		strscpy(uinfo->value.enumerated.name,
			c->enum_texts[uinfo->value.enumerated.item],
			sizeof(uinfo->value.enumerated.name));
		return 0;
	case STUB_BYTES:
		uinfo->type = SNDRV_CTL_ELEM_TYPE_BYTES;
		uinfo->count = CVD_VERSION_STRING_MAX_SIZE;
		return 0;
	}

	return -EINVAL;
}

static int stub_get(struct snd_kcontrol *kcontrol,
		    struct snd_ctl_elem_value *ucontrol)
{
	struct stub_ctl *c = (struct stub_ctl *)kcontrol->private_value;
	int i;

	switch (c->kind) {
	case STUB_BYTES:
		memcpy(ucontrol->value.bytes.data, cvd_version_default,
		       CVD_VERSION_STRING_MAX_SIZE);
		return 0;
	case STUB_ENUM:
		ucontrol->value.enumerated.item[0] = c->vals[0];
		return 0;
	case STUB_RANGE:
		for (i = 0; i < c->count; i++)
			ucontrol->value.integer.value[i] = c->vals[i];
		return 0;
	}

	return -EINVAL;
}

static int stub_put(struct snd_kcontrol *kcontrol,
		    struct snd_ctl_elem_value *ucontrol)
{
	struct stub_ctl *c = (struct stub_ctl *)kcontrol->private_value;
	int i;

	switch (c->kind) {
	case STUB_ENUM:
		c->vals[0] = ucontrol->value.enumerated.item[0];
		return 0;
	case STUB_RANGE:
		for (i = 0; i < c->count; i++)
			c->vals[i] = ucontrol->value.integer.value[i];
		return 0;
	case STUB_BYTES:
		break;	/* read-only: no put is registered */
	}

	return -EINVAL;
}

int redwood_voice_stub_install(struct snd_soc_card *card)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(stub_ctls); i++) {
		stub_controls[i].iface = SNDRV_CTL_ELEM_IFACE_MIXER;
		stub_controls[i].name = stub_ctls[i].name;
		stub_controls[i].info = stub_info;
		stub_controls[i].get = stub_get;
		stub_controls[i].private_value = (unsigned long)&stub_ctls[i];
		if (stub_ctls[i].kind == STUB_BYTES)
			stub_controls[i].access = SNDRV_CTL_ELEM_ACCESS_READ;
		else
			stub_controls[i].put = stub_put;
	}

	card->controls = stub_controls;
	card->num_controls = ARRAY_SIZE(stub_controls);
	return 0;
}
EXPORT_SYMBOL_GPL(redwood_voice_stub_install);
