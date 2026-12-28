// SPDX-License-Identifier: GPL-2.0
/*
 * dm-user (drivers/md/dm-user.c), through which snapuserd serves the system partitions during an update: daemons that
 * answer in pieces and out of order while others write and read back, answers with an error, a daemon that comes late,
 * dies with work left, or never reads. Prints "ST END bad=<n>".
 */
#include "nolibc.h"
#include <linux/dm-ioctl.h>
#include <linux/dm-user.h>
#include <linux/io_uring.h>

#define SIZE (8UL << 20)
#define DAEMONS 3
#define USERS 4
#define PART (SIZE / USERS)
#define MAXIO (128UL << 10)
static int log = 1, ctl, node, held = -1;
static unsigned int seed;
static char dev[60], *disk;
static volatile long *n;	/* shared: failures, requests, stop, fail requests of this sector */
enum { BAD, REQS, STOP, FAIL_AT, FLUSHES };
static union { struct dm_ioctl d; char raw[4096]; } u __attribute__((aligned(8)));

static void say(const char *f, ...)
{
	char b[300]; va_list a; int l;

	va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a); write(log, b, l);
}
#define FAIL(...) do { if (__sync_fetch_and_add(&n[BAD], 1) < 20) say(__VA_ARGS__); } while (0)
static unsigned int rnd(unsigned int m) { seed = seed * 1103515245 + 12345; return (seed >> 8) % m; }
static long pread(int f, void *b, long l, long o) { long r = syscall(__NR_pread64, f, b, l, o); return r < 0 ? -errno : r; }
static long pwrite(int f, void *b, long l, long o) { long r = syscall(__NR_pwrite64, f, b, l, o); return r < 0 ? -errno : r; }

static int dm(unsigned long cmd, const char *type, const char *table)
{
	struct dm_target_spec *t = (void *)(u.raw + sizeof(u.d));

	memset(&u, 0, sizeof(u)); u.d.version[0] = 4; u.d.data_size = sizeof(u); u.d.data_start = sizeof(u.d); strlcpy(u.d.name, "x", 8);
	if (table) { u.d.target_count = 1; t->length = SIZE / 512; strlcpy(t->target_type, type, 16); strlcpy((char *)(t + 1), table, 300); }
	return ioctl(ctl, cmd, &u) < 0 ? -errno : 0;
}
static dev_t number(const char *path)
{
	char b[30]; int f = open(path, O_RDONLY), l = f < 0 ? 0 : read(f, b, 29), i = 0;

	close(f); if (l <= 0) return 0;
	b[l] = 0; while (b[i] != ':') i++;
	l = atoi(b + i + 1);	/* the makedev() of nolibc has 8 bits for the minor number */
	return atoi(b) << 8 | (l & 255) | (l & ~255) << 12;
}
static void up(void)
{
	char t[100], p[100];

	sprintf(dev, "/dev/u%d", ++node); sprintf(t, "0 %lu c%d", SIZE / 512, node);
	if (dm(DM_DEV_CREATE, 0, 0) || dm(DM_TABLE_LOAD, "user", t) || dm(DM_DEV_SUSPEND, 0, 0)) FAIL("ST BAD device %d\n", errno);
	unlink("/dev/x"); mknod("/dev/x", S_IFBLK | 0600, u.d.dev);
	sprintf(p, "/sys/class/misc/dm-user!c%d/dev", node); mknod(dev, S_IFCHR | 0600, number(p));
}
static void down(void)
{
	int r = 0;

	for (int i = 0; i < 50 && (r = dm(DM_DEV_REMOVE, 0, 0)); i++) usleep(100000);
	if (r) FAIL("ST BAD remove %d\n", r);
}
/* all of it, in random pieces */
static int whole(int f, char *b, long l, int out)
{
	while (l) {
		long c = rnd(3) ? l : 1 + rnd(l), r = out ? write(f, b, c) : read(f, b, c);

		if (r <= 0) return r ? -errno : -EPIPE;
		b += r; l -= r;
	}
	return 0;
}
static void daemon(int id, int max)
{
	static char b[2][sizeof(struct dm_user_message) + 2 * MAXIO]; int f = open(dev, O_RDWR), r = 0, have = 0;

	seed = id * 7919 + node;
	if (f < 0) { FAIL("ST BAD daemon open %d\n", errno); _exit(1); }
	while (!n[STOP] && max--) {
		struct dm_user_message *m = (void *)b[have];

		if ((r = whole(f, b[have], sizeof(*m), 0))) break;
		__sync_fetch_and_add(&n[REQS], 1);
		if (m->len > 2 * MAXIO || m->sector * 512 + m->len > SIZE) { FAIL("ST BAD request %llu+%llu\n", m->sector, m->len); break; }
		if (m->type == DM_USER_REQ_MAP_WRITE) { if (!m->len && m->flags & DM_USER_REQ_MAP_FLAG_PREFLUSH) __sync_fetch_and_add(&n[FLUSHES], 1); if ((r = whole(f, disk + m->sector * 512, m->len, 0))) break; }
		else if (m->type == DM_USER_REQ_MAP_FLUSH) __sync_fetch_and_add(&n[FLUSHES], 1);
		else if (m->type != DM_USER_REQ_MAP_READ) FAIL("ST BAD type %llu\n", m->type);
		for (int j = have; j >= 0; j--) {	/* the later one first */
			long l; m = (void *)b[j]; l = m->type == DM_USER_REQ_MAP_READ ? m->len : 0;
			m->type = DM_USER_RESP_SUCCESS;
			if (n[FAIL_AT] == (long)m->sector) { m->type = DM_USER_RESP_ERROR; l = 0; }
			else if (l) memcpy(m->buf, disk + m->sector * 512, l);
			if ((r = whole(f, b[j], sizeof(*m) + l, 1))) FAIL("ST BAD answer %d\n", r);
		}
	}
	close(f); _exit(r == -ENOTBLK ? 0 : 3);
}
static void user(int id, int rounds)
{
	static char b[MAXIO] __attribute__((aligned(4096))), c[MAXIO] __attribute__((aligned(4096))), *want; long r; int f = open("/dev/x", O_RDWR | O_DIRECT);

	want = mmap(0, PART, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); seed = id + 1;
	for (int i = 0; i < rounds; i++) {
		long l = 512 * (1 + rnd(MAXIO / 512)), o = 512 * rnd((PART - l) / 512 + 1);

		if (rnd(2)) {
			for (long k = 0; k < l; k += 8) *(long *)(b + k) = ((long)i << 32) + o + k + id;
			if ((r = pwrite(f, b, l, id * PART + o)) != l) { FAIL("ST BAD write %ld\n", r); _exit(1); }
			memcpy(want + o, b, l); if (!rnd(8) && fsync(f)) FAIL("ST BAD fsync %d\n", errno);
		} else if ((r = pread(f, c, l, id * PART + o)) != l || memcmp(c, want + o, l)) { FAIL("ST BAD read %ld+%ld: %ld\n", o, l, r); _exit(1); }
	}
	_exit(0);
}
static int spawn(void (*fn)(int, int), int a, int b) { int p; while ((p = fork()) < 0) usleep(1000); if (!p) { close(held); fn(a, b); } return p; }
static void reader(int a, int b) { static char c[4096] __attribute__((aligned(4096))); int f = open("/dev/x", O_RDONLY | O_DIRECT); long r = pread(f, c, 4096, a); _exit(r == 4096 ? 0 : -r); }
/* what the child exits with, or -1 when it is stuck */
static int result(int p, int sec)
{
	int st;

	for (int i = 0; i < sec * 20; i++) { if (waitpid(p, &st, WNOHANG) == p) return st >> 8 & 255; usleep(50000); }
	return -1;
}
static void want(const char *what, int got, int should) { if (got != should) FAIL("ST BAD %s: %d, should be %d\n", what, got, should); else say("ST ok %s\n", what); }

