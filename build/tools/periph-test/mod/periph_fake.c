// SPDX-License-Identifier: GPL-2.0-only
/*
 * Fake hardware for periph-test: a GPIO chip with interrupts, an I2C bus with an AW86927 haptic chip (0x5a) and an
 * SN100 NFC chip (0x28), and an SPMI bus whose registers are plain memory (PMIC with the flash LED
 * module, the clock with its alarm, the temperature alarm, the power and volume down keys and the battery current limiter, whose limits go to a cooling device here).
 * /proc/periph shows what the chips saw. "nfc mute=<0|1>" written to it makes the NFC chip stop answering,
 * "flash <n> <on ms> <off ms>" acts as the camera on flash switch 0: n=2 sets the times, 1 fires, 0 switches off,
 * "adc <ms>" sets how long the voltage converter takes; channel n of PMIC s reads as 0x400 * s + 0x40 * n,
 * "temp <state>" sets the state of the temperature alarm (0 to 7),
 * "keys <n>" sets the keys that are held (128 power, 64 volume down), "bcl <levels>" sets the levels the battery has crossed (bit 0 to 2).
 */
#include <linux/delay.h>
#include <linux/gpio/driver.h>
#include <linux/hrtimer.h>
#include <linux/i2c.h>
#include <linux/irq_work.h>
#include <linux/leds.h>
#include <linux/leds-qti-flash.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/spmi.h>
#include <linux/thermal.h>
#include <linux/unaligned.h>

enum { HAP_IRQ, NFC_IRQ, NFC_VEN, NFC_FIRM, NFC_CLK, BCL_IRQ, PWR_IRQ = 9, RESIN_IRQ, TEMP_IRQ, RTC_IRQ, ADC_IRQ, NR_LINES = 16 };

static DEFINE_RAW_SPINLOCK(lock);	/* everything below */
static unsigned long level, enabled, latched, high_level, falling, rising;
static struct gpio_chip gc;
static struct irq_work gpio_work;

static void gpio_kick(void)
{
	if ((latched | (level & high_level)) & enabled)
		irq_work_queue(&gpio_work);
}

static void line_set(unsigned int n, bool v)
{
	if (test_bit(n, &level) != v && test_bit(n, v ? &rising : &falling))
		latched |= BIT(n);
	__assign_bit(n, &level, v);
	gpio_kick();
}

static void gpio_fire(struct irq_work *w)
{
	unsigned long flags, p;
	int n;

	raw_spin_lock_irqsave(&lock, flags);
	p = (latched | (level & high_level)) & enabled;
	latched &= ~p;
	raw_spin_unlock_irqrestore(&lock, flags);
	for_each_set_bit(n, &p, NR_LINES)
		generic_handle_domain_irq(gc.irq.domain, n);
}

static void gpio_mask(struct irq_data *d)
{
	unsigned long flags;

	raw_spin_lock_irqsave(&lock, flags);
	__clear_bit(irqd_to_hwirq(d), &enabled);
	raw_spin_unlock_irqrestore(&lock, flags);
	gpiochip_disable_irq(&gc, irqd_to_hwirq(d));
}

static void gpio_unmask(struct irq_data *d)
{
	unsigned long flags;

	gpiochip_enable_irq(&gc, irqd_to_hwirq(d));
	raw_spin_lock_irqsave(&lock, flags);
	__set_bit(irqd_to_hwirq(d), &enabled);
	gpio_kick();
	raw_spin_unlock_irqrestore(&lock, flags);
}

static int gpio_type(struct irq_data *d, unsigned int type)
{
	unsigned long flags;

	raw_spin_lock_irqsave(&lock, flags);
	__assign_bit(irqd_to_hwirq(d), &high_level, type == IRQ_TYPE_LEVEL_HIGH);
	__assign_bit(irqd_to_hwirq(d), &falling, type & IRQ_TYPE_EDGE_FALLING);
	__assign_bit(irqd_to_hwirq(d), &rising, type & IRQ_TYPE_EDGE_RISING);
	raw_spin_unlock_irqrestore(&lock, flags);
	irq_set_handler_locked(d, type & IRQ_TYPE_LEVEL_MASK ? handle_level_irq : handle_edge_irq);
	return 0;
}

static void gpio_ack(struct irq_data *d) { }

static const struct irq_chip gpio_irqchip = {
	.name = "periph-gpio", .irq_mask = gpio_mask, .irq_unmask = gpio_unmask, .irq_ack = gpio_ack,
	.irq_set_type = gpio_type, .flags = IRQCHIP_IMMUTABLE | IRQCHIP_SKIP_SET_WAKE, GPIOCHIP_IRQ_RESOURCE_HELPERS,
};

