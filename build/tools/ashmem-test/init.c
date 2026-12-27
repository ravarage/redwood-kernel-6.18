/* ashmem (drivers/staging/android) under load, in QEMU: apps pin and unpin parts of their areas while memory is taken back.
 * What the kernel calls "not purged" has to be there still, and a pinned page never goes away. Prints "AT END bad=<n>". */
#include "nolibc.h"
#include <ashmem.h>
#define PG 4096UL
#define N 256UL		/* pages of an area */
#define WORKERS 6
#define AREAS 4
#define MFD_ALLOW_SEALING_ 2
typedef unsigned long u;

enum { BAD, STOP, PINS, PURGED, LOST, SHARED, DROPS, ALL, WORDS };
static volatile u *n; static int k; static u rs;

static void say(const char *f, ...) { char b[400]; va_list a; int l; va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a); write(k, b, l); }
static void add(int i, u v) { __sync_fetch_and_add(&n[i], v); }
#define FAIL(...) do { if (__sync_fetch_and_add(&n[BAD], 1) < 20) say("AT BAD " __VA_ARGS__); } while (0)
#define OK(c, ...) do { if (!(c)) FAIL(__VA_ARGS__); } while (0)
static u rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static int put(const char *f, const char *s) { int d = open(f, O_WRONLY), r; if (d < 0) return -errno; r = write(d, s, strlen(s)) < 0 ? -errno : 0; close(d); return r; }
static int file(const char *f, char *b, int l) { int d = open(f, O_RDONLY), r, t = 0; if (d < 0) return -errno; while (t < l - 1 && (r = read(d, b + t, l - 1 - t)) > 0) t += r; b[t] = 0; close(d); return t; }
static int io(int fd, u c, u a) { int r = ioctl(fd, c, a); return r < 0 ? -errno : r; }

static int area(const char *name, u size)
{
	char b[ASHMEM_NAME_LEN] = { 0 }; int fd = open("/dev/ashmem", O_RDWR);

	strlcpy(b, name, sizeof b);
	if (fd < 0) FAIL("open: %d\n", errno);
	else if (io(fd, ASHMEM_SET_NAME, (u)b) || io(fd, ASHMEM_SET_SIZE, size)) FAIL("no name or size\n");
	return fd;
}

static int pin(int fd, u c, u s, u l) { struct ashmem_pin p = { s * PG, l * PG }; return io(fd, c, (u)&p); }

