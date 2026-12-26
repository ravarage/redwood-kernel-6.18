/* Check for QEMU: /dev/subsys_modem and /sys/bus/msm_subsys (qcom_msm_subsys.c) with a fake processor, as the vendor
 * services hold the modem. Prints "ST END bad=<n>". */
#include "nolibc.h"
#include <linux/stat.h>
#include <linux/time.h>
#define DEV "/sys/bus/msm_subsys/devices/subsys0/"
static int k, bad, starts, stops, running;
static char b[200];
static void say(const char *f, ...) { char c[300]; va_list a; int n; va_start(a, f); n = vsnprintf(c, sizeof(c), f, a); va_end(a); write(k, c, n); }
static void want(const char *w, long got, long should) { if (got != should) { bad++; say("ST BAD %s: %ld, should be %ld\n", w, got, should); } }
static int put(const char *p, const char *v) { int f = open(p, O_WRONLY), r; if (f < 0) return -errno; r = write(f, v, strlen(v)) < 0 ? -errno : 0; close(f); return r; }
static char *get(const char *p) { int f = open(p, O_RDONLY), n = f < 0 ? -1 : read(f, b, 199); if (n > 0 && b[n - 1] == '\n') n--; b[n > 0 ? n : 0] = 0; close(f); return b; }
static void look(void) { char *p = get("/proc/rproctest"); starts = atoi(p); p = strchr(p, ' ') + 1; stops = atoi(p); running = atoi(strchr(p, ' ') + 1); }
static void state(const char *w, const char *s, int run) { get(DEV "state"); if (strcmp(b, s)) { bad++; say("ST BAD %s: %s, should be %s\n", w, b, s); } look(); want(w, running, run); }
static int up(void) { int f = open("/dev/subsys_modem", O_RDONLY); return f < 0 ? -errno : f; }
static void tz(const char *c) { want(c, put("/proc/rproctest", c), 0); }

int main(void)
{
	int f, g, i, r, n, p[4], st; char *c;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); k = open("/dev/console", O_WRONLY);
	f = open("/rproc_fake.ko", O_RDONLY); r = syscall(__NR_finit_module, f, "", 0); close(f);
	f = open("/subsys.ko", O_RDONLY); r |= syscall(__NR_finit_module, f, "", 0); close(f);
	for (i = 0; i < 50 && !(c = strchr(get("/sys/class/subsys/subsys_modem/dev"), ':')); i++) msleep(100);
	if (r || !c) { say("ST module %d, node %s\nST END bad=-1\n", r, b); msleep(200); reboot(RB_POWER_OFF); }
	mknod("/dev/subsys_modem", S_IFCHR | 0600, makedev(atoi(b), atoi(c + 1)));

	want("name", strcmp(get(DEV "name"), "modem"), 0); want("restart level", strcmp(get(DEV "restart_level"), "RELATED"), 0);
	want("bad level", put(DEV "restart_level", "RELATEDX"), -EINVAL); want("level", put(DEV "restart_level", "system\n"), 0); want("restart level", strcmp(get(DEV "restart_level"), "SYSTEM"), 0); put(DEV "restart_level", "related");

	state("at the start", "OFFLINE", 0); f = up(); want("open", f >= 0, 1); state("open", "ONLINE", 1); g = up(); close(f); state("one of two closed", "ONLINE", 1); close(g); state("closed", "OFFLINE", 0);
	tz("fail 1"); want("start fails", up(), -EIO); state("start failed", "OFFLINE", 0); f = up(); state("second try", "ONLINE", 1);

	tz("crash"); msleep(500); state("after a crash", "ONLINE", 1); want("started again", starts, 3); close(f); state("closed", "OFFLINE", 0);
	f = up(); tz("fail 2"); tz("crash"); msleep(500); state("two failed restarts", "ONLINE", 1); close(f); state("closed", "OFFLINE", 0);

	/* the restart fails for good: a service that starts again has to get a working modem */
	f = up(); g = up(); tz("fail 3"); tz("crash"); msleep(500); state("restart failed", "OFFLINE", 0); close(f); close(g);
	f = up(); want("open after a failed restart", f >= 0, 1); state("open after a failed restart", "ONLINE", 1); close(f); state("closed after it", "OFFLINE", 0);
	f = up(); tz("fail 3"); tz("crash"); msleep(500); state("restart failed again", "OFFLINE", 0); tz("fail 1"); want("still broken", up(), -EIO); g = up(); state("open beside an old holder", "ONLINE", 1);
	close(f); state("the old holder leaves", "ONLINE", 1); close(g); state("both left", "OFFLINE", 0);

	/* a holder dies while the restart has the lock */
	f = up(); tz("slow 1000");
	if (!(p[0] = fork())) {
		struct itimerval t = { { 0, 0 }, { 0, 300000 } };

		close(f); g = up(); tz("crash"); msleep(200); syscall(__NR_setitimer, 0, &t, 0); close(g); _exit(0);
	}
	waitpid(p[0], &st, 0); msleep(1500); tz("slow 0"); state("holder died", "ONLINE", 1); close(f); state("no holder is left", "OFFLINE", 0);

	/* four holders and crashes at any time */
	look(); n = starts;
	for (i = 0; i < 4; i++) if (!(p[i] = fork())) { for (r = 0; r < 150; r++) { if ((f = up()) >= 0) { if (r % 3 == i % 3) msleep(r % 7); close(f); } } _exit(0); }
	for (i = 0; i < 60; i++) { if (i % 5 == 4) tz("fail 3"); put("/proc/rproctest", "crash"); msleep(20); }
	for (i = 0; i < 4; i++) waitpid(p[i], &st, 0);
	tz("fail 0"); msleep(500); look(); say("ST %d starts under load\n", starts - n);
	state("nobody is left", "OFFLINE", 0); f = up(); state("works after the load", "ONLINE", 1); close(f); state("the end", "OFFLINE", 0); look(); want("starts and stops", starts, stops);
	say("ST END bad=%d\n", bad); msleep(200); reboot(RB_POWER_OFF); return 0;
}
