// SPDX-License-Identifier: GPL-2.0
/*
 * redwood: Ravarage boot screen on the bootloader's continuous-splash framebuffer
 * (simple-framebuffer node), with the RAM-test layout: logo, stage panel, five
 * animated progress marks and a detail line.
 *
 * Stages (all seen from the kernel):
 *   1 KERNEL STARTED   late_initcall_sync
 *   2 INIT STARTED     system_state == SYSTEM_RUNNING (first-stage /init)
 *   3 MOUNTING SYSTEM  pid 1 runs /system/bin/init (second stage)
 *   4 LOADING DRIVERS  vendor modules load (detail = module name)
 *   5 STARTING DISPLAY msm_drm is about to initialise -> last frame, stop.
 *
 * Safety: the display driver may hand the splash memory back to the page
 * allocator after its continuous-splash handoff. The module notifier runs for
 * msm_drm at MODULE_STATE_COMING, i.e. before its init code, and stops all
 * drawing under fb_lock and unmaps the buffer; nothing writes it afterwards.
 * A 90 s timeout stops drawing as well. Off with redwood_bootlogo.redwood_bootlogo=0.
 */
#include <linux/delay.h>
#include <linux/file.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/sched.h>
#include <linux/sched/task.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/mm.h>
#include <linux/utsname.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "rwbootlogo-render.h"
#pragma clang diagnostic pop

static bool redwood_bootlogo = true;
module_param(redwood_bootlogo, bool, 0444);
MODULE_PARM_DESC(redwood_bootlogo, "draw the Ravarage boot screen into the splash framebuffer");

#define RW_W		1080
#define RW_H		2400
#define RW_TIMEOUT_S	90

static const unsigned int rw_bg = 0x080d19, rw_teal = 0x4ce0c5, rw_white = 0xeaf3ff,
			  rw_grey = 0x7f95b0, rw_panel = 0x122238;

static DEFINE_MUTEX(fb_lock);
static unsigned int *fb;	/* NULL once stopped; only touched under fb_lock */
static int stage;		/* 1..5 */
static char detail[32];
static struct task_struct *rw_thread;

static int rw_unit(void) { return RW_W / 108; }
static int rw_panel_y(void) { return RW_H * 31 / 100 + 64 * rw_unit(); }

static void rw_opaque(int y0, int y1)
{
	for (int y = y0; y < y1 && y < RW_H; y++)
		for (int x = 0; x < RW_W; x++)
			fb[y * RW_W + x] |= 0xff000000;
}

/* Text helper: font has A-Z 0-9 . -; map lower case and '_' */
static void rw_text(const char *src, char *dst, size_t n)
{
	size_t i;

	for (i = 0; i + 1 < n && src[i]; i++) {
		char c = src[i];

		if (c >= 'a' && c <= 'z')
			c -= 32;
		else if (c == '_')
			c = '-';
		dst[i] = c;
	}
	dst[i] = 0;
}

static void rw_draw_full(void)
{
	int unit = rw_unit(), cx = RW_W / 2, top = RW_H * 31 / 100;

	boot_rect(fb, RW_W, RW_W, RW_H, 0, 0, RW_W, RW_H, rw_bg);
	boot_rect(fb, RW_W, RW_W, RW_H, cx - 12 * unit, top, 4 * unit, 28 * unit, rw_teal);
	boot_rect(fb, RW_W, RW_W, RW_H, cx - 8 * unit, top, 17 * unit, 4 * unit, rw_teal);
	boot_rect(fb, RW_W, RW_W, RW_H, cx + 9 * unit, top + 4 * unit, 4 * unit, 9 * unit, rw_teal);
	boot_rect(fb, RW_W, RW_W, RW_H, cx - 8 * unit, top + 13 * unit, 17 * unit, 4 * unit, rw_teal);
	for (int y = 0; y < 11 * unit; y++)
		boot_rect(fb, RW_W, RW_W, RW_H, cx + y - 2 * unit, top + 17 * unit + y,
			  5 * unit, 1, rw_teal);
	boot_text(fb, RW_W, RW_W, RW_H, "RAVARAGE", top + 37 * unit, unit + 3, rw_white);
	boot_text(fb, RW_W, RW_W, RW_H, "LINUX 6.18", top + 50 * unit, unit / 2, rw_grey);
	boot_text(fb, RW_W, RW_W, RW_H, "DAILY BOOT", RW_H * 83 / 100, unit / 2, rw_grey);
	rw_opaque(0, RW_H);
}

static const char *const rw_stage_name[] = {
	"", "KERNEL STARTED", "INIT STARTED", "MOUNTING SYSTEM",
	"LOADING DRIVERS", "STARTING DISPLAY",
};

/* Stage panel + detail line; caller holds fb_lock and fb != NULL */
static void rw_draw_stage(void)
{
	int unit = rw_unit(), panel = rw_panel_y();
	int dy = panel + 17 * unit;

	boot_rect(fb, RW_W, RW_W, RW_H, RW_W / 8, panel, RW_W * 3 / 4, 8 * unit, rw_panel);
	boot_text(fb, RW_W, RW_W, RW_H, rw_stage_name[stage], panel + 2 * unit, unit / 2, rw_white);
	boot_rect(fb, RW_W, RW_W, RW_H, 0, dy, RW_W, 5 * unit, rw_bg);
	if (detail[0])
		boot_text(fb, RW_W, RW_W, RW_H, detail, dy, unit / 2, rw_grey);
	rw_opaque(panel, dy + 5 * unit);
}

