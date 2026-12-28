/* SPDX-License-Identifier: GPL-2.0 */
/* What fs-data-test, fs-power-test and fs-tree-test share: each is one static program that runs as /init in QEMU. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/aio_abi.h>
#include <linux/dm-ioctl.h>
#include <linux/falloc.h>
#include <linux/fs.h>
#include <linux/fscrypt.h>
#include <linux/loop.h>

#define SIZE	(64u << 20)	/* of the disk, see fs-lib.sh */

static char cmdline[2048], fs[16] = "f2fs", opts[256];
static uint64_t rs;

static void say(const char *fmt, ...)
{
	char b[500]; va_list a; int fd, n;

	va_start(a, fmt); n = vsnprintf(b, sizeof(b), fmt, a); va_end(a);
	fd = open("/dev/kmsg", O_WRONLY); (void)!write(fd, b, n); close(fd);
}

static uint32_t rnd(uint32_t n)
{
	rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
	return n ? (uint32_t)(rs >> 11) % n : 0;
}
static void seed(uint64_t s) { rs = s * 0x9e3779b97f4a7c15ull | 1; for (int i = 0; i < 8; i++) rnd(1); }

static void put(const char *p, const char *v) { int fd = open(p, O_WRONLY); (void)!write(fd, v, strlen(v)); close(fd); }

static unsigned long arg(const char *n, unsigned long d) { char k[20], *p; snprintf(k, 20, " %s=", n); p = strstr(cmdline, k); return p ? strtoul(p + strlen(k), 0, 10) : d; }

static void start(void)
{
	char *p; int fd;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/mnt", 0755); mkdir("/tmp", 0755);
	mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); mount("t", "/tmp", "tmpfs", 0, 0);
	put("/proc/sys/kernel/printk_devkmsg", "on");
	fd = open("/proc/cmdline", O_RDONLY); (void)!read(fd, cmdline, sizeof(cmdline) - 1); close(fd);
	if ((p = strstr(cmdline, " fs="))) sscanf(p, " fs=%15s", fs);
	if ((p = strstr(cmdline, " opts="))) sscanf(p, " opts=%255[^ \n]", opts);
	seed(arg("seed", 1));
}
static void stop(void) { sync(); sleep(1); reboot(RB_POWER_OFF); }

/* One write with io_submit() */
static ssize_t aio_write(int fd, void *b, size_t n, off_t o, int flags)
{
	static aio_context_t ctx; struct iocb cb = { .aio_fildes = fd, .aio_lio_opcode = IOCB_CMD_PWRITE, .aio_buf = (uintptr_t)b, .aio_nbytes = n, .aio_offset = o, .aio_rw_flags = flags }, *p = &cb;
	struct io_event e;

	if (!ctx && syscall(__NR_io_setup, 1, &ctx)) return -1;
	if (syscall(__NR_io_submit, ctx, 1, &p) != 1 || syscall(__NR_io_getevents, ctx, 1, 1, &e, 0) != 1) return -1;
	if (e.res < 0) errno = -e.res;
	return e.res;
}

/* /dev/loop0 on the file @f. Nobody keeps the device open: it would keep its cache from one mount to the next. */
static int loop(int f)
{
	int d, r;

	mknod("/dev/loop0", S_IFBLK | 0600, makedev(7, 0)); d = open("/dev/loop0", O_RDWR); r = ioctl(d, LOOP_SET_FD, f); close(d);
	return r;
}

/* FSCK=1: keep some of the disks as they are after a power cut and a mount on /dev/nvme0n1, for the fsck of the host. A random choice of all. */
static void keep_disk(void)
{
	static int cuts, keep = -1; static char b[65536]; int from, to, slot = cuts++, ma = 0, mi = 0;

	if (keep < 0) {
		keep = arg("fsck", 0);
		if (keep) { from = open("/sys/block/nvme0n1/dev", O_RDONLY); if (read(from, b, 20) > 0) sscanf(b, "%d:%d", &ma, &mi); close(from); mknod("/dev/keep", S_IFBLK | 0600, makedev(ma, mi)); }
	}
	if (slot >= keep && (slot = rnd(cuts)) >= keep) return;
	from = open("/dev/loop0", O_RDONLY); to = open("/dev/keep", O_WRONLY);
	for (off_t o = 0; o < SIZE; o += sizeof(b)) {
		int r = pread(from, b, sizeof(b), o) == sizeof(b), empty = cuts <= keep && !b[0] && !memcmp(b, b + 1, sizeof(b) - 1);

		if (r && !empty) r = pwrite(to, b, sizeof(b), (off_t)slot * SIZE + o) == sizeof(b);
		if (!r) { say("keep_disk: errno %d\n", errno); break; }
	}
	fsync(to); close(to); close(from);
}

