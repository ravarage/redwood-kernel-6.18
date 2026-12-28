/* zram with a backing disk under load, in QEMU: writeback, prefetch and recompression while processes use their swapped out memory.
 * This is what Android's memory daemon does to apps in the background. Every byte is checked. Prints "ZT END bad=<n>".
 * Runs twice: pages go to the disk as they are, then compressed. */
#include "nolibc.h"
#include <linux/loop.h>
#include <linux/zram_ioctl.h>
#define PG 4096UL
#define N 6144UL		/* pages of a worker: 24 MiB */
#define WORKERS 5
#define DISK (512UL << 20)
#define BACK (28UL << 20)	/* smaller than what the workers use, so that it gets full at times */
#define MADV_REMOVE_ 9
#define MADV_PAGEOUT_ 21
#define Z "/sys/block/zram0/"
#define HUGE64 "/sys/kernel/mm/transparent_hugepage/hugepages-64kB/"
typedef unsigned long u;

enum { BAD, STOP, PAGES, WB, WBYTES, PF, PBYTES, RECOMP, SYSWB, AGAIN, FULL, WORDS };
static volatile u *n; static int k; static u rs;

static void say(const char *f, ...) { char b[400]; va_list a; int l; va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a); write(k, b, l); }
static void add(int i, u v) { __sync_fetch_and_add(&n[i], v); }
#define FAIL(...) do { if (__sync_fetch_and_add(&n[BAD], 1) < 20) say("ZT BAD " __VA_ARGS__); } while (0)
static u rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static int put(const char *f, const char *s) { int d = open(f, O_WRONLY), r; if (d < 0) return -errno; r = write(d, s, strlen(s)) < 0 ? -errno : 0; close(d); return r; }
static void must(const char *f, const char *s) { int r = put(f, s); if (r) FAIL("%s to %s: %d\n", s, f, r); }
static int node(const char *sys, const char *name) { char b[16] = { 0 }, *c; int d = open(sys, O_RDONLY); if (d < 0) return -1; read(d, b, 15); close(d); c = strchr(b, ':'); return mknod(name, S_IFBLK | 0600, makedev(atoi(b), c ? atoi(c + 1) : 0)); }
static void numbers(const char *f, u *v, int c) { char b[256] = { 0 }, *p = b; int d = open(f, O_RDONLY); read(d, b, 255); close(d); while (c--) { while (*p == ' ') p++; *v++ = strtoul(p, &p, 10); } }

/* what a page must hold: a quarter cannot be compressed, some are one value all over, the rest is like text */
static void make(u *q, u id, u i, u g)
{
	u v = (id << 56) | (g << 24) | i;

	if (i % 4 == 1) { u x = v * 0x9e3779b97f4a7c15UL | 1; for (int j = 0; j < 512; j++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; q[j] = x; } q[0] = v; }
	else if (i % 16 == 2) for (int j = 0; j < 512; j++) q[j] = v;
	else for (int j = 0; j < 512; j++) q[j] = j % 8 ? v ^ (j / 8 * i % 97) : v + j;
}

static void check(char *p, u id, u i, u g, const char *who)
{
	static u w[512]; u *q = (u *)(p + i * PG);

	make(w, id, i, g);
	if (!memcmp(q, w, PG)) return;
	for (int j = 0; j < 512; j++) if (q[j] != w[j]) { FAIL("%s: worker %lu page %lu word %d is %lx, should be %lx\n", who, id, i, j, q[j], w[j]); return; }
}