/* NFC: a queue of packets; the interrupt line is high while one waits. */
static u8 nq[8][16];
static int nq_len[8], nq_head, nq_tail, nq_pos, nfc_writes, nfc_mute;

static void nfc_line(void) { line_set(NFC_IRQ, nq_head != nq_tail); }

static void nfc_put(const u8 *b, int n)
{
	memcpy(nq[nq_head], b, n);
	nq_len[nq_head] = n;
	nq_head = (nq_head + 1) % 8;
}

static int nfc_xfer(struct i2c_msg *m)
{
	static const u8 rst_rsp[] = { 0x40, 0, 1, 0 };
	static const u8 rst_ntf[] = { 0x60, 0, 10, 0, 1, 0x20, 0x04, 6, 1, 0xa3, 0x01, 0x10, 0x52 };
	u8 rsp[4];
	int n = 0;

	if (!test_bit(NFC_VEN, &level))
		return -ENXIO;
	if (m->flags & I2C_M_RD) {
		memset(m->buf, 0xff, m->len);
		if (nq_head == nq_tail)
			return 0;
		n = min_t(int, m->len, nq_len[nq_tail] - nq_pos);
		memcpy(m->buf, nq[nq_tail] + nq_pos, n);
		nq_pos += n;
		if (nq_pos == nq_len[nq_tail]) {
			nq_pos = 0;
			nq_tail = (nq_tail + 1) % 8;
		}
	} else {
		nfc_writes++;
		if (nfc_mute || m->len < 3)
			return 0;
		if (m->buf[0] == 0x20 && m->buf[1] == 0) {
			nfc_put(rst_rsp, sizeof(rst_rsp));
			nfc_put(rst_ntf, sizeof(rst_ntf));
		} else {
			rsp[0] = (m->buf[0] & 0x1f) | 0x40;
			rsp[1] = m->buf[1];
			rsp[2] = 1;
			rsp[3] = 0;
			nfc_put(rsp, 4);
		}
	}
	nfc_line();
	return 0;
}

static int gpio_get(struct gpio_chip *c, unsigned int n) { return test_bit(n, &level); }

static int gpio_set(struct gpio_chip *c, unsigned int n, int v)
{
	unsigned long flags;

	raw_spin_lock_irqsave(&lock, flags);
	line_set(n, v);
	if (n == NFC_VEN && !v) {
		nq_head = nq_tail = nq_pos = 0;
		nfc_line();
	}
	raw_spin_unlock_irqrestore(&lock, flags);
	return 0;
}

static int gpio_in(struct gpio_chip *c, unsigned int n) { return 0; }
static int gpio_out(struct gpio_chip *c, unsigned int n, int v) { return gpio_set(c, n, v); }

/* Haptic chip: registers, 64 KiB SRAM and a player. Streamed data drains at 24 bytes a millisecond. */
enum { SYSINT = 2, SYSINTM, PLAYCFG3 = 8, PLAYCFG4, WAVCFG1, WAVCFG9 = 0x12, RTPDATA = 0x32, GLBRD5 = 0x3f, RAMADDRH, RAMADDRL, RAMDATA };
static u8 hr[256], ram[65536];
static u16 raddr;
static int fifo, fifo_max;
static ktime_t t_go, t_end, t_fifo, t_low;	/* t_low: the chip asked for data and got none yet */
static u32 starts, stops, last_ms, rtp_bytes, rtp_sum, late;
static struct hrtimer hap_timer;
static u8 pmic[65536];
static u64 rtc_start;
static unsigned int alarms, adc_ms;
static ktime_t adc_end;
static void rtc_run(void);
static void adc_run(void);

static u8 hap_line(void)
{
	u8 i = hr[SYSINT] & ~hr[SYSINTM];

	line_set(HAP_IRQ, !i);
	return i;
}

static void hap_idle(void)
{
	if (hr[GLBRD5]) {
		last_ms = ktime_ms_delta(ktime_get(), t_go);
		stops++;
	}
	hr[GLBRD5] = 0;
	hr[PLAYCFG4] = 0;
	fifo = 0;
}

/* thresholds of the "almost empty" and "almost full" states */
static int fifo_low(void) { return (hr[0x2f] & 0xf0) << 4 | hr[0x30]; }
static int fifo_high(void) { return (hr[0x2f] & 0x0f) << 8 | hr[0x31]; }

