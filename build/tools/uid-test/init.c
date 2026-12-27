/* What Android reads to say which app used the processor and the storage (drivers/misc/uid_sys_stats.c), in QEMU: apps
 * start and end processes and threads while the statistics are read and apps go to the background. Every byte an app wrote
 * has to be in its line. Then the cost of a read with many apps. Prints "UT END bad=<n>". */
#include "nolibc.h"
#define APPS 12
#define MANY 250	/* apps that only wait, 4 threads each */
#define FIRST 10000
typedef unsigned long u;

enum { BAD, STOP, READS, FLIPS, ENDS, WORDS };
static volatile u *n, *wrote; static int k; static u rs; static char big[60000] __attribute__((aligned(16)));

static void say(const char *f, ...) { char b[400]; va_list a; int l; va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a); write(k, b, l); }
static void add(volatile u *p, u v) { __sync_fetch_and_add(p, v); }
#define FAIL(...) do { if (__sync_fetch_and_add(&n[BAD], 1) < 20) say("UT BAD " __VA_ARGS__); } while (0)
static u rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static int put(const char *f, const char *s) { int d = open(f, O_WRONLY), r; if (d < 0) return -errno; r = write(d, s, strlen(s)) < 0 ? -errno : 0; close(d); return r; }
static int file(const char *f) { int d = open(f, O_RDONLY), r, t = 0; if (d < 0) return -errno; while ((r = read(d, big + t, sizeof big - 1 - t)) > 0) t += r; big[t] = 0; close(d); return t; }
static u now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000UL + t.tv_nsec / 1000; }
static void state(int app, int s) { char b[30]; snprintf(b, sizeof b, "%d %d", FIRST + app, s); if (put("/proc/uid_procstat/set", b)) FAIL("no state for %s\n", b); add(&n[FLIPS], 1); }

/* line of an app: its bytes written, in the foreground and in the background */
static long line(int app)
{
	char id[12]; char *p = big; u v[11]; int i;

	snprintf(id, sizeof id, "%d ", FIRST + app);
	while (p && strncmp(p, id, strlen(id))) { p = strchr(p, '\n'); if (p) p++; }
	if (!p) return -1;
	for (i = 0; i < 11; i++) { v[i] = strtoul(p, &p, 10); p++; }
	return v[2] + v[6];
}

/* a thread that makes one system call and ends; it has no stack */
static void thread(long nr, long a0, long a1, long a2, long a3)
{
	register long x8 asm("x8") = __NR_clone, x0 asm("x0") = 0x50f00 /* CLONE_THREAD and what it needs */, x1 asm("x1") = (long)big + sizeof big;
	register long x2 asm("x2") = 0, x3 asm("x3") = 0, x4 asm("x4") = 0;
	register long x9 asm("x9") = nr, x10 asm("x10") = a0, x11 asm("x11") = a1, x12 asm("x12") = a2, x13 asm("x13") = a3, x14 asm("x14") = __NR_exit;

	asm volatile("svc 0; cbnz x0, 1f; mov x8, x9; mov x0, x10; mov x1, x11; mov x2, x12; mov x3, x13; svc 0; mov x8, x14; mov x0, 0; svc 0; 1:"
		     : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3) : "r"(x4), "r"(x8), "r"(x9), "r"(x10), "r"(x11), "r"(x12), "r"(x13), "r"(x14) : "memory", "cc");
	if (x0 < 0) FAIL("no thread: %ld\n", x0);
}

static void app(int a)
{
	syscall(__NR_setuid, FIRST + a); if (getuid() != (uid_t)(FIRST + a)) _exit(1);
	while (!n[STOP]) {
		int c = fork();

		if (!c) {
			int fd = open("/dev/null", O_WRONLY), i, t = rnd() % 4; u b = 0, l;
			for (i = 0; i < t; i++) { l = 1 + (a * 1000 + i * 77) % 5000; b += l; thread(__NR_write, fd, (long)big, l, 0); }
			for (i = rnd() % 8; i >= 0; i--) { l = rnd() % 50000; b += l; write(fd, big, l); }
			msleep(2 + rnd() % 3); add(&wrote[a], b); add(&n[ENDS], 1); _exit(0);
		}
		rnd();
		if (rnd() % 3) waitpid(c, 0, 0);
		while (waitpid(-1, 0, WNOHANG) > 0) ;
	}
	while (waitpid(-1, 0, 0) > 0) ;
	_exit(0);
}

static u cost(const char *f, int *len) { u t = now(), i; for (i = 0; i < 20; i++) *len = file(f); return (now() - t) / 20; }

int main(void)
{
	int i, l, l2, pids[MANY]; u t, t2;

	mkdir("/proc", 0755); mount("p", "/proc", "proc", 0, 0); k = open("/dev/console", O_WRONLY); mknod("/dev/null", S_IFCHR | 0666, makedev(1, 3)); chmod("/dev/null", 0666);
	n = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0); wrote = n + WORDS;
	for (i = 0; i < APPS; i++) { state(i, 1); state(i, 0); }
	for (i = 0; i < APPS; i++) if (!fork()) { rs = 88172645463325252UL * (i + 3); app(i); }
	for (i = 0; i < 4; i++) if (!fork()) {
		rs = 1234567UL * (i + 9);
		while (!n[STOP]) {
			if (i == 0) state(rnd() % APPS, rnd() % 2);
			else if (i == 1) { char b[30]; int a = 500 + rnd() % 20; state(a, 1); snprintf(b, sizeof b, "%d-%d", FIRST + a, FIRST + a + 3); put("/proc/uid_cputime/remove_uid_range", b); }
			else { if (file(i == 2 ? "/proc/uid_io/stats" : "/proc/uid_cputime/show_uid_stat") < 100) FAIL("a short read\n"); add(&n[READS], 1); }
			if (rnd() % 4 == 0) msleep(1);
		}
		_exit(0);
	}
	sleep(SECS); n[STOP] = 1;
	while (waitpid(-1, 0, 0) > 0) ;
	msleep(100); file("/proc/uid_io/stats");
	for (i = 0; i < APPS; i++) { long d = line(i) - (long)wrote[i]; if (d) FAIL("app %d wrote %lu, its line is off by %ld\n", i, wrote[i], d); }
	say("UT %lu processes ended, %lu reads, %lu changes of state\n", n[ENDS], n[READS], n[FLIPS]);

	for (i = 0; i < MANY; i++) {
		state(1000 + i, 1);
		pids[i] = fork();
		if (!pids[i]) { syscall(__NR_setuid, FIRST + 1000 + i); for (l = 0; l < 3; l++) thread(__NR_ppoll, 0, 0, 0, 0); for (;;) sleep(100); }
	}
	sleep(1); t = cost("/proc/uid_io/stats", &l); t2 = cost("/proc/uid_cputime/show_uid_stat", &l2);
	say("UT with %d apps: uid_io/stats %lu us (%d bytes), show_uid_stat %lu us (%d bytes)\n", MANY, t, l, t2, l2);
	for (i = 0; i < MANY; i++) kill(pids[i], SIGKILL);
	while (waitpid(-1, 0, 0) > 0) ;
	say("UT END bad=%lu\n", n[BAD]);
	msleep(200); reboot(RB_POWER_OFF); return 0;
}