/* what an app relies on */
static void rules(void)
{
	static char b[60000]; char f[40], *p, *q; int fd = area("a name", 10 * PG), m, i; u id = 0;

	OK(io(fd, ASHMEM_GET_SIZE, 0) == 10 * PG, "size\n");
	OK(!io(fd, ASHMEM_GET_NAME, (u)b) && !strcmp(b, "a name"), "name: %s\n", b);
	OK(io(fd, ASHMEM_GET_PROT_MASK, 0) == (PROT_READ | PROT_WRITE | PROT_EXEC), "protection\n");
	OK(io(fd, ASHMEM_GET_FILE_ID, (u)&id) == -EINVAL, "an id before the first use\n");
	OK(pin(fd, ASHMEM_UNPIN, 0, 1) == -EINVAL, "unpin before the first use\n");
	OK(mmap(0, 11 * PG, PROT_READ, MAP_SHARED, fd, 0) == MAP_FAILED, "more than its size\n");
	p = mmap(0, 10 * PG, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); q = mmap(0, 10 * PG, PROT_READ, MAP_SHARED, fd, 0);
	if (p == MAP_FAILED || q == MAP_FAILED) { FAIL("mmap\n"); return; }
	for (i = 0; i < 10; i++) *(u *)(p + i * PG) = 77 + i;
	OK(*(u *)(q + 9 * PG) == 86, "two views differ\n");
	OK(!io(fd, ASHMEM_GET_FILE_ID, (u)&id) && id, "no id\n");
	file("/proc/self/maps", b, sizeof b); OK(strstr(b, "/dev/ashmem/a name"), "not in maps\n");
	snprintf(f, sizeof f, "/proc/self/fdinfo/%d", fd); file(f, b, sizeof b); OK(strstr(b, "name:\ta name") && strstr(b, "size\t40960"), "fdinfo: %s\n", b);
	OK(io(fd, ASHMEM_SET_SIZE, PG) == -EINVAL, "new size while in use\n");
	OK(lseek(fd, 3 * PG, SEEK_SET) == 3 * PG && read(fd, b, 8) == 8 && *(u *)b == 80, "read at a position\n");
	OK(read(fd, b, 8) == 8 && !*(u *)b && lseek(fd, 0, SEEK_END) == 10 * PG && !read(fd, b, 8), "read on, and at the end\n");
	OK(pin(fd, ASHMEM_GET_PIN_STATUS, 0, 0) == ASHMEM_IS_PINNED && !pin(fd, ASHMEM_UNPIN, 2, 3) && pin(fd, ASHMEM_GET_PIN_STATUS, 0, 0) == ASHMEM_IS_UNPINNED
	   && pin(fd, ASHMEM_GET_PIN_STATUS, 5, 5) == ASHMEM_IS_PINNED && pin(fd, ASHMEM_GET_PIN_STATUS, 0, 2) == ASHMEM_IS_PINNED, "pin status\n");
	OK(pin(fd, ASHMEM_PIN, 9, 2) == -EINVAL && pin(fd, ASHMEM_PIN, 1UL << 19, 0) == -EINVAL, "pin past the end\n");
	OK(io(fd, ASHMEM_PURGE_ALL_CACHES, 0) >= 3, "purge\n");
	OK(!*(u *)(p + 3 * PG) && *(u *)(p + 5 * PG) == 82 && *(u *)(p + PG) == 78, "what was purged\n");
	OK(pin(fd, ASHMEM_PIN, 5, 5) == ASHMEM_NOT_PURGED && pin(fd, ASHMEM_PIN, 0, 0) == ASHMEM_WAS_PURGED && pin(fd, ASHMEM_PIN, 0, 0) == ASHMEM_NOT_PURGED, "pin after a purge\n");
	/* read only for the ones who get it, as binder does it with memory of the system */
	OK(!io(fd, ASHMEM_SET_PROT_MASK, PROT_READ) && io(fd, ASHMEM_SET_PROT_MASK, PROT_READ | PROT_WRITE) == -EINVAL, "less protection\n");
	OK(mmap(0, PG, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) == MAP_FAILED, "written after all\n");
	q = mmap(0, PG, PROT_READ, MAP_SHARED, fd, 0); OK(q != MAP_FAILED && syscall(__NR_mprotect, q, PG, PROT_READ | PROT_WRITE) < 0, "written with mprotect\n");
	munmap(p, 10 * PG); close(fd);

	/* the same calls on a memfd, which newer libraries use in its place */
	m = syscall(__NR_memfd_create, "other", MFD_ALLOW_SEALING_); syscall(__NR_ftruncate, m, 5 * PG);
	OK(io(m, ASHMEM_GET_SIZE, 0) == 5 * PG && !io(m, ASHMEM_GET_NAME, (u)b) && !strcmp(b, "other") && pin(m, ASHMEM_PIN, 0, 0) == ASHMEM_NOT_PURGED, "memfd\n");
	OK(!io(m, ASHMEM_SET_PROT_MASK, PROT_READ) && !(io(m, ASHMEM_GET_PROT_MASK, 0) & PROT_WRITE), "memfd protection\n");
	OK(mmap(0, PG, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0) == MAP_FAILED, "memfd written after all\n");
	close(m);
}

