/* Check for QEMU: /dev/ion (drivers/misc/redwood_ion.c) and the heaps below it, as the gralloc and the TrustZone
 * libraries of the ROM use them. Prints "ST END bad=<failed checks>". */
#include "nolibc.h"
#include <linux/dma-buf.h>
#include <linux/stat.h>
struct alloc { unsigned long long len; unsigned int mask, flags, fd, unused; };
struct query { unsigned int cnt, r0; unsigned long long heaps; unsigned int r1, r2; };
struct heap { char name[32]; unsigned int v[5]; };
#define ALLOC _IOWR('I', 0, struct alloc)
#define QUERY _IOWR('I', 8, struct query)
#define ABI _IOR('I', 9, unsigned int)
#define SYSTEM (1u << 25)
static int k, ion, bad, checks;
static char b[4096];
static void say(const char *f, ...) { char c[300]; va_list a; int n; va_start(a, f); n = vsnprintf(c, sizeof(c), f, a); va_end(a); write(k, c, n); }
static void want(const char *w, long got, long should) { checks++; if (got != should) { bad++; say("ST BAD %s: %ld, should be %ld\n", w, got, should); } }
/* free memory once the page pools and the buffers that wait to be freed are given back */
static long mem(const char *what)
{
	int f, n; char *p;

	for (n = 0; n < 3; n++) { f = open("/proc/sys/vm/drop_caches", O_WRONLY); write(f, "3", 1); close(f); msleep(300); }
	f = open("/proc/meminfo", O_RDONLY); n = read(f, b, 4095); close(f); b[n > 0 ? n : 0] = 0; p = strstr(b, what);
	if (!p)
		return -1;
	for (p += strlen(what); *p == ' ';) p++;
	return atol(p);
}

static int get(unsigned long long len, unsigned int mask, unsigned int flags)
{
	struct alloc a = { len, mask, flags, 0xffffffff, 0 };

	return ioctl(ion, ALLOC, &a) < 0 ? -errno : (int)a.fd;
}

/* the buffer is new: zero everywhere; then it keeps what is written, also through a second mapping */
static int use(int fd, long len, unsigned int seed)
{
	struct dma_buf_sync s = { DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW };
	unsigned int *p, *q; long i; int r = 0;

	p = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (p == MAP_FAILED) return 1;
	q = mmap(0, len, PROT_READ, MAP_SHARED, fd, 0); if (q == MAP_FAILED) return 2;
	if (ioctl(fd, DMA_BUF_IOCTL_SYNC, &s)) r = 3;
	for (i = 0; i < len / 4; i += 16) { if (p[i]) r = 4; p[i] = seed + i; }
	for (i = 0; i < len / 4; i += 16) if (q[i] != seed + i) r = 5;
	s.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW; if (ioctl(fd, DMA_BUF_IOCTL_SYNC, &s)) r = 6;
	munmap(p, len); munmap(q, len);
	return r;
}

static void one(const char *w, long len, unsigned int mask, unsigned int flags)
{
	int fd = get(len, mask, flags); long size = (len + 4095) & ~4095L;

	checks++; if (fd < 0) { bad++; say("ST BAD %s of %ld: %d\n", w, len, fd); return; }
	want("size", lseek(fd, 0, SEEK_END), size); want(w, use(fd, size, len), 0);
	want("closed on exec", syscall(__NR_fcntl, fd, 1 /* F_GETFD */, 0), 1); close(fd);
}

static void trouble(void)
{
	unsigned int v; int f, i, j, r, st; char *p;

	/* read-only arguments: the allocation works, the answer cannot be written, nothing may stay behind */
	p = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); ((struct alloc *)p)->len = 4 << 20; ((struct alloc *)p)->mask = SYSTEM;
	syscall(__NR_mprotect, p, 4096, PROT_READ);
	for (i = 0; i < 60; i++) if (ioctl(ion, ALLOC, p) >= 0 || errno != EFAULT) { want("read-only arguments", 0, 1); break; }
	/* no free descriptor */
	for (i = 0; (r = dup(ion)) >= 0; i++) ;
	for (j = 0; j < 60; j++) if ((r = get(4 << 20, SYSTEM, 1)) != -EMFILE) { want("no descriptor", r, -EMFILE); break; }
	for (; i > 0; i--) close(ion + i);

	/* four processes, some killed in the middle */
	for (i = 0; i < 4; i++) {
		for (j = 0; j < 4; j++) if (!(f = fork())) {
			for (r = v = 0; v < 60; v++) { int fd = get(4096 << (v % 9), v % 5 == 4 ? 1 << (j & 1 ? 7 : 1) : SYSTEM, v & 1); if (fd < 0) { if (v % 5 != 4) r = 1; continue; } if (use(fd, 4096 << (v % 9), v * j)) r = 1; if (v % 7) close(fd); }
			_exit(r);
		}
		if (i % 3 == 0 && f > 0) { msleep(30); kill(f, 9); }
		for (j = 0; j < 4; j++) { r = wait(&st); if (r != f || i % 3) want("process", st, 0); }
	}
}