static void worker(u id)
{
	/* the last two use shared memory in 64K folios, which is mapped a second time */
	static unsigned gen[N]; int shared = id > WORKERS - 2, c;
	char *p = mmap(0, N * PG, PROT_READ | PROT_WRITE, (shared ? MAP_SHARED : MAP_PRIVATE) | MAP_ANONYMOUS, -1, 0);
	char *p2 = shared ? (char *)syscall(__NR_mremap, p, 0, N * PG, 1) : p;	/* MREMAP_MAYMOVE */

	if ((u)p2 > -4096UL) { FAIL("mremap: %ld\n", (long)p2); p2 = p; }

	for (u i = 0; i < N; i++) make((u *)(p + i * PG), id, i, 0);
	while (!n[STOP]) {
		u s = rnd() % N, l = 1 + rnd() % 1024; if (s + l > N) l = N - s;

		switch (rnd() % 8) {
		case 0: case 1: for (u i = s; i < s + l; i++) make((u *)(p + i * PG), id, i, ++gen[i]); break;
		case 2: case 3: case 4: syscall(__NR_madvise, p + s * PG, l * PG, MADV_PAGEOUT_); break;
		case 5: { /* a slot that two processes share */
			c = fork();
			if (!c) { for (u i = s; i < s + l; i++) check(p, id, i, gen[i], "child"); _exit(0); }
			syscall(__NR_madvise, p + s * PG, l * PG, MADV_PAGEOUT_);
			if (!shared) for (u i = s; i < s + l; i += 3) make((u *)(p + i * PG), id, i, ++gen[i]);
			if (c > 0) waitpid(c, 0, 0); break; }
		case 6: /* frees the slots, maybe while they are being fetched, and new data goes into them */
			syscall(__NR_madvise, p + s * PG, l * PG, shared ? MADV_REMOVE_ : MADV_DONTNEED);
			for (u i = s; i < s + l; i++) make((u *)(p + i * PG), id, i, ++gen[i]);
			syscall(__NR_madvise, p + s * PG, l * PG, MADV_PAGEOUT_); break;
		default: for (u i = s; i < s + l; i++) check(i & 16 ? p2 : p, id, i, gen[i], "parent"); add(PAGES, l); }
	}
	for (u i = 0; i < N; i++) check(p, id, i, gen[i], "end");
	_exit(0);
}

static void daemon(int z, int *pid)
{
	while (!n[STOP]) {
		int fd = syscall(__NR_pidfd_open, pid[rnd() % WORKERS], 0), r;

		if (rnd() % 2) {
			struct zram_android_ioc_process_range_writeback w = { .pidfd = fd, .size = rnd() % 3 ? (rnd() % 2048) * PG : 0 };
			do { r = ioctl(z, ZRAM_ANDROID_IOC_PROCESS_RANGE_WRITEBACK, &w) < 0 ? errno : 0; w.start_addr = w.next_addr; if (!r) { add(WB, 1); add(WBYTES, w.written_bytes); } } while (!r && w.next_addr && w.size && rnd() % 4);
		} else {
			struct zram_android_ioc_process_prefetch f = { .pidfd = fd };
			r = ioctl(z, ZRAM_ANDROID_IOC_PROCESS_PREFETCH, &f) < 0 ? errno : 0; if (!r) { add(PF, 1); add(PBYTES, f.read_bytes); }
		}
		if (r == EAGAIN) add(AGAIN, 1); else if (r == ENOSPC) add(FULL, 1); else if (r && !n[STOP]) FAIL("ioctl: %d\n", r);
		close(fd); msleep(n[WB] && n[PBYTES] && !n[RECOMP] ? 200 : rnd() % 20);	/* only one can run: leaves time for the one below */
	}
	_exit(0);
}

static void sysfs(void)
{
	static const char *const what[] = { "type=idle", "type=huge", "type=huge_idle" };

	while (!n[STOP]) {
		int r; msleep(rnd() % 60);
		if (rnd() % 2) must(Z "idle", "all");
		if (n[RECOMP] && rnd() % 2) { r = put(Z "writeback", what[rnd() % 3]); if (!r) add(SYSWB, 1); } else { r = put(Z "recompress", what[rnd() % 3]); if (!r) add(RECOMP, 1); }
		if (r == -EAGAIN) add(AGAIN, 1); else if (r == -ENOSPC) add(FULL, 1); else if (r && r != -ENOMEM) FAIL("sysfs: %d\n", r);
		if (rnd() % 8 == 0) put(Z "compact", "1");
	}
	_exit(0);
}

