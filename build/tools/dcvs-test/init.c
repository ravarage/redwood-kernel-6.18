/* Check for QEMU: memory speed voting (redwood_dcvs). QEMU's cycle counter always runs at 1000 MHz, so the memlat table
 * must give 614400 kHz. That counter also runs in an idle cpu, unlike on real hardware, so a short 1152000 can happen.
 * A cpu that comes back online with its counters at zero must not ask for the top speed (1536000).
 * Prints "DT FIX hotplug <0|1>" and "DT END bad=<n> fixes=<n>/1". */
#include "nolibc.h"
#define B "/sys/devices/system/cpu/bus_dcvs/"
static int k, nbad;
static void say(const char *f, ...) { char b[300]; va_list a; int n; va_start(a, f); n = vsnprintf(b, sizeof(b), f, a); va_end(a); write(k, b, n); }
static long get(const char *p) { char b[64] = ""; int f = open(p, O_RDONLY), n; if (f < 0) return -1; n = read(f, b, 63); close(f); return n > 0 ? atol(b) : -2; }
static int put(const char *p, const char *v) { int f = open(p, O_WRONLY), n; if (f < 0) return -1; n = write(f, v, strlen(v)); close(f); return n; }
static void want(const char *w, long is, long should) { if (is != should) { nbad++; say("DT BAD %s is %ld, should be %ld\n", w, is, should); } }
/* one sample of a busy host can be too high: give a steady value a second */
static void soon(const char *w, const char *f, long should) { for (int i = 0; i < 20 && get(f) != should; i++) msleep(50); want(w, get(f), should); }
static long peak(int ms) { long m = 0; while (ms--) { long v = get(B "L3/cur_freq"); if (v > m) m = v; msleep(1); } return m; }

int main(void)
{
	int fixed = 1;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("proc", "/proc", "proc", 0, 0); mount("sysfs", "/sys", "sysfs", 0, 0);
	k = open("/dev/kmsg", O_WRONLY); if (k < 0) k = 1;
	for (int i = 0; i < 2; i++) if (!fork()) for (volatile long x = 0;; x++);
	sleep(2);
	want("min", get(B "L3/hw_min_freq"), 307200); want("max", get(B "L3/hw_max_freq"), 1536000);
	soon("speed", B "L3/cur_freq", 614400);
	soon("monitor", B "L3/soc:memlat:l3:all/cur_freq", 614400);
	soon("group", B "L3/memlat/sampling_cur_freq", 614400);
	want("sample_ms", get(B "memlat_settings/sample_ms"), 20);

	put(B "memlat_settings/sample_ms", "1"); want("sample_ms low", get(B "memlat_settings/sample_ms"), 4);
	put(B "memlat_settings/sample_ms", "20");
	put(B "L3/soc:memlat:l3:all/min_freq", "1152000"); msleep(300); soon("raised minimum", B "L3/cur_freq", 1152000);
	put(B "L3/soc:memlat:l3:all/max_freq", "307200"); want("max below min", get(B "L3/soc:memlat:l3:all/max_freq"), 1152000);
	put(B "L3/soc:memlat:l3:all/min_freq", "1"); put(B "L3/soc:memlat:l3:all/max_freq", "9999999");
	msleep(300); soon("back", B "L3/cur_freq", 614400);
	put(B "L3/memlat/adaptive_low_freq", "1000000"); msleep(300); soon("adaptive", B "L3/cur_freq", 1152000);
	soon("adaptive cur", B "L3/memlat/adaptive_cur_freq", 1000000);
	put(B "L3/memlat/adaptive_low_freq", "0"); msleep(300);
	put(B "L3/boost_freq", "1536000"); soon("boost", B "L3/cur_freq", 1536000);
	put(B "L3/boost_freq", "0"); soon("no boost", B "L3/cur_freq", 614400);

	for (int i = 0; i < 5; i++) {
		put("/sys/devices/system/cpu/cpu3/online", "0"); msleep(300);
		if (put("/sys/devices/system/cpu/cpu3/online", "1") < 0) want("hotplug", 0, 1);
		if (peak(200) >= 1536000) fixed = 0;
	}
	msleep(200); soon("after hotplug", B "L3/cur_freq", 614400);
	put("/sys/devices/system/cpu/pmu_lib/enable_counters", "DEADBEEF"); msleep(100);
	want("counters off", get("/sys/devices/system/cpu/pmu_lib/enable_counters"), 0);
	put("/sys/devices/system/cpu/pmu_lib/enable_counters", "BEEFDEAD"); msleep(500);
	want("counters on", get("/sys/devices/system/cpu/pmu_lib/enable_counters"), 1);
	soon("counting again", B "L3/cur_freq", 614400);
	say("DT FIX hotplug %d\n", fixed); say("DT END bad=%d fixes=%d/1\n", nbad, fixed);
	sleep(1); reboot(LINUX_REBOOT_CMD_POWER_OFF); return 0;
}
