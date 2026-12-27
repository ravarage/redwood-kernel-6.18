// SPDX-License-Identifier: GPL-2.0
/*
 * Reads every file of /proc, /sys, debugfs and the cgroups again and again while devices, processes, mounts and CPUs come
 * and go. Finds files that are read when what they describe is already gone; best with a debug kernel. Before that it
 * lists /sys/class/net while a device is renamed. "ST END bad=0"
 * means that no process hangs, run.sh looks for kernel warnings.
 */
#include "nolibc.h"
#include <linux/dm-ioctl.h>
#include <linux/dma-heap.h>
#include <linux/loop.h>
#include <linux/uinput.h>
#include <linux/userfaultfd.h>
#define IFF_TAP 2
#define IFF_NO_PI 0x1000
#define TUNSETIFF _IOW('T', 202, int)
#define EPOLLWAKEUP_IN (1u << 29 | 1)
struct ifreq_ { char name[16]; short flags; char pad[22]; };
struct epoll_ev { unsigned int events; unsigned long data; } ;

static int log = 1;
static volatile long *n;	/* shared: stop, files read, then the rounds of each job */
static void say(const char *f, ...)
{
	char b[400]; va_list a; int l;

	va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a); write(log, b, l);
}
static int put(const char *path, const char *v) { int f = open(path, O_WRONLY), r; if (f < 0) return -errno; r = write(f, v, strlen(v)) < 0 ? -errno : 0; close(f); return r; }
static void node(const char *cls, const char *path)
{
	char b[80]; int f, l, i = 0;

	snprintf(b, 80, "/sys/class/%s/dev", cls); if ((f = open(b, O_RDONLY)) < 0) return;
	l = read(f, b, 40); close(f); if (l < 3) return;
	b[l] = 0; while (b[i] != ':') i++;
	l = atoi(b + i + 1); mknod(path, S_IFCHR | 0600, atoi(b) << 8 | (l & 255) | (l & ~255) << 12);
}

