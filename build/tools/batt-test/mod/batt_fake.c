// SPDX-License-Identifier: GPL-2.0-only
/*
 * Fake charger firmware for batt-test. It stands in for pmic_glink.ko, so that the real qcom_battmgr.ko talks to it.
 * "<name> <value>" written to /proc/battfw changes one of the values below, "restart 1" is a restart of the audio DSP
 * that runs the firmware, "notify <n>" sends a notification. Reading it shows the values and what the driver has set.
 */
#include <linux/auxiliary_bus.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/soc/qcom/pdr.h>
#include <linux/soc/qcom/pmic_glink.h>
#include <linux/workqueue.h>

struct pmic_glink_client {
	void (*cb)(const void *data, size_t len, void *priv);
	void (*pdr)(void *priv, int state);
	void *priv;
};

enum { ONLINE, TBAT, TCONN, VBUS, IBUS, STUBBORN, MUTE, LOSE, ERR, DELAY, STATE, SOC, RM, FCC, NR_VALUES };
static const char * const names[] = {
	"online", "tbat", "tconn", "vbus", "ibus",	/* 0.1 C, mV and mA; 0 mV: what the charger gives by itself */
	"stubborn",					/* keep the power after pd_verifed=0 */
	"mute", "lose",					/* no answer at all, no answer about this property */
	"err", "delay",					/* answer "failed", answer after so many ms */
	"state", "soc", "rm", "fcc",
};
static int v[NR_VALUES] = { [TBAT] = 250, [TCONN] = 300, [SOC] = 5000, [RM] = 2425000, [FCC] = 5000000 };

/* set by the driver */
static int pd, suspend, level, fcc_cap, notif_on, nr_pd1, nr_pd0, nr_req, nr_overlap, fast;
static u8 digest[32];
static u32 words[4];
static u32 xm[128];

static DEFINE_SPINLOCK(client_lock);	/* held while the driver is called, as in pmic_glink */
static DEFINE_MUTEX(state_lock);
static struct pmic_glink_client *client;
static bool running = true;

struct reply { struct delayed_work work; size_t len; __le32 d[40]; };
static struct workqueue_struct *wq;
static atomic_t pending = ATOMIC_INIT(0);

static void deliver(const void *d, size_t len)
{
	unsigned long flags;

	spin_lock_irqsave(&client_lock, flags);
	if (client)
		client->cb(d, len, client->priv);
	spin_unlock_irqrestore(&client_lock, flags);
}

static void reply_work(struct work_struct *w)
{
	struct reply *r = container_of(to_delayed_work(w), struct reply, work);

	atomic_dec(&pending);
	deliver(r->d, r->len);
	kfree(r);
}

static void notify(u32 n)
{
	struct { struct pmic_glink_hdr hdr; __le32 n; } m = {
		{ cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR), cpu_to_le32(PMIC_GLINK_NOTIFY), cpu_to_le32(7) }, cpu_to_le32(n) };

	deliver(&m, sizeof(m));
}

static int vbus(void) { return !v[ONLINE] ? 0 : v[VBUS] ? v[VBUS] : pd || fast ? 10000 : 9000; }
static int ibus(void) { return !v[ONLINE] || suspend ? 0 : v[IBUS] ? v[IBUS] : pd || fast ? 6000 : 2000; }

static int usb_get(u32 p)
{
	switch (p) {
	case 0: return v[ONLINE];
	case 1: return vbus() * 1000;
	case 3: return ibus() * 1000;
	default: return 0;
	}
}

static int bat_get(u32 p)
{
	switch (p) {
	case 0: return v[ONLINE] && !suspend ? 1 : 2;
	case 4: return v[SOC];
	case 12: return fcc_cap;
	case 13: return v[TBAT] * 10;
	default: return 1000 + p;
	}
}

static u32 xm_get(u32 p)
{
	switch (p) {
	case 2: return v[TCONN];
	case 45: return suspend;
	case 59: return pd;
	case 80: return v[RM];
	case 81: return v[FCC];
	default: return p < 128 ? xm[p] : 0;
	}
}

static void xm_set(u32 p, u32 val)
{
	if (p < 128)
		xm[p] = val;
	if (p == 45)
		suspend = val;
	if (p == 59) {
		fast = !val && pd && v[STUBBORN];
		pd = val;
		if (val)
			nr_pd1++;
		else
			nr_pd0++;
	}
}