int main(void)
{
	static const long sizes[] = { 1, 4096, 4097, 65536, 1 << 20, (3 << 20) + 5, 9 << 20 };
	struct query q = { 0 }; struct heap h; unsigned int v = 0; long before, after; int f, i, r;
	char *p;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); k = open("/dev/console", O_WRONLY);
	f = open("/sys/class/misc/ion/dev", O_RDONLY); r = read(f, b, 20); b[r > 0 ? r : 0] = 0; p = strchr(b, ':');
	if (p) { r = atoi(p + 1); mknod("/dev/ion", S_IFCHR | 0600, (r & 0xff) | atoi(b) << 8 | (r & ~0xff) << 12); }
	ion = open("/dev/ion", O_RDONLY); if (ion < 0) { say("ST no /dev/ion, device number %s, error %d\nST END bad=-1\n", b, errno); msleep(200); reboot(RB_POWER_OFF); }

	want("abi", ioctl(ion, ABI, &v), 0); want("abi", v, 1);
	want("query", ioctl(ion, QUERY, &q), 0); want("heaps", q.cnt, 1); memset(&h, 0x55, sizeof(h)); q.heaps = (unsigned long)&h;
	want("query", ioctl(ion, QUERY, &q), 0); want("name", strcmp(h.name, "system"), 0); want("id", h.v[1], 25);
	for (i = 7; i < 32; i++) if (h.name[i]) { want("rest of the name", h.name[i], 0); break; }
	want("free", ioctl(ion, _IOWR('I', 1, int), &v) < 0 ? errno : 0, ENOTTY);

	for (i = 0; i < 7; i++) {
		one("cached", sizes[i], SYSTEM, 1); one("uncached", sizes[i], SYSTEM, 0);
		if (sizes[i] < 8 << 20) { one("qseecom", sizes[i], 1 << 7, 0); one("qseecom-ta", sizes[i], 1 << 1, 0); }
	}

	want("no length", get(0, SYSTEM, 1), -EINVAL); want("huge", get(~0ULL, SYSTEM, 1), -EINVAL); want("huge", get(~0ULL - 4096, SYSTEM, 1) < 0, 1);
	want("more than there is", get(1ULL << 40, SYSTEM, 1), -ENOMEM); want("more than there is", get(1ULL << 40, SYSTEM, 0), -ENOMEM); want("more than the pool", get(64 << 20, 1 << 7, 0) < 0, 1);
	want("secure, no class", get(4096, SYSTEM, 1u << 31), -EINVAL); want("secure, two classes", get(4096, SYSTEM, 1u << 31 | 3 << 18), -EINVAL);
	want("secure, huge", get(1ULL << 40, SYSTEM, 1u << 31 | 1 << 19), -ENOMEM); want("bad pointer", ioctl(ion, ALLOC, (void *)8) < 0 ? errno : 0, EFAULT);

	trouble(); before = mem("MemAvailable:"); trouble(); trouble();
	after = mem("MemAvailable:");
	say("ST memory before %ld kB, after %ld kB\n", before, after); want("memory kept", before - after < 100000, 1);	/* one lost 4 MB buffer per call would be 480 MB; KASAN keeps some */
	one("qseecom again", 7 << 20, 1 << 7, 0); one("qseecom-ta again", 7 << 20, 1 << 1, 0);
	say("ST checks %d\nST END bad=%d\n", checks, checks > 60 ? bad : -1);
	msleep(200); reboot(RB_POWER_OFF); return 0;
}