static void rw_draw_marks(long tick)
{
	int unit = rw_unit(), y = rw_panel_y() + 13 * unit;

	/* marks 0..stage-2 done, stage-1 is the active one */
	boot_progress(fb, RW_W, RW_W, RW_H, stage - 1, tick);
	rw_opaque(y, y + unit);
}

static void rw_set_stage(int s, const char *det)
{
	mutex_lock(&fb_lock);
	if (fb && (s != stage || det)) {
		if (s > stage)
			stage = s;
		if (det)
			rw_text(det, detail, sizeof(detail));
		rw_draw_stage();
	}
	mutex_unlock(&fb_lock);
}

/* Stop for good: last frame, unmap. Safe to call more than once. */
static void rw_stop(void)
{
	mutex_lock(&fb_lock);
	if (fb) {
		wmb();
		memunmap(fb);
		fb = NULL;
	}
	mutex_unlock(&fb_lock);
}

static bool rw_second_stage(void)
{
	struct task_struct *init;
	struct file *exe;
	char *buf, *p;
	bool ret = false;

	init = find_get_task_by_vpid(1);
	if (!init)
		return false;
	exe = get_task_exe_file(init);
	put_task_struct(init);
	if (!exe)
		return false;
	buf = kmalloc(PATH_MAX, GFP_KERNEL);
	if (buf) {
		p = file_path(exe, buf, PATH_MAX);
		if (!IS_ERR(p))
			ret = !strcmp(p, "/system/bin/init");
		kfree(buf);
	}
	fput(exe);
	return ret;
}

static int rw_module_notify(struct notifier_block *nb, unsigned long action, void *data)
{
	struct module *mod = data;

	if (action != MODULE_STATE_COMING)
		return NOTIFY_DONE;
	if (!strcmp(mod->name, "msm_drm")) {
		rw_set_stage(5, "DERPFEST NEXT");
		mutex_lock(&fb_lock);
		if (fb)
			rw_draw_marks(0);
		mutex_unlock(&fb_lock);
		rw_stop();
		return NOTIFY_DONE;
	}
	if (stage >= 3)
		rw_set_stage(4, mod->name);
	return NOTIFY_DONE;
}

static struct notifier_block rw_module_nb = {
	.notifier_call = rw_module_notify,
	.priority = INT_MAX,
};

static int rw_thread_fn(void *unused)
{
	unsigned long end = jiffies + RW_TIMEOUT_S * HZ;
	long tick = 0;

	while (!kthread_should_stop() && time_before(jiffies, end)) {
		if (stage < 2 && system_state == SYSTEM_RUNNING)
			rw_set_stage(2, "FIRST STAGE INIT");
		if (stage == 2 && rw_second_stage())
			rw_set_stage(3, "ANDROID INIT");
		mutex_lock(&fb_lock);
		if (!fb) {
			mutex_unlock(&fb_lock);
			break;
		}
		rw_draw_marks(tick++);
		mutex_unlock(&fb_lock);
		msleep(100);
	}
	rw_stop();
	unregister_module_notifier(&rw_module_nb);
	pr_info("redwood_bootlogo: stopped at stage %d\n", stage);
	return 0;
}

static int __init redwood_bootlogo_init(void)
{
	struct device_node *np;
	struct resource res;
	u32 width, height, stride;
	const char *format;
	size_t len;

	if (!redwood_bootlogo)
		return 0;

	/*
	 * Recovery-as-boot: ABL adds androidboot.force_normal_boot=1 only for a normal boot. In recovery msm_drm never
	 * loads, so the logo would be drawn over the recovery UI for the whole 90 s timeout.
	 */
	if (!strstr(saved_command_line, "androidboot.force_normal_boot=1")) {
		pr_info("redwood_bootlogo: recovery boot, not drawing\n");
		return 0;
	}

	np = of_find_compatible_node(NULL, NULL, "simple-framebuffer");
	if (!np)
		return 0;
	if (of_address_to_resource(np, 0, &res) ||
	    of_property_read_u32(np, "width", &width) ||
	    of_property_read_u32(np, "height", &height) ||
	    of_property_read_u32(np, "stride", &stride) ||
	    of_property_read_string(np, "format", &format)) {
		of_node_put(np);
		return 0;
	}
	of_node_put(np);

	if (strcmp(format, "a8r8g8b8") || width != RW_W || height != RW_H ||
	    stride != RW_W * 4) {
		pr_info("redwood_bootlogo: skip (%ux%u stride %u %s)\n",
			width, height, stride, format);
		return 0;
	}
	len = (size_t)stride * height;
	if (len > resource_size(&res))
		return 0;

	fb = memremap(res.start, len, MEMREMAP_WC);
	if (!fb) {
		pr_warn("redwood_bootlogo: memremap %pR failed\n", &res);
		return 0;
	}

	mutex_lock(&fb_lock);
	stage = 1;
	rw_text(init_utsname()->release, detail, sizeof(detail));
	rw_draw_full();
	rw_draw_stage();
	rw_draw_marks(0);
	mutex_unlock(&fb_lock);

	register_module_notifier(&rw_module_nb);
	rw_thread = kthread_run(rw_thread_fn, NULL, "rw_bootlogo");
	if (IS_ERR(rw_thread)) {
		unregister_module_notifier(&rw_module_nb);
		rw_stop();
	}
	pr_info("redwood_bootlogo: drawn at %pa\n", &res.start);
	return 0;
}
late_initcall_sync(redwood_bootlogo_init);