/* Give the file system of @dir the key, and @dir a policy with it, as every folder of /data on the phone has one. The key goes away with the mount. */
static int give_key(const char *dir)
{
	struct { struct fscrypt_add_key_arg a; uint8_t raw[64]; } k = { .a.key_spec.type = FSCRYPT_KEY_SPEC_TYPE_IDENTIFIER, .a.raw_size = 64 };
	struct fscrypt_policy_v2 p = { .version = 2, .contents_encryption_mode = FSCRYPT_MODE_AES_256_XTS, .filenames_encryption_mode = FSCRYPT_MODE_AES_256_CTS, .flags = FSCRYPT_POLICY_FLAGS_PAD_32 };
	int fd = open(dir, O_RDONLY), r;

	for (int i = 0; i < 64; i++) k.raw[i] = i * 7 + 1;
	r = ioctl(fd, FS_IOC_ADD_ENCRYPTION_KEY, &k);
	if (!r) { memcpy(p.master_key_identifier, k.a.key_spec.u.identifier, 16); r = ioctl(fd, FS_IOC_SET_ENCRYPTION_POLICY, &p); }
	close(fd);
	return r;
}

static void lock(volatile int *l) { while (__sync_lock_test_and_set(l, 1)) sched_yield(); }
static void unlock(volatile int *l) { __sync_lock_release(l); }
static void *mem(size_t n) { void *p = mmap(0, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0); if (p == MAP_FAILED) { say("BUG: no memory for the test\n"); stop(); } return p; }
static struct { volatile int lock, stop; } *cl;

/* clean=1: a process trims, cleans and defragments the files f0 to f<@nr - 1> of @dir while they are in use, as Android does at night. It opens files only with cl->lock. */
static int cleaner(const char *dir, int nr)
{
	int pid;

	if (!arg("clean", 0)) return 0;
	cl = mem(sizeof(*cl));
	if ((pid = fork())) return pid;
	seed(arg("seed", 1) + 55);
	while (!cl->stop) {
		struct fstrim_range t = { .len = ~0ull }; struct { uint64_t start, len; } g = { 0, 1 << 20 }; uint32_t now = rnd(2); int d, f; char p[60];

		usleep(rnd(100000));
		lock(&cl->lock);
		d = open(dir, O_RDONLY);
		if (!rnd(3)) ioctl(d, FITRIM, &t);
		if (!strcmp(fs, "f2fs")) {
			for (int i = rnd(6); i; i--) ioctl(d, _IOW(0xf5, 6, uint32_t), &now);	/* F2FS_IOC_GARBAGE_COLLECT */
			snprintf(p, 60, "%s/f%d", dir, rnd(nr)); f = open(p, O_RDWR);
			if (f >= 0 && !rnd(3)) ioctl(f, _IOWR(0xf5, 8, g), &g);				/* F2FS_IOC_DEFRAGMENT */
			if (f >= 0) close(f);
		}
		close(d); unlock(&cl->lock);
	}
	exit(0);
}

/*
 * ---- a disk that can lose its power ----
 * A process answers for it through dm-user and knows which writes are safe: those before the last flush, and those with FUA.
 */
struct dm_msg { uint64_t seq, type, flags, sector, len; uint8_t buf[]; };	/* include/uapi/linux/dm-user.h */
enum { REQ_READ, REQ_WRITE, REQ_FLUSH, REQ_DISCARD, REQ_ZERO = 6 };
#define F_FUA		0x200
#define F_PREFLUSH	0x400
#define WRITES		4096
#define LOGSZ		(64u << 20)

static struct disk {
	volatile int lock;
	volatile long bad, writes, flushes, fuas;
	uint32_t nw, used;					/* writes since the last flush */
	struct { uint32_t sector, n, at; } w[WRITES];
} *dk;
static uint8_t *live, *safe, *wlog, *cut;
static int slow;		/* slow=1: some writes take long, and others and flushes overtake them */


static dev_t number(const char *path)
{
	char b[32] = ""; int f = open(path, O_RDONLY), x = 0, y = 0;

	(void)!read(f, b, 31); close(f); sscanf(b, "%d:%d", &x, &y);
	return makedev(x, y);
}

static void make_safe(void)
{
	for (uint32_t i = 0; i < dk->nw; i++) memcpy(safe + dk->w[i].sector * 512ul, wlog + dk->w[i].at, dk->w[i].n);
	dk->nw = dk->used = 0;
}

static int whole(int f, void *b, size_t l, int out)
{
	for (ssize_t r; l; b = (char *)b + r, l -= r) if ((r = out ? write(f, b, l) : read(f, b, l)) <= 0) return -1;
	return 0;
}

static void disk_write(uint64_t o, uint32_t l, const uint8_t *d, int fua)
{
	int over = 0;

	dk->writes++; memcpy(live + o, d, l);
	if (fua) {	/* an older write to the same place must not come after it */
		dk->fuas++;
		for (uint32_t i = 0; i < dk->nw; i++) over |= dk->w[i].sector * 512ul < o + l && dk->w[i].sector * 512ul + dk->w[i].n > o;
		if (over) make_safe();
		memcpy(safe + o, d, l);
		return;
	}
	if (dk->nw == WRITES || dk->used + l > LOGSZ) make_safe();
	dk->w[dk->nw].sector = o / 512; dk->w[dk->nw].n = l; dk->w[dk->nw].at = dk->used; memcpy(wlog + dk->used, d, l);
	dk->nw++; dk->used += l;
}

