/* Check for QEMU: functions called on other CPUs (kernel/smp.c) while two of the CPUs go off and on, and how long an urgent
 * task is held up by one that waits for such a call. Prints "ST END bad=<errors>". */
#include "nolibc.h"
static char b[300];
static int k;
static void say(const char *f, ...) { char c[400]; va_list a; int n; va_start(a, f); n = vsnprintf(c, sizeof(c), f, a); va_end(a); write(k, c, n); }
static int put(const char *p, const char *v) { int f = open(p, O_WRONLY), r; if (f < 0) return -errno; r = write(f, v, strlen(v)) < 0 ? -errno : 0; close(f); return r; }
static char *get(const char *p) { int f = open(p, O_RDONLY), n = f < 0 ? 0 : read(f, b, 299); if (f >= 0) close(f); b[n > 0 ? n : 0] = 0; return b; }
static long val(const char *n) { char *p = strstr(b, n); return p ? atoi(p + strlen(n)) : -1; }

int main(void)
{
	int f, p, st, n = 0, bad = 0;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); k = open("/dev/console", O_WRONLY);
	f = open("/smp_fake.ko", O_RDONLY); if (syscall(__NR_finit_module, f, "", 0)) { say("ST BAD no module %d\n", errno); bad++; }

	get("/proc/smpdelay"); say("ST held up: %s", b);
	if (val("single=") < 0 || val("many=") < 0) bad++;
	say("ST FIX urgent task runs during a call %d\n", val("single=") <= 100 && val("many=") <= 100);

	while ((p = fork()) < 0) usleep(1000);
	if (!p) { get("/proc/smptest"); say("ST %s", b); _exit(!(val("calls=") > 1000 && val("async=") > 0 && val("to-no-cpu=") > 0 && !val("late=") && !val("missing=") && !val("wrong=") && !val("failed="))); }
	while (waitpid(p, &st, WNOHANG) != p) {
		if (!put("/sys/devices/system/cpu/cpu2/online", n & 1 ? "1" : "0")) n++;
		put("/sys/devices/system/cpu/cpu3/online", n & 2 ? "1" : "0");
	}
	say("ST CPU 2 went off or on %d times\n", n); if (st || n < 4) bad++;
	say("ST END bad=%d\n", bad); sleep(1); reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return 0;
}
