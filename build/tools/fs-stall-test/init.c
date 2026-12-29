/* Many ways to save at once on a disk that is nearly full: the longest time of each. An operation over the limit is reported with the states of all tasks. */
#include "../fs-lib.h"
#include <signal.h>
#include <sys/statfs.h>
#include <sys/sysinfo.h>
enum { ATOMIC, ATOMIC2, ATOMIC3, SQL, PREFS, DIO, MAP, DSYNC, CLEAN, SYNC, FILL, NR };
static const char *const name[NR] = { "atomic", "atomic", "atomic", "sqlite", "prefs", "direct", "mmap", "dsync", "clean", "sync", "fill" };
static struct { volatile double since; double max, sum; long n, err; } *t;
static double now(void) { struct timespec s; clock_gettime(CLOCK_MONOTONIC, &s); return s.tv_sec + s.tv_nsec / 1e9; }

static int once(int k, int f, uint8_t *b, uint8_t *map)
{
	char p[60], q[60]; uint64_t pg = rnd(512); int a, r = 0;

	*(uint32_t *)b = rnd(~0u);
	switch (k) {
	case ATOMIC ... ATOMIC3:
		if (ioctl(f, _IO(0xf5, 1))) return fdatasync(f);
		for (int i = rnd(8); i >= 0; i--) (void)!pwrite(f, b, 4096, rnd(1000) * 4096ul);
		return ioctl(f, _IO(0xf5, rnd(8) ? 2 : 5));
	case SQL: r = pwrite(f, b, 8192, 0) < 0; r |= fdatasync(f); r |= pwrite(f, b, 4096, pg * 4096) < 0; return r | fdatasync(f);
	case PREFS:
		snprintf(p, 60, "/mnt/e/p%u.new", rnd(20)); snprintf(q, 60, "/mnt/e/p%u", rnd(20));
		if ((a = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) return -1;
		r = write(a, b, 1 + rnd(30000)) < 0; r |= fsync(a); close(a); return r | rename(p, q);
	case DIO: return pwrite(f, b, 4096 << rnd(5), pg * 4096) < 0;
	case MAP: if (fallocate(f, 0, pg * 4096, 4096) && errno != EOPNOTSUPP) return -1; map[pg * 4096 + 5]++; return msync(map + pg * 4096, 4096, MS_SYNC);
	case DSYNC: return pwrite(f, b, 1 + rnd(20000), pg * 4096 + rnd(4096)) < 0;
	case CLEAN: {
		struct fstrim_range tr = { .len = ~0ull }; uint32_t s = rnd(2);

		usleep(rnd(20000));
		return rnd(5) ? ioctl(f, _IOW(0xf5, 6, uint32_t), &s) : ioctl(f, FITRIM, &tr);
	}
	case SYNC: usleep(rnd(300000)); return rnd(2) ? syncfs(f) : (sync(), 0);
	case FILL: {
		struct statfs s;

		statfs("/mnt", &s); snprintf(p, 60, "/mnt/e/big%u", rnd(40));
		if (s.f_bavail * 100 < s.f_blocks * 4 || !rnd(8)) return unlink(p);
		if ((a = open(p, O_WRONLY | O_CREAT, 0644)) < 0) return -1;
		r = pwrite(a, b, 65536, rnd(16) * 65536ul) < 0; close(a); return r;
	}
	}
	return 0;
}

int main(void)
{
	static uint8_t b[65536 * 2] __attribute__((aligned(4096))); int fd, pid[NR], bad = 0; long ops = 0; char p[60];

	start(); fd = open("/disk", O_RDWR); int o = open("/tmp/disk", O_RDWR | O_CREAT, 0644); ssize_t r;
	while ((r = read(fd, b, sizeof(b))) > 0) (void)!write(o, b, r);
	loop(o); if (mount("/dev/loop0", "/mnt", fs, 0, opts)) { say("ST END bad=1 ops=0 errno %d\n", errno); stop(); }
	mkdir("/mnt/e", 0755); if (arg("enc", 0) && give_key("/mnt/e")) say("ST BAD no key, errno %d\n", errno);
	t = mem(NR * sizeof(*t)); double limit = arg("limit", 25), end = now() + arg("secs", 60);
	for (int k = 0; k < NR; k++) if (!(pid[k] = fork())) {
		seed(arg("seed", 1) * 100 + k); uint8_t *map = 0; snprintf(p, 60, "/mnt/e/f%d", k);
		int f = k == CLEAN || k == SYNC ? open("/mnt", O_RDONLY) : k == FILL ? 0 : open(p, O_RDWR | O_CREAT | (k == DIO ? O_DIRECT : k == DSYNC ? O_DSYNC : 0), 0644);
		if (k <= DSYNC) for (int i = 0; i < 32; i++) { t[k].since = now(); (void)!pwrite(f, b, 65536, i * 65536ul); }
		if (k == MAP) map = mmap(0, 2 << 20, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
		for (;;) { double s = now(), d; t[k].since = s; if (once(k, f, b, map)) t[k].err++; d = now() - s; t[k].sum += d; if (d > t[k].max) t[k].max = d; t[k].n++; }
	}
	put("/proc/sys/kernel/sysrq", "1");
	if (arg("hog", 0) && !fork()) {	/* leaves about HOG MB to all the others, the page cache included */
		while ((fd = fork())) waitpid(fd, 0, 0);	/* again when it was killed for its memory */
		put("/proc/self/oom_score_adj", "1000");
		for (;;) {
			struct sysinfo i; sysinfo(&i);
			if (i.freeram * i.mem_unit >> 20 < arg("hog", 0)) { usleep(20000); continue; }
			uint8_t *m = mmap(0, 4 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
			if (m != MAP_FAILED) memset(m, 1, 4 << 20);
		}
	}
	while (now() < end && !bad) {
		usleep(500000);
		for (int k = 0; k < NR; k++) if (t[k].since && now() - t[k].since > limit) { say("ST BAD %s has not come back for %.0f s\n", name[k], now() - t[k].since); bad++; }
	}
	if (bad) { put("/proc/sysrq-trigger", "w"); sleep(3); }
	int stuck = bad;
	for (int k = 0; k < NR; k++) { say("ST note %-7s %7ld times, %6ld failed, longest %.2f s, average %.0f ms\n", name[k], t[k].n, t[k].err, t[k].max, t[k].n ? t[k].sum / t[k].n * 1e3 : 0); ops += t[k].n; kill(pid[k], 9);
		if (k < CLEAN && t[k].err * 2 >= t[k].n) { say("ST BAD %s mostly failed: nothing tested\n", name[k]); bad++; } }
	struct sysinfo i; sysinfo(&i); say("ST note free memory %lu MB\n", i.freeram * i.mem_unit >> 20);
	say("ST END bad=%d ops=%ld\n", bad, ops); if (stuck) reboot(RB_POWER_OFF);
	stop(); return 0;
}