static void disk(void)
{
	static struct { struct dm_msg m; uint8_t d[4 << 20]; } r; int f = open("/dev/udisk", O_RDWR);

	while (!whole(f, &r.m, sizeof(r.m), 0)) {
		uint64_t o = r.m.sector * 512, l = r.m.len, back = 0, type = r.m.type;

		if (type == REQ_WRITE && !l && r.m.flags & F_PREFLUSH) type = REQ_FLUSH;	/* how device mapper sends it */
		if (type < REQ_FLUSH && (l > sizeof(r.d) || o + l > SIZE)) { dk->bad++; break; }
		if (type == REQ_WRITE && whole(f, r.d, l, 0)) break;
		if (slow && type == REQ_WRITE && !rnd(8)) usleep(1000 + rnd(30000));
		lock(&dk->lock);
		if (type == REQ_READ) memcpy(r.d, live + o, back = l);
		else if (type == REQ_FLUSH) { make_safe(); dk->flushes++; }
		else if (type == REQ_WRITE) disk_write(o, l, r.d, !!(r.m.flags & F_FUA));
		unlock(&dk->lock);
		r.m.type = type <= REQ_FLUSH ? 0 : 2;	/* done, or for discards "unsupported" */
		if (whole(f, &r, sizeof(r.m) + back, 1)) break;
	}
	exit(0);
}

/* Make the device mapper device @name with one target and put its node at @node */
static int dm(const char *name, const char *node, int flags, unsigned long sectors, const char *type, const char *table)
{
	static union { struct dm_ioctl d; char raw[4096]; } u; struct dm_target_spec *t = (void *)(u.raw + sizeof(u.d)); int ctl;

	mknod("/dev/dmc", S_IFCHR | 0600, number("/sys/class/misc/device-mapper/dev")); ctl = open("/dev/dmc", O_RDWR);
#define DM(cmd) ({ u.d.version[0] = 4; u.d.data_size = sizeof(u); u.d.data_start = sizeof(u.d); strcpy(u.d.name, name); ioctl(ctl, cmd, &u); })
	if (DM(DM_DEV_CREATE)) return -1;
	memset(&u, 0, sizeof(u)); u.d.target_count = 1; u.d.flags = flags; t->length = sectors; strcpy(t->target_type, type); strcpy((char *)(t + 1), table);
	if (DM(DM_TABLE_LOAD)) return -1;
	memset(&u, 0, sizeof(u)); if (DM(DM_DEV_SUSPEND)) return -1;	/* that is how it is started */
	close(ctl);
	return mknod(node, S_IFBLK | 0600, u.d.dev);
}

/* /disk becomes /dev/x, which is served here, and /dev/loop0, where cut_disk() puts what a power cut leaves */
static int disk_start(void)
{
	char table[40]; int fd; ssize_t r;

	slow = arg("slow", 0);
	put("/proc/sys/vm/dirty_writeback_centisecs", "50"); put("/proc/sys/vm/dirty_expire_centisecs", "100");
	dk = mem(sizeof(*dk)); live = mem(SIZE); safe = mem(SIZE); wlog = mem(LOGSZ);
	fd = open("/disk", O_RDONLY); for (size_t o = 0; o < SIZE && (r = read(fd, live + o, SIZE - o)) > 0; o += r) ;
	close(fd); unlink("/disk"); memcpy(safe, live, SIZE);
	fd = open("/tmp/cut", O_RDWR | O_CREAT, 0600); (void)!ftruncate(fd, SIZE); cut = mmap(0, SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (loop(fd)) return -1;
	sprintf(table, "0 %u disk", SIZE / 512);
	if (dm("x", "/dev/x", 0, SIZE / 512, "user", table)) return -1;
	mknod("/dev/udisk", S_IFCHR | 0600, number("/sys/class/misc/dm-user!disk/dev"));
	for (int i = 0; i < (slow ? 8 : 1); i++) if (!fork()) { seed(arg("seed", 1) + 777 * i); disk(); }
	usleep(300000);
	return 0;
}

/* The disk after a power cut: the safe writes, and of the others none (@how 0), all (1), those up to some point (2) or any 4 KB blocks (3, 4) */
static void cut_disk(int how, char *what, size_t len)
{
	uint32_t upto = rnd(8), kept = 0, all = 0;

	lock(&dk->lock);
	memcpy(cut, safe, SIZE);
	for (uint32_t i = 0; i < dk->nw; i++)
		for (uint32_t o = 0, c; o < dk->w[i].n; o += c, all++) {
			c = 4096 - (dk->w[i].sector * 512 + o) % 4096; if (c > dk->w[i].n - o) c = dk->w[i].n - o;
			if (how == 0 || (how == 2 && i > dk->nw * upto / 8) || (how > 2 && rnd(2))) continue;
			memcpy(cut + dk->w[i].sector * 512ul + o, wlog + dk->w[i].at + o, c); kept++;
		}
	unlock(&dk->lock);
	snprintf(what, len, "kind %d, kept %u of %u blocks", how, kept, all);
}