struct dent { unsigned long ino, off; unsigned short len; unsigned char type; char name[]; };
static char *path; static unsigned int seed;
static int skip(const char *s)
{
	static const char *const no[] = { "kmsg", "kcore", "trace_pipe", "trace_pipe_raw", "mem", "kpageflags", "kpagecount", "kpagecgroup", "sysrq-trigger", "kheaders.tar.xz", "pagemap", "vmcore", "snapshot_raw", "autosuspend", "fd", "map_files", "events", "available_events", "kallsyms", "registers" };

	for (unsigned int i = 0; i < sizeof(no) / sizeof(*no); i++) if (!strcmp(s, no[i])) return 1;
	return s[0] == '.' && (!s[1] || s[1] == '.');
}
static void walk(int len, int depth)
{
	char b[4096], *d; static char data[1 << 16]; int f = open(path, O_RDONLY | O_DIRECTORY), l;

	if (f < 0) return;
	while (!n[0] && (l = syscall(__NR_getdents64, f, b, sizeof b)) > 0) for (d = b; d < b + l; d += ((struct dent *)d)->len) {
		struct dent *e = (void *)d; int k = strlen(e->name), g;

		if (skip(e->name) || len + k > 1000 || (seed = seed * 1103515245 + 12345, depth && !(seed >> 16 & 7))) continue;
		path[len] = '/'; memcpy(path + len + 1, e->name, k + 1);
		if (e->type == 4) { if (depth < 14) walk(len + 1 + k, depth + 1); }
		else if (e->type == 8 && (g = open(path, O_RDONLY | O_NONBLOCK)) >= 0) { read(g, data, sizeof data); read(g, data, 100); close(g); __sync_fetch_and_add(&n[1], 1); }
		path[len] = 0;
	}
	close(f);
}
static void reader(int id)
{
	static const char *const top[] = { "/sys/class", "/proc", "/sys/devices/virtual", "/sys/kernel", "/cg", "/sys/block", "/sys/fs", "/sys/devices", "/sys/module", "/sys/power", "/cfg" };

	path = malloc(1100); seed = id;
	for (int i = id; !n[0]; i++, n[10 + id]++) { strcpy(path, top[i % (sizeof(top) / sizeof(*top))]); walk(strlen(path), 0); }
}
static int dm(int ctl, unsigned long cmd, const char *table)
{
	static union { struct dm_ioctl d; char raw[2048]; } u; struct dm_target_spec *t = (void *)(u.raw + sizeof(u.d));

	memset(&u, 0, sizeof(u)); u.d.version[0] = 4; u.d.data_size = sizeof(u); u.d.data_start = sizeof(u.d); strcpy(u.d.name, "churn");
	if (table) { u.d.target_count = 1; t->length = 64; strcpy(t->target_type, table); }
	return ioctl(ctl, cmd, &u);
}
static void churn(int id)
{
	int f, g; char b[200]; static struct uinput_setup us; static char stack[8192];

	for (long i = 0; !n[0]; i++, n[10 + id]++) switch (id) {
	case 4: if ((f = open("/dev/tun", O_RDWR)) >= 0) { struct ifreq_ r = { "", IFF_TAP | IFF_NO_PI }; sprintf(r.name, "t%ld", i % 3); ioctl(f, TUNSETIFF, &r);
			g = syscall(__NR_socket, 2, 2, 0); r.flags = 1; ioctl(g, 0x8914, &r); usleep(20000); close(g); close(f); } else usleep(100000); break;
	case 5: f = open("/dev/loop-control", O_RDWR); g = ioctl(f, LOOP_CTL_ADD, -1); usleep(20000); ioctl(f, LOOP_CTL_REMOVE, g); close(f); usleep(1000); break;
	case 6: f = open("/dev/uinput", O_RDWR); ioctl(f, UI_SET_EVBIT, EV_KEY); ioctl(f, UI_SET_KEYBIT, 30); ioctl(f, UI_SET_EVBIT, EV_LED); ioctl(f, UI_SET_LEDBIT, 0); strcpy(us.name, "churn"); ioctl(f, UI_DEV_SETUP, &us); ioctl(f, UI_DEV_CREATE, 0); usleep(20000); close(f); break;
	case 7: f = open("/dev/dmc", O_RDWR); dm(f, DM_DEV_CREATE, 0); dm(f, DM_TABLE_LOAD, "error"); dm(f, DM_DEV_SUSPEND, 0); usleep(20000); dm(f, DM_DEV_REMOVE, 0); close(f); break;
	case 8: sprintf(b, "churn%ld", i % 5); put("/sys/power/wake_lock", b); usleep(5000); put("/sys/power/wake_unlock", b);
		f = syscall(__NR_epoll_create1, 0); g = syscall(__NR_timerfd_create, 7, 0); { struct epoll_ev e = { EPOLLWAKEUP_IN, 0 }; syscall(__NR_epoll_ctl, f, 1, g, &e); } usleep(5000); close(g); close(f); break;
	case 9: { struct dma_heap_allocation_data a = { .len = 65536, .fd_flags = O_RDWR }; f = open("/dev/heap", O_RDWR); if (!ioctl(f, DMA_HEAP_IOCTL_ALLOC, &a)) { char *m = mmap(0, 65536, 3, MAP_SHARED, a.fd, 0); if (m != MAP_FAILED) { m[5000] = 1; usleep(5000); munmap(m, 65536); } close(a.fd); } close(f); usleep(2000); break; }
	case 10: mkdir("/cg/x", 0755); mkdir("/cg/x/y", 0755); put("/cg/cgroup.subtree_control", "+memory +io +cpu +cpuset"); if (!(f = fork())) { put("/cg/x/y/cgroup.procs", "0"); for (int k = 0; k < 200; k++) *(char *)malloc(4096) = 1; usleep(10000); _exit(0); }
		 usleep(5000); put("/cg/x/cgroup.freeze", "1"); usleep(5000); put("/cg/x/cgroup.freeze", "0"); if (i & 1) put("/cg/x/cgroup.kill", "1"); waitpid(f, &g, 0); rmdir("/cg/x/y"); rmdir("/cg/x"); break;
	case 11: for (int k = 0; k < 6; k++) if (!fork()) { b[0] = k; if (k & 1) syscall(__NR_clone, 0x50f00, stack + 8000, 0, 0, 0); setsid(); _exit(0); } while (waitpid(-1, &g, 0) > 0) ; break;
	case 12: put("/sys/devices/system/cpu/cpu3/online", "0"); usleep(100000); put("/sys/devices/system/cpu/cpu3/online", "1"); usleep(200000); break;
	case 13: mkdir("/cfg/usb_gadget/g", 0755); mkdir("/cfg/usb_gadget/g/configs/c.1", 0755); mkdir("/cfg/usb_gadget/g/functions/ncm.0", 0755); mkdir("/cfg/usb_gadget/g/functions/midi.0", 0755); mkdir("/cfg/usb_gadget/g/functions/uac2.0", 0755); usleep(20000);
		 rmdir("/cfg/usb_gadget/g/functions/uac2.0"); rmdir("/cfg/usb_gadget/g/functions/midi.0"); rmdir("/cfg/usb_gadget/g/functions/ncm.0"); rmdir("/cfg/usb_gadget/g/configs/c.1"); rmdir("/cfg/usb_gadget/g"); break;
	case 14: mkdir("/mnt", 0755); mount("m", "/mnt", i & 1 ? "tmpfs" : "binder", 0, 0); f = open("/mnt/x", O_CREAT | O_RDWR, 0600); write(f, b, 100); close(f); f = open("/mnt/binder", O_RDWR); usleep(10000); close(f); umount2("/mnt", 0); break;
	case 15: f = open("/sys/class/zram-control/hot_add", O_RDONLY); g = read(f, b, 20); close(f); if (g > 0) { char p[60]; b[g] = 0; int z = atoi(b); sprintf(p, "/sys/block/zram%d/disksize", z); put(p, "1M"); usleep(20000); sprintf(p, "/sys/block/zram%d/reset", z); put(p, "1"); put("/sys/class/zram-control/hot_remove", b); } usleep(1000); break;
	}
}
/*
 * Lists the network devices while one is renamed. Every name goes to a page that is missing, and another process holds the
 * fault for 100 ms: the kernel has a name in its hands while that name is replaced and freed.
 */
