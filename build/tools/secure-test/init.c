/* Check for QEMU: secure video buffers of /dev/ion, with mod/fake_tz.c as the firmware. Prints "ST END bad=<n>". */
#include "nolibc.h"
#include <linux/dma-buf.h>
#include <linux/stat.h>
struct alloc { unsigned long long len; unsigned int mask, flags, fd, unused; };
#define ALLOC _IOWR('I', 0, struct alloc)
static int k, ion, bad;
static char b[4096];
static const int vmid[] = { 9, 10, 11 };	/* bitstream, pixel, non-pixel: flags 1 << 18 and up */
static void say(const char *f, ...) { char c[300]; va_list a; int n; va_start(a, f); n = vsnprintf(c, sizeof(c), f, a); va_end(a); write(k, c, n); }
static void want(const char *w, long got, long should) { if (got != should) { bad++; say("ST BAD %s: %ld, should be %ld\n", w, got, should); } }
static int put(const char *p, const char *v) { int f = open(p, O_WRONLY), r; if (f < 0) return -errno; r = write(f, v, strlen(v)) < 0 ? -errno : 0; close(f); return r; }
static void state(int *v)
{
	int f = open("/proc/tztest", O_RDONLY), n = read(f, b, 100), i; char *p = b;

	close(f); b[n > 0 ? n : 0] = 0;
	for (i = 0; i < 4; i++) { v[i] = atoi(p); p = strchr(p, ' '); if (!p) break; p++; }
}
static int get(long len, int class)
{
	struct alloc a = { len, 1u << 25, 1u << 31 | 1u << (18 + class), 0xffffffff, 0 };

	return ioctl(ion, ALLOC, &a) < 0 ? -errno : (int)a.fd;
}
static int use(int fd, long len, int class)
{
	struct dma_buf_sync s = { DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW }; char c[32]; void *p; int r = 0;

	p = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (p != MAP_FAILED) { r = 1; munmap(p, len); }
	ioctl(fd, DMA_BUF_IOCTL_SYNC, &s); s.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW; ioctl(fd, DMA_BUF_IOCTL_SYNC, &s);
	snprintf(c, 32, "b %d %d", fd, vmid[class]); if (put("/proc/tztest", c)) r |= 2;
	return r;
}
/* a player per process: a few buffers at a time, other sizes after a while; the ordinary heap is used beside it */
static int player(unsigned int x, int rounds, int faults)
{
	int fd[6], i, n, r = 0, c;

	for (n = 0; n < rounds; n++) {
		for (i = 0; i < 6; i++) {
			long len; x = x * 1103515245 + 12345; c = (x >> 16) % 3; len = 4096L << ((x >> 18) % 11); if (x & 1 << 24) len += 4096 * 5;
			if (x & 1 << 25) { struct alloc a = { len, 1 << 25, x >> 26 & 1, 0, 0 }; fd[i] = ioctl(ion, ALLOC, &a) < 0 ? -1 : (int)a.fd; if (fd[i] >= 0) { char *p = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd[i], 0); if (p == MAP_FAILED) r |= 4; else { memset(p, 0x5a, len); munmap(p, len); } } else r |= 8; continue; }
			fd[i] = get(len, c); if (fd[i] < 0) { if (!faults) r |= 16; continue; }
			r |= use(fd[i], len, c);
		}
		for (i = 0; i < 6; i++) if (fd[i] >= 0) close(fd[i]);
	}
	return r;
}
static void run(const char *w, int rounds, int faults)
{
	int i, p[4], st, v[4];

	for (i = 0; i < 4; i++) if (!(p[i] = fork())) _exit(player(i * 77 + rounds, i ? rounds : 100000, faults));
	for (i = 1; i < 4; i++) { waitpid(p[i], &st, 0); want(w, st, 0); }
	kill(p[0], 9); waitpid(p[0], &st, 0); state(v);
	say("ST %s: %d pages away, %d errors, %d calls, %d failed on purpose\n", w, v[0], v[1], v[2], v[3]);
}

int main(void)
{
	int f, i, r, v[4]; char *p;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); k = open("/dev/console", O_WRONLY);
	f = open("/sys/class/misc/ion/dev", O_RDONLY); r = read(f, b, 20); b[r > 0 ? r : 0] = 0; p = strchr(b, ':');
	if (p) { r = atoi(p + 1); mknod("/dev/ion", S_IFCHR | 0600, (r & 0xff) | atoi(b) << 8 | (r & ~0xff) << 12); }
	ion = open("/dev/ion", O_RDONLY); f = open("/fake_tz.ko", O_RDONLY); r = syscall(__NR_finit_module, f, "", 0);
	if (ion < 0 || r) { say("ST ion %d, module %d %d\nST END bad=-1\n", ion, r, errno); msleep(200); reboot(RB_POWER_OFF); }

	for (i = 0; i < 3; i++) { r = get(1 << 20, i); want("first buffer", r >= 0, 1); if (r >= 0) want("use", use(r, 1 << 20, i), 0); close(r); }
	state(v); want("calls", v[2] > 2, 1); want("pages in the secure pools", v[0], 768);
	put("/proc/tztest", "f 2"); run("half of the assignments fail", 12, 1); put("/proc/tztest", "f 0"); run("play", 12, 0);

	/* the pools are kept for a minute after their last use, then memory pressure gets every page back */
	put("/proc/sys/vm/drop_caches", "3"); state(v); want("pools of a player in use are kept", v[0] > 0, 1);
	msleep(61000); for (i = 0; i < 20; i++) { put("/proc/sys/vm/drop_caches", "3"); state(v); if (!v[0]) break; msleep(100); }
	want("pages never given back", v[0], 0);

	put("/proc/tztest", "F 3"); run("all kinds of calls fail", 12, 1); put("/proc/tztest", "f 0"); run("play at last", 8, 0);

	/* page tables of the secure video bank: three players at once, twice, then without help of the firmware */
	for (r = 0; r < 2; r++) {
		for (i = 0; i < 3; i++) if (!(f = fork())) _exit(put("/proc/tztest", i ? "p 400 11" : "p 300 9") ? 1 : 0);
		for (i = 0; i < 3; i++) { wait(&f); want("page tables", f, 0); }
	}
	put("/proc/tztest", "f 1"); want("no firmware, no table", put("/proc/tztest", "p 5000 11"), -ENOSPC); put("/proc/tztest", "f 0");
	want("page tables again", put("/proc/tztest", "p 400 11"), 0);
	state(v); want("errors", v[1], 0);
	say("ST END bad=%d\n", bad); msleep(200); reboot(RB_POWER_OFF); return 0;
}