static int uring_read(void)
{
	static char b[4096] __attribute__((aligned(4096))); struct io_uring_params p = {}; int f = open("/dev/x", O_RDONLY | O_DIRECT), r = syscall(__NR_io_uring_setup, 2, &p); char *q; struct io_uring_sqe *s;

	if (r < 0) return -errno;
	q = mmap(0, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, r, IORING_OFF_SQ_RING); s = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, r, IORING_OFF_SQES);
	if (q == MAP_FAILED || s == MAP_FAILED) return -errno;
	*s = (struct io_uring_sqe){ .opcode = IORING_OP_READ, .fd = f, .addr = (unsigned long)b, .len = 4096 };
	*(unsigned int *)(q + p.sq_off.array) = 0; __atomic_store_n((unsigned int *)(q + p.sq_off.tail), 1, __ATOMIC_RELEASE);
	if (syscall(__NR_io_uring_enter, r, 1, 1, IORING_ENTER_GETEVENTS, 0, 0) < 0) return -errno;
	close(f); f = ((struct io_uring_cqe *)(q + p.cq_off.cqes))->res; munmap(q, 65536); munmap(s, 4096); close(r);
	return f;
}
int main(void)
{
	int d[DAEMONS], w[USERS], p, f;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0);
	mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11)); log = open("/dev/kmsg", O_WRONLY);
	mknod("/dev/dmc", S_IFCHR | 0600, number("/sys/class/misc/device-mapper/dev")); ctl = open("/dev/dmc", O_RDWR);
	n = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0); n[FAIL_AT] = -1;
	disk = mmap(0, SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);

	up(); for (int i = 0; i < DAEMONS; i++) d[i] = spawn(daemon, i, 1 << 30);
	usleep(500000);
	for (int i = 0; i < USERS; i++) w[i] = spawn(user, i, ROUNDS);
	for (int i = 0; i < USERS; i++) want("writes and reads", result(w[i], 300), 0);
	say("ST requests %ld, flushes %ld\n", n[REQS], n[FLUSHES]);
	want("io_uring read", uring_read(), 4096);
	n[FAIL_AT] = 8; want("answer with an error", result(spawn(reader, 4096, 0), 10), EIO); n[FAIL_AT] = -1;
	want("after the error", result(spawn(reader, 4096, 0), 10), 0);
	down(); for (int i = 0; i < DAEMONS; i++) want("daemon ends with the device", result(d[i], 10), 0);

	up(); p = spawn(reader, 0, 0); sleep(1); d[0] = spawn(daemon, 0, 1 << 30);
	want("daemon comes late", result(p, 10), 0); down(); result(d[0], 10);

	up(); want("no daemon", result(spawn(reader, 0, 0), 20), EIO); down();

	up(); p = spawn(reader, 0, 0); sleep(1); f = open(dev, O_RDWR); sleep(6); close(f);
	want("daemon that never reads", result(p, 10), EIO); down();

	up(); held = open(dev, O_RDWR); p = spawn(reader, 0, 0); sleep(1); { char b[20]; read(held, b, 20); } close(held); held = -1;
	want("daemon that stops in the middle", result(p, 10), EIO); want("nobody after a daemon", result(spawn(reader, 0, 0), 3), EIO); down();

	say("ST END bad=%ld\n", n[BAD]); usleep(300000); reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return 0;
}