static void lister(int id)
{
	int u = syscall(__NR_userfaultfd, O_CLOEXEC), h; struct uffdio_api a = { .api = UFFD_API };
	char *b = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), *d;
	struct uffdio_register g = { .range = { (unsigned long)b, 4096 }, .mode = UFFDIO_REGISTER_MODE_MISSING };

	if (ioctl(u, UFFDIO_API, &a) || ioctl(u, UFFDIO_REGISTER, &g)) _exit(6);
	if (!(h = fork())) for (;;) {
		struct uffd_msg m; struct uffdio_zeropage z = { .range = g.range };

		if (read(u, &m, sizeof m) != sizeof m) _exit(0);
		do usleep(100000); while (ioctl(u, UFFDIO_ZEROPAGE, &z) && errno == ENOMEM);
	}
	if (h < 0) _exit(7);
	for (; !n[0]; n[10 + id]++) {
		int f = open("/sys/class/net", O_RDONLY | O_DIRECTORY), l, lo = 0;

		while (syscall(__NR_madvise, b, 4096, 4), (l = syscall(__NR_getdents64, f, b, 48)) > 0) for (d = b; d < b + l; d += ((struct dent *)d)->len) {
			char *s = ((struct dent *)d)->name;

			lo += !strcmp(s, "lo");
			for (; *s; s++) if (*s < ' ' || *s > '~') { say("ST BAD name in a list\n"); _exit(2); }
		}
		close(f); if (lo != 1) { say("ST BAD lo listed %d times\n", lo); _exit(3); }
	}
	kill(h, 9); waitpid(h, &h, 0);
}
static void renamer(int id)
{
	static const char *const name[] = { "churn-a", "churn-b" }; struct ifreq_ r = { "churn-a", IFF_TAP | IFF_NO_PI };
	int f = open("/dev/tun", O_RDWR), g = syscall(__NR_socket, 2, 2, 0);

	if (ioctl(f, TUNSETIFF, &r)) _exit(4);
	for (long i = 0; !n[0]; i++, n[10 + id]++) { struct { char from[16], to[24]; } q = { }; strcpy(q.from, name[i & 1]); strcpy(q.to, name[~i & 1]); if (ioctl(g, 0x8923, &q)) { say("ST BAD rename: %d\n", errno); _exit(5); } }
}
/* alone, because the other jobs leave it no time on a debug kernel */
static int names(void)
{
	int p[4], st, bad = 0;

	for (int i = 0; i < 4; i++) if (!(p[i] = fork())) { if (i) lister(i); else renamer(i); _exit(0); }
	sleep(SECS / 2); n[0] = 1;
	for (int i = 0; i < 4; i++) { waitpid(p[i], &st, 0); if (st) { say("ST BAD names %d ends with %x\n", i, st); bad++; } }
	say("ST names: %ld renames, %ld lists\n", n[10], n[11] + n[12] + n[13]); if (!n[10] || !n[11]) { say("ST BAD names: nothing done\n"); bad++; }
	for (int i = 0; i < 4; i++) n[10 + i] = 0;
	n[0] = 0; return bad;
}
#define JOBS 16
int main(void)
{
	int p[JOBS], st, bad = 0;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/cg", 0755); mkdir("/cfg", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0);
	mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11)); log = open("/dev/kmsg", O_WRONLY);
	mount("d", "/sys/kernel/debug", "debugfs", 0, 0); mount("t", "/sys/kernel/tracing", "tracefs", 0, 0); mount("c", "/cg", "cgroup2", 0, 0); mount("c", "/cfg", "configfs", 0, 0);
	node("misc/tun", "/dev/tun"); node("misc/uinput", "/dev/uinput"); node("misc/device-mapper", "/dev/dmc"); node("misc/loop-control", "/dev/loop-control"); node("dma_heap/system", "/dev/heap");
	n = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	bad = names();
	for (int i = 0; i < JOBS; i++) if (!(p[i] = fork())) { if (i < 4) reader(i); else churn(i); _exit(0); }
	sleep(SECS); n[0] = 1;
	for (int t = 0, left = JOBS; t < 600 && left; t++) { left = 0; usleep(100000); for (int i = 0; i < JOBS; i++) if (p[i]) { if (waitpid(p[i], &st, WNOHANG) == p[i]) { if (st) { say("ST BAD job %d ends with %x\n", i, st); bad++; } p[i] = 0; } else left++; } }
	for (int i = 0; i < JOBS; i++) { say("ST job %d: %ld rounds\n", i, n[10 + i]); if (p[i]) { say("ST BAD job %d hangs\n", i); bad++; } }
	if (bad) { put("/proc/sysrq-trigger", "w"); sleep(2); }
	say("ST files read %ld\n", n[1]);
	say("ST END bad=%d\n", bad); usleep(300000); reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return 0;
}
