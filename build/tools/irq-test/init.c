/* Check for QEMU: edge interrupts around disable_irq(), enable_irq() and suspend (kernel/irq/resend.c and pm.c).
 * Prints "ST END bad=<events lost>", -1 if the test did not run. */
#include "nolibc.h"
static char b[300];
static int k;
static void say(const char *f, ...) { char c[400]; va_list a; int n; va_start(a, f); n = vsnprintf(c, sizeof(c), f, a); va_end(a); write(k, c, n); }
static int put(const char *p, const char *v) { int f = open(p, O_WRONLY), r; if (f < 0) return -errno; r = write(f, v, strlen(v)) < 0 ? -errno : 0; close(f); return r; }

int main(void)
{
	int f, n, i, lost = -1, slept = 0, woken = 0, alarms = 0;
	char *p, ms[12];

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); k = open("/dev/console", O_WRONLY);
	f = open("/irq_fake.ko", O_RDONLY); syscall(__NR_finit_module, f, "", 0);
	f = open("/proc/irqtest", O_RDONLY); n = read(f, b, 299); close(f);
	if (n > 0) say("ST %s", b);
	if (n > 0 && (p = strstr(b, "lost=")) && !strstr(b, "events=0 ")) lost = atoi(p + 5);

	/*
	 * Everything of a suspend but the sleep itself, with one event at some point of it. In the second half the event
	 * is one that wakes the system, and suspend has to notice it.
	 */
	put("/sys/power/pm_test", "platform"); put("/sys/module/suspend/parameters/pm_test_delay", "1");
	for (i = 0; i < 24 && lost >= 0; i++) {
		if (i == 12 && put("/proc/irqtest", "-1")) { lost++; say("ST no wake interrupt\n"); }
		snprintf(ms, 12, "%d", 5 + i % 12 * 110); put("/proc/irqtest", ms);
		if (!put("/sys/power/state", "freeze")) slept++;
		if (put("/proc/irqtest", "0")) { lost++; say("ST lost the event %s ms after the start of suspend\n", ms); }
		f = open("/sys/power/pm_wakeup_irq", O_RDONLY); if (read(f, b, 20) > 0) { woken++; if (i < 12) lost++; } close(f);
	}
	say("ST suspended %d times, wake interrupt seen %d times\n", slept, woken);

	/* real sleep: the alarm of the clock ends it, and an event from just before it is still there */
	put("/sys/power/pm_test", "none");
	for (i = 0; i < 5 && lost >= 0; i++) {
		snprintf(ms, 12, "%d", 1 + i * 8); put("/sys/class/rtc/rtc0/wakealarm", "0"); put("/sys/class/rtc/rtc0/wakealarm", "+3"); put("/proc/irqtest", ms);
		if (!put("/sys/power/state", "freeze")) alarms++;
		if (put("/proc/irqtest", "0")) { lost++; say("ST lost the event %s ms after the start of sleep\n", ms); }
	}
	say("ST slept %d times\n", alarms);
	if (woken < 8 || !alarms) lost = -1;
	say("ST END bad=%d\n", slept ? lost : -1);
	msleep(200); reboot(RB_POWER_OFF); return 0;
}