static void run(int compressed)
{
	static u s[512]; unsigned *h = (unsigned *)((char *)s + 1024); int pid[WORKERS + 2], st, died = 0, z; u v[9], m[9]; char num[24];

	for (int i = 0; i < WORDS; i++) if (i != BAD) n[i] = 0;
	must(Z "backing_dev", "/loop0"); must(Z "compressed_writeback", compressed ? "1" : "0"); must(Z "recomp_algorithm", "algo=zstd priority=1");
	snprintf(num, 24, "%lu", DISK); must(Z "disksize", num);
	h[0] = 1; h[1] = DISK / PG - 1; memcpy((char *)s + 4086, "SWAPSPACE2", 10);
	z = open("/zram0", O_RDWR); if (write(z, s, PG) != PG) FAIL("mkswap: %d\n", errno); close(z);
	if (syscall(__NR_swapon, "/zram0", 0)) FAIL("swapon: %d\n", errno);
	z = open("/zram0", O_RDONLY); if (z < 0) FAIL("open: %d\n", errno);
	for (int i = 0; i < WORKERS + 2; i++) if (!(pid[i] = fork())) { rs = 0x9e3779b97f4a7c15UL * (i + 3 + compressed * 20); if (i < WORKERS) worker(i + 1); if (i == WORKERS) daemon(z, pid); sysfs(); }
	for (int i = 0; i < SECS; i++) sleep(1);
	n[STOP] = 1; while (waitpid(-1, &st, 0) > 0) if (st) died++;
	close(z); numbers(Z "bd_stat", v, 3); numbers(Z "mm_stat", m, 9);
	say("ZT compressed=%d: pages checked %lu, writeback %lu (%lu MB), prefetch %lu (%lu MB), sysfs writeback %lu, recompress %lu, busy %lu, full %lu\n", compressed, n[PAGES], n[WB], n[WBYTES] >> 20, n[PF], n[PBYTES] >> 20, n[SYSWB], n[RECOMP], n[AGAIN], n[FULL]);
	/* the workers are gone: nothing but the swap header may be left, on the disk neither */
	say("ZT left: %lu pages on the disk, %lu bytes stored, %lu huge pages; read %lu, written %lu\n", v[0], m[0], m[7], v[1], v[2]);
	if (v[0] > 10) FAIL("the disk was not given back\n");	/* a slot that was busy when it was freed stays until it is used again */
	/* m: stored, compressed, used, limit, most used, filled with one value, compacted, huge, huge ever */
	if (m[0] > 10 * PG || m[1] > m[0] || m[5] > 10 || m[7] > 10 || !m[8]) FAIL("the counters are wrong: %lu %lu %lu %lu %lu\n", m[0], m[1], m[5], m[7], m[8]);
	if (died) FAIL("%d processes died\n", died);
	if (syscall(__NR_swapoff, "/zram0")) FAIL("swapoff: %d\n", errno);
	must(Z "reset", "1"); if (!n[WB] || !n[PBYTES] || !n[RECOMP] || !n[PAGES]) FAIL("something was never done\n");
}

int main(void)
{
	int l, f; u v[2] = { 0 }; mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/r", 0755); mount("proc", "/proc", "proc", 0, 0); mount("sysfs", "/sys", "sysfs", 0, 0); mount("r", "/r", "ramfs", 0, 0);
	mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11)); k = open("/dev/kmsg", O_WRONLY); n = mmap(0, PG, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	node("/sys/block/zram0/dev", "/zram0"); node("/sys/block/loop0/dev", "/loop0"); f = open("/r/back", O_RDWR | O_CREAT, 0600); syscall(__NR_ftruncate, f, BACK);
	l = open("/loop0", O_RDWR); if (l < 0 || ioctl(l, LOOP_SET_FD, f)) FAIL("loop: %d\n", errno);
	must(HUGE64 "shmem_enabled", "always");
	run(0); run(1);
	numbers(HUGE64 "stats/shmem_alloc", v, 1); numbers(HUGE64 "stats/swpout", v + 1, 1);
	say("ZT shared 64K folios: %lu, swapped out as one: %lu\n", v[0], v[1]); if (!v[0]) FAIL("no shared 64K folios\n");
	say("ZT END bad=%lu\n", n[BAD]); sleep(1); reboot(LINUX_REBOOT_CMD_POWER_OFF); return 0;
}