static void hap_run(void)
{
	ktime_t now = ktime_get();
	int ms = ktime_ms_delta(now, t_fifo);

	if (hr[GLBRD5] == 8) {
		if (ms <= 0)
			return;
		t_fifo = now;
		fifo = max(0, fifo - ms * 24);
		if (fifo < fifo_low()) {
			hr[SYSINT] |= BIT(4);
			if (!t_low)
				t_low = ktime_sub_ms(now, (fifo_low() - fifo) / 24);
		}
		if (!fifo && ktime_ms_delta(now, t_go) > 60) {
			if (!rtp_bytes)		/* not even the first data came */
				late = 60;
			hap_idle();
		}
	} else if (hr[GLBRD5] && ktime_after(now, t_end)) {
		hap_idle();
	}
	hap_line();
}

static enum hrtimer_restart hap_tick(struct hrtimer *t)
{
	unsigned long flags;

	raw_spin_lock_irqsave(&lock, flags);
	hap_run();
	rtc_run();
	adc_run();
	raw_spin_unlock_irqrestore(&lock, flags);
	hrtimer_forward_now(t, ms_to_ktime(2));
	return HRTIMER_RESTART;
}

static void hap_write(u8 r, u8 v)
{
	static const u8 state[4] = { 7, 8, 6, 0 };

	switch (r) {
	case RAMDATA: ram[raddr++] = v; return;
	case RAMADDRH: raddr = (raddr & 0xff) | v << 8; break;
	case RAMADDRL: raddr = (raddr & 0xff00) | v; break;
	case RTPDATA:
		if (t_low)
			late = max_t(u32, late, ktime_ms_delta(ktime_get(), t_low));
		t_low = 0;
		fifo++;
		fifo_max = max(fifo_max, fifo);
		rtp_bytes++;
		rtp_sum += v;
		return;
	case 0: case GLBRD5: case 0x57: case 0x58: return;
	}
	hr[r] = v;
	if (r != PLAYCFG4)
		return;
	hap_idle();
	if (!(v & 1) || !state[hr[PLAYCFG3] & 3])
		return;
	hr[GLBRD5] = state[hr[PLAYCFG3] & 3];
	t_go = t_fifo = ktime_get();
	/* one wave lasts 20 ms; a wave that loops for ever ends with a stop */
	t_end = ktime_add_ms(t_go, (hr[WAVCFG9] >> 4) == 15 ? 100000 : 20);
	starts++;
}

static int hap_xfer(struct i2c_msg *m, int n)
{
	u8 r = m[0].buf[0];
	int i;

	hap_run();
	for (i = 1; i < m[0].len; i++) {
		hap_write(r, m[0].buf[i]);
		if (r != RAMDATA && r != RTPDATA)
			r++;
	}
	if (n == 2 && (m[1].flags & I2C_M_RD)) {
		for (i = 0; i < m[1].len; i++) {
			if (r == RAMDATA) {
				m[1].buf[i] = ram[raddr++];
				continue;
			}
			if (r == 1)	/* almost empty, almost full */
				hr[1] = fifo > fifo_high() ? BIT(3) : fifo < fifo_low() ? BIT(4) : 0;
			m[1].buf[i] = hr[r];
			if (r == SYSINT)
				hr[SYSINT] = 0;
			r++;
		}
	}
	hap_line();
	return 0;
}

static int bus_xfer(struct i2c_adapter *a, struct i2c_msg *m, int n)
{
	unsigned long flags;
	int i, rc = -ENXIO;

	usleep_range(20, 40);
	raw_spin_lock_irqsave(&lock, flags);
	if (m[0].addr == 0x5a)
		rc = hap_xfer(m, n);
	else if (m[0].addr == 0x28)
		for (i = 0, rc = 0; i < n && !rc; i++)
			rc = nfc_xfer(&m[i]);
	raw_spin_unlock_irqrestore(&lock, flags);
	return rc ?: n;
}

static u32 bus_func(struct i2c_adapter *a) { return I2C_FUNC_I2C; }
static const struct i2c_algorithm bus_algo = { .xfer = bus_xfer, .functionality = bus_func };
static struct i2c_adapter bus = { .owner = THIS_MODULE, .name = "periph-fake", .algo = &bus_algo };