static void worker(u id)
{
	static struct { int fd; char *p; unsigned g[N]; char un[N]; } a[AREAS]; char b[20];

	for (int i = 0; i < AREAS; i++) a[i].fd = -1;
	while (!n[STOP]) {
		int i = rnd() % AREAS, r; u s = rnd() % N, l = 1 + rnd() % (rnd() % 4 ? 16 : N), j; if (s + l > N) l = N - s;
#define P(j) ((u *)(a[i].p + (j) * PG))
#define V(j) (id << 48 | (u)i << 40 | (u)a[i].g[j] << 8 | (j))
#define SET(j) do { a[i].g[j]++; P(j)[0] = P(j)[511] = V(j); } while (0)
		if (a[i].fd < 0) {
			snprintf(b, sizeof b, "w%lu.%d", id, i); a[i].fd = area(b, N * PG); a[i].p = mmap(0, N * PG, PROT_READ | PROT_WRITE, MAP_SHARED, a[i].fd, 0);
			if (a[i].p == MAP_FAILED) { FAIL("mmap\n"); _exit(1); }
			memset(a[i].un, 0, N); for (j = 0; j < N; j++) SET(j);
		}
		switch (rnd() % 8) {
		case 0: case 1: case 2: r = pin(a[i].fd, ASHMEM_UNPIN, s, l); OK(!r, "unpin: %d\n", r); memset(a[i].un + s, 1, l); break;
		case 3: case 4: case 5: {
			u lost = 0, was = 0;
			for (j = s; j < s + l; j++) was |= a[i].un[j];
			r = pin(a[i].fd, ASHMEM_PIN, s, l); add(PINS, 1); memset(a[i].un + s, 0, l);
			for (j = s; j < s + l; j++) {
				if (P(j)[0] == V(j) && P(j)[511] == V(j)) continue;
				if (P(j)[0] || P(j)[511]) FAIL("worker %lu area %d page %lu has %lx, should have %lx\n", id, i, j, P(j)[0], V(j));
				lost++; SET(j);
			}
			if (r == ASHMEM_NOT_PURGED) OK(!lost, "%lu pages lost without a word\n", lost);
			else if (r == ASHMEM_WAS_PURGED) { add(PURGED, 1); add(LOST, lost); OK(was, "purged while pinned\n"); }
			else FAIL("pin: %d\n", r);
			break; }
		case 6: {
			int un = 0; for (j = s; j < s + l; j++) un |= a[i].un[j];
			r = pin(a[i].fd, ASHMEM_GET_PIN_STATUS, s, l); OK(r == (un ? ASHMEM_IS_UNPINNED : ASHMEM_IS_PINNED), "pin status is %d\n", r);
			for (j = 0; j < N; j++) if (!a[i].un[j] && P(j)[0] != V(j)) { FAIL("worker %lu area %d: pinned page %lu has %lx, should have %lx\n", id, i, j, P(j)[0], V(j)); break; }
			break; }
		default:
			if (rnd() % 8) { for (j = s; j < s + l; j++) if (!a[i].un[j]) SET(j); break; }
			if (rnd() % 2) {	/* another process gets the area and drops it last */
				int c = fork();
				if (!c) { for (j = 0; j < N; j++) if (!a[i].un[j] && P(j)[0] != V(j)) FAIL("the other process sees %lx, not %lx\n", P(j)[0], V(j)); add(SHARED, 1); _exit(0); }
				if (c > 0 && rnd() % 2) waitpid(c, 0, 0);
			}
			munmap(a[i].p, N * PG); close(a[i].fd); a[i].fd = -1;
			while (waitpid(-1, 0, WNOHANG) > 0) ;
		}
	}
	_exit(0);
}

/* takes memory back: through the shrinkers, through the call for all of it, and by using it up */
static void pressure(int how)
{
	int fd = area("p", PG);

	while (!n[STOP]) {
		if (how == 0) { put("/proc/sys/vm/drop_caches", "2"); add(DROPS, 1); msleep(rnd() % 4); }
		if (how == 1) { int r = io(fd, ASHMEM_PURGE_ALL_CACHES, 0); if (r < 0) FAIL("purge: %d\n", r); add(ALL, r); msleep(5 + rnd() % 50); }
		if (how == 2) { u l = 250UL << 20; char *p = mmap(0, l, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (p != MAP_FAILED) { for (u i = 0; i < l; i += PG) p[i] = 1; munmap(p, l); } msleep(50); }
	}
	_exit(0);
}

int main(void)
{
	char b[2000], *c; int i;

	mkdir("/proc", 0755); mount("p", "/proc", "proc", 0, 0); k = open("/dev/console", O_WRONLY);
	n = mmap(0, PG, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	file("/proc/misc", b, sizeof b);
	c = strstr(b, " ashmem\n"); if (!c) { say("AT END no ashmem\n"); goto off; }
	while (c > b && c[-1] >= '0' && c[-1] <= '9') c--;
	i = atoi(c); mknod("/dev/ashmem", S_IFCHR | 0600, 10 << 8 | (i & 255) | (i & ~255) << 12);	/* makedev() here knows 8 bits only */
	rules(); say("AT rules bad=%lu\n", n[BAD]);
	for (i = 0; i < WORKERS + 3; i++) if (!fork()) { rs = 88172645463325252UL * (i + 3); for (int j = 0; j < 9; j++) rnd(); if (i < WORKERS) worker(i + 1); else pressure(i - WORKERS); }
	sleep(SECS); n[STOP] = 1;
	while (waitpid(-1, &i, 0) > 0) if (i) FAIL("a process ended with %x\n", i);
	i = io(area("last", PG), ASHMEM_PURGE_ALL_CACHES, 0); OK(!i, "%d pages of nobody are left\n", i);
	say("AT pins %lu, purged %lu, pages lost %lu; seen by another %lu; shrinks %lu, purge calls took %lu\n", n[PINS], n[PURGED], n[LOST], n[SHARED], n[DROPS], n[ALL]);
	if (n[PURGED] < 100 || !n[LOST]) FAIL("too little happened\n");
	say("AT END bad=%lu\n", n[BAD]);
off:	msleep(200); reboot(RB_POWER_OFF); return 0;
}
