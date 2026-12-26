// SPDX-License-Identifier: GPL-2.0-only
/* A compressed playback device without hardware, for the drain check in ../init.c. */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>
#include <sound/compress_driver.h>
#include <sound/core.h>
#include <sound/initval.h>

enum { DRAIN_LATER, DRAIN_AT_ONCE, DRAIN_FAILS };
static int mode;
module_param(mode, int, 0644);

static struct platform_device *pdev;
static struct snd_card *card;
static struct snd_compr compr;
static struct snd_compr_stream *cur;

static void drained(struct work_struct *work)
{
	snd_compr_drain_notify(cur);
}
static DECLARE_DELAYED_WORK(drain_work, drained);

static int fake_open(struct snd_compr_stream *s)
{
	cur = s;
	return 0;
}

static int fake_free(struct snd_compr_stream *s)
{
	cancel_delayed_work_sync(&drain_work);
	return 0;
}

static int fake_set_params(struct snd_compr_stream *s, struct snd_compr_params *p)
{
	return 0;
}

static int fake_set_metadata(struct snd_compr_stream *s, struct snd_compr_metadata *m)
{
	return 0;
}

static int fake_copy(struct snd_compr_stream *s, char __user *buf, size_t count)
{
	return count;
}

static int fake_pointer(struct snd_compr_stream *s, struct snd_compr_tstamp64 *t)
{
	t->copied_total = s->runtime->total_bytes_available;
	return 0;
}

static int fake_trigger(struct snd_compr_stream *s, int cmd)
{
	if (cmd != SND_COMPR_TRIGGER_DRAIN && cmd != SND_COMPR_TRIGGER_PARTIAL_DRAIN)
		return 0;
	if (mode == DRAIN_FAILS)
		return -EIO;
	if (mode == DRAIN_AT_ONCE)
		snd_compr_drain_notify(s);
	else
		schedule_delayed_work(&drain_work, HZ / 5);
	return 0;
}

static struct snd_compr_ops fake_ops = {
	.open = fake_open,
	.free = fake_free,
	.set_params = fake_set_params,
	.set_metadata = fake_set_metadata,
	.trigger = fake_trigger,
	.pointer = fake_pointer,
	.copy = fake_copy,
};

static int __init fake_init(void)
{
	int ret;

	pdev = platform_device_register_simple("compr_fake", -1, NULL, 0);
	if (IS_ERR(pdev))
		return PTR_ERR(pdev);
	ret = snd_card_new(&pdev->dev, 0, SNDRV_DEFAULT_STR1, THIS_MODULE, 0, &card);
	if (ret)
		goto err_dev;
	compr.ops = &fake_ops;
	ret = snd_compress_new(card, 0, SND_COMPRESS_PLAYBACK, "fake", &compr);
	if (!ret)
		ret = snd_card_register(card);
	if (!ret)
		return 0;
	snd_card_free(card);
err_dev:
	platform_device_unregister(pdev);
	return ret;
}
module_init(fake_init);

static void __exit fake_exit(void)
{
	snd_card_free(card);
	platform_device_unregister(pdev);
}
module_exit(fake_exit);

MODULE_DESCRIPTION("Compressed playback device without hardware");
MODULE_LICENSE("GPL");
