/* Random calls to /dev/ion, the dma-buf heaps and the buffers they return, four processes at once. For a kernel with
 * KASAN and lockdep. /seed holds the start number. Prints "ST END bad=0" when it survives; reports are in the log. */
#include "nolibc.h"
#include <linux/dma-heap.h>
#include <linux/stat.h>
#define FDS 12
static unsigned int x; static int dev[12], devs, fd[FDS]; static char *map[FDS]; static unsigned long size[FDS];
static unsigned int rnd(void) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static unsigned long value(void)
{
	static const unsigned long odd[] = { 0, 1, 4095, 4096, 4097, 0x7fffffff, 0x80000000, 0xffffffff, 0x100000000, ~0UL, ~0UL - 4095, 1UL << 63 };

	return rnd() % 3 ? rnd() % 12 : odd[rnd() % 12];
}
static void node(const char *path, const char *to)
{
	char b[32]; int f = open(path, O_RDONLY), n = read(f, b, 31), m; char *p;

	close(f); if (n <= 0) return;
	b[n] = 0; p = strchr(b, ':'); if (!p) return;
	m = atoi(p + 1); mknod(to, S_IFCHR | 0600, (m & 0xff) | atoi(b) << 8 | (m & ~0xff) << 12); n = open(to, O_RDWR); if (n >= 0) dev[devs++] = n;
}

static void one(void)
{
	static const unsigned char sizes[] = { 8, 4, 8, 8, 8, 16, 24, 32, 64 };
	union { unsigned long l[16]; unsigned int i[32]; struct dma_heap_allocation_data h; } a;
	int s = rnd() % FDS, i, r; unsigned long len;

	for (i = 0; i < 32; i++) a.i[i] = value();
	switch (rnd() % 12) {
	case 0: case 1:		/* a buffer from a heap */
		if (fd[s] >= 0) { if (map[s]) munmap(map[s], size[s]); map[s] = 0; close(fd[s]); fd[s] = -1; }
		a.h.len = rnd() % 8 ? 1 + rnd() % (1 << (12 + rnd() % 10)) : value(); a.h.fd = 0; a.h.fd_flags = O_RDWR; a.h.heap_flags = rnd() % 8 ? 0 : value();
		size[s] = (a.h.len + 4095) & ~4095UL;
		if (ioctl(dev[1 + rnd() % (devs - 1)], DMA_HEAP_IOCTL_ALLOC, &a) == 0) fd[s] = a.h.fd;
		break;
	case 2:			/* one from /dev/ion */
		if (fd[s] >= 0) { if (map[s]) munmap(map[s], size[s]); map[s] = 0; close(fd[s]); fd[s] = -1; }
		len = 1 + rnd() % (1 << 20); a.l[0] = len; a.i[2] = rnd() % 4 ? 1 << 25 : value(); a.i[3] = rnd() & 1; size[s] = (len + 4095) & ~4095UL;
		if (ioctl(dev[0], _IOWR('I', 0, char[24]), &a) == 0) fd[s] = a.i[4];
		break;
	case 3:			/* map */
		if (fd[s] < 0 || map[s]) break;
		map[s] = mmap(0, size[s], rnd() & 1 ? PROT_READ | PROT_WRITE : PROT_READ, rnd() % 6 ? MAP_SHARED : MAP_PRIVATE, fd[s], rnd() % 8 ? 0 : value() & ~4095UL);
		if (map[s] == MAP_FAILED) map[s] = 0;
		break;
	case 4:			/* touch, change and unmap; a write to a read-only map kills only the child */
		if (!map[s]) break;
		(void)*(volatile char *)(map[s] + rnd() % size[s]);
		if (rnd() % 3 == 0) syscall(__NR_mprotect, map[s], 4096, PROT_READ);
		else if (rnd() % 3 == 0) syscall(__NR_madvise, map[s], size[s], rnd() % 26);
		else if (rnd() & 1) { munmap(map[s], size[s]); map[s] = 0; }
		break;
	case 5: case 6: case 7:	/* every call of a buffer, right and wrong */
		if (fd[s] < 0) break;
		if (rnd() & 1) a.l[0] = rnd() % 8;
		if (rnd() % 4 == 0) a.i[1] = a.i[2] = 0;
		ioctl(fd[s], _IOC(1 + rnd() % 3, 'b', rnd() % 8, sizes[rnd() % 9]), rnd() % 16 ? (void *)&a : (void *)value());
		break;
	case 8:			/* every call of the devices */
		for (i = 0; i < 16; i++) if (rnd() % 4 == 0) a.l[i] = (unsigned long)&a.l[rnd() % 16];
		if (rnd() % 4 == 0) a.i[rnd() % 8] = fd[s];
		a.l[0] = rnd() & 1 ? a.l[0] : rnd() % 100000;
		ioctl(dev[rnd() % devs], _IOC(rnd() % 4, rnd() & 1 ? 'H' : 'I', rnd() % 12, 8 * (1 + rnd() % 8)), &a);
		break;
	case 9:
		if (fd[s] >= 0) { lseek(fd[s], value(), rnd() % 4); read(fd[s], &a, 8); r = dup(fd[s]); close(r); }
		break;
	case 10: {		/* does the buffer signal */
		struct pollfd p = { fd[s], rnd(), 0 };

		poll(&p, 1, 0);
		break;
	}
	case 11:		/* a child inherits everything and goes away */
		if (rnd() % 20 == 0) { r = fork(); if (!r) { if (map[s]) *(volatile char *)map[s] = 1; _exit(0); } waitpid(r, &i, 0); }
	}
}

int main(void)
{
	static const char *const heaps[] = { "qcom,system", "system", "system-uncached", "qseecom", "qseecom-ta", "default_cma_region", "reserved" };
	char p[90], b[16]; int f, i, k, n, st; struct timespec t;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); k = open("/dev/console", O_WRONLY);
	f = open("/seed", O_RDONLY); n = read(f, b, 15); b[n > 0 ? n : 0] = 0;
	node("/sys/class/misc/ion/dev", "/dev/ion");
	for (i = 0; i < 7; i++) { snprintf(p, 90, "/sys/class/dma_heap/%s/dev", heaps[i]); snprintf(b + 8, 8, "/dev/%d", i); node(p, b + 8); }
	n = snprintf(p, 90, "ST devices %d\n", devs); write(k, p, n);
	for (i = 0; i < 4 && devs > 4; i++) if (!fork()) {
		x = atoi(b) * 7919 + i * 104729 + 1; for (n = 0; n < FDS; n++) fd[n] = -1;
		for (n = 0; n < 1000000; n++) { one(); if (n % 256 == 0) { syscall(__NR_clock_gettime, CLOCK_MONOTONIC, &t); if (t.tv_sec > 55) break; } }
		n = snprintf(p, 90, "ST process %d: %d calls\n", i, n); write(k, p, n); _exit(0);
	}
	while (wait(&st) > 0) ;
	n = snprintf(p, 90, "ST END bad=%d\n", devs > 4 ? 0 : -1); write(k, p, n); msleep(300); reboot(RB_POWER_OFF); return 0;
}
