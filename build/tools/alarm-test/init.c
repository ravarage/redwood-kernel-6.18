/* Checks for QEMU: alarms that wake the phone from sleep (timerfd and clock_nanosleep on CLOCK_*_ALARM).
 * The kernel really sleeps (suspend to idle) and the PL031 clock wakes it.
 * "AT FIX <name> 1" is a fix that shows from user space, 0 is the old behaviour.
 * Prints "AT END bad=<n> fixes=<n>/2". */
#include "nolibc.h"
#include <linux/timerfd.h>
#define CLOCK_REALTIME_ALARM 8
#define CLOCK_BOOTTIME_ALARM 9
#define ALARM_NS 1000000L
typedef long long ll;
static int errors, fixes;
static void bad(const char *w, long a, long b) { errors++; printf("AT BAD %s %ld %ld\n", w, a, b); }
static void fix(const char *w, int ok) { fixes += ok; printf("AT FIX %s %d\n", w, ok); }

static ll now(int clock)
{
	struct timespec t;

	syscall(__NR_clock_gettime, clock, &t);
	return t.tv_sec * 1000000000LL + t.tv_nsec;
}

static void put(const char *f, const char *v)
{
	int fd = open(f, O_WRONLY);

	if (fd < 0 || write(fd, v, strlen(v)) < 0)
		bad(f, fd, errno);
	close(fd);
}

static long stat_of(const char *name)
{
	char p[96], b[32] = "";
	int fd;

	snprintf(p, sizeof(p), "/sys/power/suspend_stats/%s", name);
	fd = open(p, O_RDONLY);
	if (fd < 0 || read(fd, b, sizeof(b) - 1) <= 0)
		bad(name, fd, errno);
	close(fd);
	return atol(b);
}

/* returns 0 after a sleep, or the error number of a refused one */
static int nap(void)
{
	int fd = open("/sys/power/state", O_WRONLY), r = write(fd, "freeze", 6) < 0 ? errno : 0;

	close(fd);
	return r;
}

static int arm(int clock, ll in_ns)
{
	struct itimerspec t = { .it_value = { in_ns / 1000000000, in_ns % 1000000000 } };
	int fd = syscall(__NR_timerfd_create, clock, 0);

	if (fd < 0 || syscall(__NR_timerfd_settime, fd, 0, &t, NULL))
		bad("timerfd", fd, errno);
	return fd;
}

/* waits for the alarm and checks when it came */
static void ring(const char *w, int fd, ll due, ll late_ms)
{
	ll n, late;

	if (read(fd, &n, 8) != 8 || n != 1)
		bad(w, -1, errno);
	late = (now(CLOCK_BOOTTIME) - due) / ALARM_NS;
	if (late < 0 || late > late_ms)
		bad(w, late, late_ms);
	close(fd);
}

/* an alarm further away than two seconds: the kernel sleeps, wakes and rings in time */
static void sleeps(const char *w, int clock, ll ns)
{
	ll b = now(CLOCK_BOOTTIME);
	long ok = stat_of("success");
	int fd = arm(clock, ns), r = nap();

	if (r || stat_of("success") != ok + 1)
		bad(w, r, stat_of("success") - ok);
	ring(w, fd, b + ns, 1500);
}

/* an alarm that is due at once: no sleep, and no device may have been touched for it */
static int refused(const char *w, int clock, ll ns)
{
	ll b = now(CLOCK_BOOTTIME), t;
	long dev = stat_of("failed_suspend"), ok = stat_of("success");
	int fd = arm(clock, ns), r = nap(), early;

	t = now(CLOCK_BOOTTIME) - b;
	early = stat_of("failed_suspend") == dev;
	if (r != EBUSY || stat_of("success") != ok)
		bad(w, r, stat_of("success") - ok);
	ring(w, fd, b + ns, 1500);
	printf("AT refused %s in %lld us, %s\n", w, t / 1000, early ? "at the start" : "after freezing everything");
	return early;
}