int pmic_glink_send(struct pmic_glink_client *c, void *data, size_t len)
{
	__le32 *q = data;
	u32 op = le32_to_cpu(q[2]), p = len > 16 ? le32_to_cpu(q[4]) : 0, val = len > 20 ? le32_to_cpu(q[5]) : 0;
	struct reply *r;

	guard(mutex)(&state_lock);
	if (!running)
		return -ECONNRESET;
	nr_req++;
	if (atomic_read(&pending))
		nr_overlap++;
	if (v[MUTE])
		return 0;
	r = kzalloc(sizeof(*r), GFP_KERNEL);
	if (!r)
		return -ENOMEM;
	INIT_DELAYED_WORK(&r->work, reply_work);
	memcpy(r->d, q, 12);
	r->len = 24;
	r->d[3] = cpu_to_le32(p);
	r->d[5] = cpu_to_le32(v[ERR]);
	if (op == 4) {
		notif_on = 1;
		r->len = 16;
	} else if (op == 0x30 && p == 19) {	/* model name */
		r->len = 12 + 4 + 128;
		strscpy((char *)&r->d[4], "BM5J", 16);
	} else if (op == 0x30) {
		r->d[4] = cpu_to_le32(bat_get(p));
	} else if (op == 0x31) {
		if (!v[ERR] && p == 10)
			level = val;
		if (!v[ERR] && p == 12)
			fcc_cap = val;
	} else if (op == 0x32) {
		r->d[4] = cpu_to_le32(usb_get(p));
	} else if (op == 0x50 && len == 0x34) {
		r->len = 0x34;
		r->d[3] = q[3];
		memcpy(&r->d[4], digest, 32);
	} else if (op == 0x51 && len == 0x34) {
		r->len = 0x34;
		r->d[3] = q[3];
		memcpy(digest, &q[4], 32);
	} else if ((op == 0x50 || op == 0x51) && len == 0x20) {
		r->len = 0x20;
		r->d[3] = q[3];
		if (op == 0x51)
			memcpy(words, &q[4], 16);
		memcpy(&r->d[4], words, 16);
	} else if (op == 0x50) {
		r->d[4] = cpu_to_le32(xm_get(p));
	} else if (op == 0x51 && !v[ERR]) {
		xm_set(p, val);
		r->d[4] = q[5];
	}
	if (op >= 0x50 && v[LOSE] && p == v[LOSE]) {
		kfree(r);
		return 0;
	}
	atomic_inc(&pending);
	queue_delayed_work(wq, &r->work, msecs_to_jiffies(v[DELAY]));
	return 0;
}
EXPORT_SYMBOL_GPL(pmic_glink_send);

static void client_release(struct device *dev, void *res)
{
	unsigned long flags;

	spin_lock_irqsave(&client_lock, flags);
	client = NULL;
	spin_unlock_irqrestore(&client_lock, flags);
}

struct pmic_glink_client *devm_pmic_glink_client_alloc(struct device *dev, unsigned int id,
						       void (*cb)(const void *, size_t, void *),
						       void (*pdr)(void *, int), void *priv)
{
	struct pmic_glink_client *c = devres_alloc(client_release, sizeof(*c), GFP_KERNEL);

	if (!c)
		return ERR_PTR(-ENOMEM);
	c->cb = cb;
	c->pdr = pdr;
	c->priv = priv;
	devres_add(dev, c);
	return c;
}
EXPORT_SYMBOL_GPL(devm_pmic_glink_client_alloc);

static void set_state(bool s)
{
	unsigned long flags;

	spin_lock_irqsave(&client_lock, flags);
	running = s;
	if (client)
		client->pdr(client->priv, s ? SERVREG_SERVICE_STATE_UP : SERVREG_SERVICE_STATE_DOWN);
	spin_unlock_irqrestore(&client_lock, flags);
}

void pmic_glink_client_register(struct pmic_glink_client *c)
{
	guard(mutex)(&state_lock);
	client = c;
	set_state(running);
}
EXPORT_SYMBOL_GPL(pmic_glink_client_register);

static int show(struct seq_file *m, void *u)
{
	seq_printf(m, "pd=%d suspend=%d level=%d fccset=%d pd1=%d pd0=%d req=%d overlap=%d notif=%d mw=%d vdm=%d words=%08x%08x\n",
		   pd, suspend, level, fcc_cap, nr_pd1, nr_pd0, nr_req, nr_overlap, notif_on,
		   vbus() * ibus() / 1000, xm[53], words[0], words[1]);
	return 0;
}

static ssize_t fw_write(struct file *f, const char __user *u, size_t n, loff_t *pos)
{
	char b[40], name[16];
	int val, i;

	if (n >= sizeof(b) || copy_from_user(b, u, n))
		return -EINVAL;
	b[n] = 0;
	if (sscanf(b, "%15s %i", name, &val) != 2)
		return -EINVAL;
	if (!strcmp(name, "notify")) {
		notify(val);
		return n;
	}
	if (!strcmp(name, "restart")) {
		mutex_lock(&state_lock);
		set_state(false);
		pd = suspend = level = fcc_cap = notif_on = fast = 0;
		mutex_unlock(&state_lock);
		msleep(val);
		mutex_lock(&state_lock);
		set_state(true);
		mutex_unlock(&state_lock);
		return n;
	}
	i = match_string(names, NR_VALUES, name);
	if (i < 0)
		return i;
	v[i] = val;
	if (i == ONLINE) {
		if (!val)
			pd = fast = 0;	/* the contract ends with the plug */
		notify(0x32);
	}
	return n;
}

static int fw_open(struct inode *i, struct file *f) { return single_open(f, show, NULL); }
static const struct proc_ops fw_ops = {
	.proc_open = fw_open, .proc_read = seq_read, .proc_write = fw_write, .proc_lseek = seq_lseek, .proc_release = single_release,
};

static struct auxiliary_device aux;
static struct platform_device *pdev;

static void aux_release(struct device *dev) { }

static int __init fake_init(void)
{
	int ret;

	wq = alloc_workqueue("battfw", 0, 0);
	pdev = platform_device_alloc("battfw", -1);
	if (!wq || !pdev)
		return -ENOMEM;
	pdev->dev.of_node = of_find_node_by_path("/pmic-glink");
	ret = platform_device_add(pdev);
	if (ret)
		return ret;
	proc_create("battfw", 0666, NULL, &fw_ops);
	aux.name = "power-supply";
	aux.dev.parent = &pdev->dev;
	aux.dev.release = aux_release;
	ret = auxiliary_device_init(&aux);
	return ret ? ret : __auxiliary_device_add(&aux, "pmic_glink");
}
module_init(fake_init);
MODULE_DESCRIPTION("fake charger firmware");
MODULE_LICENSE("GPL");