/* The clock starts shortly before a carry into its second and third byte. */
static void rtc_run(void)
{
	u32 secs = 0x65fffd + div_s64(ktime_get_ns() - rtc_start, NSEC_PER_SEC);

	put_unaligned_le32(secs, pmic + 0x6148);
	if ((pmic[0x6246] & 0x80) && secs == get_unaligned_le32(pmic + 0x6240) && !test_bit(RTC_IRQ, &level)) {
		alarms++;
		line_set(RTC_IRQ, 1);
	}
}

/* The result register keeps the last value until the next conversion is done. */
static void adc_run(void)
{
	if (!adc_end || ktime_before(ktime_get(), adc_end))
		return;
	adc_end = 0;
	put_unaligned_le16(0x400 * (pmic[0x3140] & 7) + 0x40 * pmic[0x3144], pmic + 0x3150);
	pmic[0x3108] = 1;
	line_set(ADC_IRQ, 1);
	line_set(ADC_IRQ, 0);
}

static int pmic_read(struct spmi_controller *c, u8 op, u8 sid, u16 a, u8 *b, size_t n)
{
	guard(raw_spinlock_irqsave)(&lock);
	memcpy(b, pmic + a, n);
	return 0;
}

static int pmic_write(struct spmi_controller *c, u8 op, u8 sid, u16 a, const u8 *b, size_t n)
{
	guard(raw_spinlock_irqsave)(&lock);
	memcpy(pmic + a, b, n);
	/* the alarm line stays up until the driver writes 1 here */
	if (a == 0x6248) {
		if (*b & 1)
			line_set(RTC_IRQ, 0);
		pmic[a] = 0;
	}
	if (a == 0x3147 && (*b & 0x80)) {
		pmic[0x3108] = 2;
		adc_end = ktime_add_us(ktime_get(), adc_ms * 1000 + 300);
	}
	return 0;
}

static unsigned long cool;

static int cool_max(struct thermal_cooling_device *c, unsigned long *s) { *s = 4; return 0; }
static int cool_get(struct thermal_cooling_device *c, unsigned long *s) { *s = cool; return 0; }
static int cool_set(struct thermal_cooling_device *c, unsigned long s) { cool = s; return 0; }
static const struct thermal_cooling_device_ops cool_ops = { .get_max_state = cool_max, .get_cur_state = cool_get, .set_cur_state = cool_set };

static int periph_show(struct seq_file *s, void *v)
{
	u8 *f = pmic + 0xee00;

	raw_spin_lock_irq(&lock);
	seq_printf(s, "hap state=%d starts=%u stops=%u last_ms=%u seq=%d gain=%d rtp=%u sum=%u fifo_max=%d late=%u\n", hr[GLBRD5], starts,
		   stops, last_ms, hr[WAVCFG1], hr[7], rtp_bytes, rtp_sum, fifo_max, late);
	seq_printf(s, "nfc ven=%d firm=%d writes=%d queued=%d\n", test_bit(NFC_VEN, &level), test_bit(NFC_FIRM, &level),
		   nfc_writes, (nq_head - nq_tail + 8) % 8);
	seq_printf(s, "flash timer=%*ph target=%*ph module=%02x leds=%02x ires=%02x lmh=%02x\n", 4, f + 0x3e, 4, f + 0x42,
		   f[0x46], f[0x4e], f[0x49], f[0x65]);
	seq_printf(s, "cool=%lu alarms=%u alarm_on=%d tempctl=%02x\n", cool, alarms, pmic[0x6246] >> 7, pmic[0xa40]);
	raw_spin_unlock_irq(&lock);
	return 0;
}

static struct led_trigger *flash_switch;

static ssize_t periph_write(struct file *file, const char __user *u, size_t n, loff_t *pos)
{
	struct flash_led_param p = {};
	char b[32] = "";
	int v;

	if (n >= sizeof(b) || copy_from_user(b, u, n))
		return -EINVAL;
	if (sscanf(b, "flash %d %llu %llu", &v, &p.on_time_ms, &p.off_time_ms) >= 1) {
		if (v == 2)
			return qti_flash_led_set_param(flash_switch, p) ?: n;
		led_trigger_event(flash_switch, v);
		return n;
	}
	if (sscanf(b, "bcl %d", &v) == 1) {
		raw_spin_lock_irq(&lock);
		pmic[0x4708] = v;
		for (v = 0; v < 3; v++)
			line_set(BCL_IRQ + v, pmic[0x4708] & BIT(v));
		raw_spin_unlock_irq(&lock);
		return n;
	}
	if (sscanf(b, "adc %u", &adc_ms) == 1)
		return n;
	if (sscanf(b, "temp %d", &v) == 1) {
		raw_spin_lock_irq(&lock);
		pmic[0xa08] = v << 4;
		line_set(TEMP_IRQ, !test_bit(TEMP_IRQ, &level));
		raw_spin_unlock_irq(&lock);
		return n;
	}
	if (sscanf(b, "keys %d", &v) == 1) {
		raw_spin_lock_irq(&lock);
		pmic[0x1310] = v;
		line_set(PWR_IRQ, v & 0x80);
		line_set(RESIN_IRQ, v & 0x40);
		raw_spin_unlock_irq(&lock);
		return n;
	}
	raw_spin_lock_irq(&lock);
	if (sscanf(b, "nfc mute=%d", &nfc_mute) != 1)
		n = -EINVAL;
	starts = stops = rtp_bytes = rtp_sum = fifo_max = late = 0;
	t_low = 0;
	raw_spin_unlock_irq(&lock);
	return n;
}