/* a task in clock_nanosleep() is woken by the freezer, its alarm still has to wake the kernel */
static void nanosleeper(int clock, ll ns)
{
	ll b = now(CLOCK_BOOTTIME), late;
	int st, r, pid = fork();

	if (!pid) {
		struct timespec t = { ns / 1000000000, ns % 1000000000 };

		_exit(syscall(__NR_clock_nanosleep, clock, 0, &t, NULL) ? 1 : 0);
	}
	msleep(100);
	r = nap();
	if (r)
		bad("sleep with a sleeping task", r, clock);
	if (waitpid(pid, &st, 0) != pid || st)
		bad("clock_nanosleep", st, clock);
	late = (now(CLOCK_BOOTTIME) - b - ns) / ALARM_NS;
	if (late < 0 || late > 1500)
		bad("clock_nanosleep late", late, clock);
}

/* something else wakes the kernel one or two seconds before an alarm: it has to stay awake for it */
static int before_alarm(void)
{
	ll b = now(CLOCK_BOOTTIME), t;
	int fd = arm(CLOCK_BOOTTIME_ALARM, 4000000000LL), f, r;
	char s[32] = "";

	put("/sys/class/rtc/rtc0/wakealarm", "+3");
	r = nap();
	t = now(CLOCK_BOOTTIME);
	if (r || t - b > 3500000000LL)
		bad("the early wake", r, (t - b) / ALARM_NS);
	/* reading the count waits while something keeps the kernel awake */
	f = open("/sys/power/wakeup_count", O_RDONLY);
	if (read(f, s, sizeof(s) - 1) <= 0)
		bad("wakeup_count", errno, 0);
	close(f);
	t = now(CLOCK_BOOTTIME) - t;
	ring("alarm after the wake", fd, b + 4000000000LL, 1500);
	printf("AT kept awake for %lld ms\n", t / ALARM_NS);
	return t > 500 * ALARM_NS;
}

/* a disarmed alarm has no time left */
static void disarmed(void)
{
	struct itimerspec z = { 0 }, cur;
	int fd = arm(CLOCK_BOOTTIME_ALARM, 100000000000LL);

	syscall(__NR_timerfd_settime, fd, 0, &z, NULL);
	syscall(__NR_timerfd_gettime, fd, &cur);
	if (cur.it_value.tv_sec || cur.it_value.tv_nsec)
		bad("disarmed", cur.it_value.tv_sec, 0);
	close(fd);
}

/* no alarm at all: another clock wakes the kernel, and an old nanosleep must not count any more */
static void no_alarm(void)
{
	long ok = stat_of("success");
	int r;

	put("/sys/class/rtc/rtc0/wakealarm", "+3");
	r = nap();
	if (r || stat_of("success") != ok + 1)
		bad("sleep without an alarm", r, 0);
}

int main(void)
{
	int early;

	mkdir("/proc", 0755);
	mkdir("/sys", 0755);
	mount("p", "/proc", "proc", 0, 0);
	mount("s", "/sys", "sysfs", 0, 0);
	msleep(300);

	disarmed();
	early = refused("0.3 s", CLOCK_BOOTTIME_ALARM, 300000000LL);
	early += refused("1.5 s", CLOCK_REALTIME_ALARM, 1500000000LL);
	fix("refused_before_freezing", early == 2);
	sleeps("boottime 4 s", CLOCK_BOOTTIME_ALARM, 4000000000LL);
	sleeps("realtime 5 s", CLOCK_REALTIME_ALARM, 5000000000LL);
	nanosleeper(CLOCK_BOOTTIME_ALARM, 4000000000LL);
	nanosleeper(CLOCK_REALTIME_ALARM, 4000000000LL);
	no_alarm();
	fix("awake_for_the_alarm", before_alarm());
	for (int i = 0; i < 3; i++)
		sleeps("again", i & 1 ? CLOCK_REALTIME_ALARM : CLOCK_BOOTTIME_ALARM, 3000000000LL + i * 700000000LL);
	no_alarm();
	printf("AT END bad=%d fixes=%d/2\n", errors, fixes);
	reboot(LINUX_REBOOT_CMD_POWER_OFF);
	for (;;)
		msleep(1000);
}