static int periph_open(struct inode *i, struct file *f) { return single_open(f, periph_show, NULL); }
static const struct proc_ops periph_proc = { .proc_open = periph_open, .proc_read = seq_read, .proc_lseek = seq_lseek,
	.proc_release = single_release, .proc_write = periph_write };

static int periph_probe(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node, *n;
	struct gpio_irq_chip *g = &gc.irq;
	struct spmi_controller *c;
	int rc;

	n = of_get_child_by_name(np, "gpio");
	gc = (struct gpio_chip){ .label = "periph-gpio", .parent = &pdev->dev, .owner = THIS_MODULE, .fwnode = of_fwnode_handle(n),
		.base = -1, .ngpio = NR_LINES, .get = gpio_get, .set = gpio_set, .direction_input = gpio_in, .direction_output = gpio_out };
	gpio_irq_chip_set_chip(g, &gpio_irqchip);
	g->default_type = IRQ_TYPE_NONE;
	g->handler = handle_bad_irq;
	init_irq_work(&gpio_work, gpio_fire);
	level = BIT(HAP_IRQ) | BIT(RTC_IRQ);	/* an alarm came while the phone was off */
	rc = devm_gpiochip_add_data(&pdev->dev, &gc, NULL);
	if (rc)
		return rc;

	hr[0x57] = 0x92; hr[0x58] = 0x70; hr[0x61] = 0x80; hr[0x64] = 0x0f; hr[7] = 0x80; hr[SYSINTM] = 0xff; hr[0x27] = 0x08; hr[0x28] = 0xd2; /* 170 Hz */
	rtc_start = ktime_get_ns();
	pmic[0xa01] = 1; pmic[0xa04] = 9; pmic[0xa05] = 9;	/* generation 2.1 */
	hrtimer_setup(&hap_timer, hap_tick, CLOCK_MONOTONIC, HRTIMER_MODE_REL_HARD);
	hrtimer_start(&hap_timer, ms_to_ktime(2), HRTIMER_MODE_REL_HARD);
	proc_create("periph", 0600, NULL, &periph_proc);

	led_trigger_register_simple("switch0_trigger", &flash_switch);
	pmic[0x104] = 0x51; pmic[0x105] = 0x2f; pmic[0xee05] = 7; pmic[0x4701] = 4; pmic[0x1305] = 9;
	if (IS_ERR(devm_thermal_of_cooling_device_register(&pdev->dev, of_get_child_by_name(np, "cooler"), "periph", NULL, &cool_ops)))
		return -ENODEV;
	c = devm_spmi_controller_alloc(&pdev->dev, 0);
	if (IS_ERR(c))
		return PTR_ERR(c);
	c->dev.of_node = of_get_child_by_name(np, "spmi");
	c->read_cmd = pmic_read;
	c->write_cmd = pmic_write;
	rc = devm_spmi_controller_add(&pdev->dev, c);
	if (rc)
		return rc;

	bus.dev.parent = &pdev->dev;
	bus.dev.of_node = of_get_child_by_name(np, "i2c");
	return i2c_add_adapter(&bus);
}

static const struct of_device_id periph_match[] = { { .compatible = "test,periph" }, { } };
static struct platform_driver periph_driver = {
	.probe = periph_probe,
	.driver = { .name = "periph-fake", .of_match_table = periph_match, .suppress_bind_attrs = true },
};

static int __init periph_init(void) { return platform_driver_register(&periph_driver); }
module_init(periph_init);	/* never unloaded */

MODULE_DESCRIPTION("Fake NFC, haptic and flash LED hardware");
MODULE_LICENSE("GPL");
