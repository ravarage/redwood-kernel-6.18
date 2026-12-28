// SPDX-License-Identifier: GPL-2.0
/*
 * Power cuts. A process answers for the disk through dm-user and knows which writes are safe: those before the last flush,
 * and those with FUA. While another process writes, renames and syncs files, the disk that a power cut would leave is put
 * together (the safe writes and some of the others, whole 4 KB blocks) and mounted. A file must then hold what it held at
 * its last fsync, or a later state; never something that was not written to it. Runs as /init in QEMU, "fs=", "opts=",
 * "seed=" and "secs=" on the kernel command line. Prints "PC END bad=0 cuts=N" at the end.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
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
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/dm-ioctl.h>
#include <linux/falloc.h>
#include <linux/loop.h>

#define SIZE	(64u << 20)
#define FILES	6
#define VERS	10
#define CAP	(100 * 1024)
#define WRITES	4096
#define LOGSZ	(64u << 20)
#define B	4096u

/* include/uapi/linux/dm-user.h */
struct msg { uint64_t seq, type, flags, sector, len; uint8_t buf[]; };
enum { REQ_READ, REQ_WRITE, REQ_FLUSH, REQ_DISCARD, REQ_ZERO = 6 };
#define F_FUA 0x200
#define F_PREFLUSH 0x400

/* the file that is only changed with F2FS atomic writes, as SQLite does: all of a change or nothing */
#define ATOMIC 3
#define F2FS_IOC(n) _IO(0xf5, n)

struct ver { uint32_t size; uint8_t d[CAP]; };
struct file { int n, synced; struct ver v[VERS]; char what[VERS][60]; };

struct shared {
	volatile int disk_lock, exp_lock, stop;
	volatile long bad, writes, flushes, fuas, syncs;
	/* writes since the last flush */
	uint32_t nw, used;
	struct { uint32_t block, n, at; } w[WRITES];
	struct file f[FILES];
};

static struct shared *sh, *snap;
static uint8_t *live, *safe, *wlog, *cut;
static char fs[16] = "f2fs", opts[256];
static uint64_t rs;

static void say(const char *fmt, ...)
{
	char b[400]; va_list a; int fd, n;

	va_start(a, fmt); n = vsnprintf(b, sizeof(b), fmt, a); va_end(a);
	fd = open("/dev/kmsg", O_WRONLY); (void)!write(fd, b, n); close(fd);
}
#define BAD(...) do { __sync_fetch_and_add(&sh->bad, 1); say("PC BAD " __VA_ARGS__); } while (0)

static uint32_t rnd(uint32_t n)
{
	rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
	return n ? (uint32_t)(rs >> 11) % n : 0;
}
static void seed(uint64_t s) { rs = s * 0x9e3779b97f4a7c15ull | 1; for (int i = 0; i < 8; i++) rnd(1); }
static void lock(volatile int *l) { while (__sync_lock_test_and_set(l, 1)) sched_yield(); }
static void unlock(volatile int *l) { __sync_lock_release(l); }
static void put(const char *p, const char *v) { int fd = open(p, O_WRONLY); (void)!write(fd, v, strlen(v)); close(fd); }
static void *mem(size_t n) { void *p = mmap(0, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0); if (p == MAP_FAILED) { say("PC BAD memory\n"); exit(1); } return p; }

static dev_t number(const char *path)
{
	char b[32] = ""; int f = open(path, O_RDONLY), x = 0, y = 0;

	(void)!read(f, b, 31); close(f); sscanf(b, "%d:%d", &x, &y);
	return makedev(x, y);
}

/* ---- the disk ---- */
static void make_safe(void)
{
	for (uint32_t i = 0; i < sh->nw; i++) memcpy(safe + sh->w[i].block * 512ul, wlog + sh->w[i].at, sh->w[i].n);
	sh->nw = sh->used = 0;
}

static int whole(int f, void *b, size_t l, int out)
{
	for (ssize_t r; l; b = (char *)b + r, l -= r) if ((r = out ? write(f, b, l) : read(f, b, l)) <= 0) return -1;
	return 0;
}

static void disk(void)
{
	static struct { struct msg m; uint8_t d[1 << 20]; } r; int f = open("/dev/udisk", O_RDWR);

	if (f < 0) BAD("disk open %d\n", errno);
	while (!whole(f, &r.m, sizeof(r.m), 0)) {
		uint64_t o = r.m.sector * 512, l = r.m.len, back = 0;

		if (l > sizeof(r.d) && r.m.type < REQ_FLUSH) { BAD("request of %lu\n", (long)l); break; }
		if (r.m.type == REQ_WRITE && whole(f, r.d, l, 0)) break;
		if (r.m.type == REQ_WRITE && !l && r.m.flags & F_PREFLUSH) r.m.type = REQ_FLUSH;	/* how device mapper sends it */
		lock(&sh->disk_lock);
		switch (r.m.type) {
		case REQ_READ: memcpy(r.d, live + o, l); back = l; break;
		case REQ_ZERO: case REQ_DISCARD: break;		/* the old data stays, as on any disk that ignores it */
		case REQ_FLUSH: make_safe(); sh->flushes++; break;
		case REQ_WRITE:
			sh->writes++;
			memcpy(live + o, r.d, l);
			if (sh->nw == WRITES || sh->used + l > LOGSZ) make_safe();
			sh->w[sh->nw].block = r.m.sector; sh->w[sh->nw].n = l; sh->w[sh->nw].at = sh->used; memcpy(wlog + sh->used, r.d, l);
			sh->nw++; sh->used += l;
			/* an older write to the same place must not come after it */
			if (r.m.flags & F_FUA) {
				sh->fuas++;
				for (uint32_t i = 0; i + 1 < sh->nw; i++)
					if (sh->w[i].block * 512ul < o + l && sh->w[i].block * 512ul + sh->w[i].n > o) { make_safe(); break; }
				if (sh->nw) { memcpy(safe + o, r.d, l); sh->nw--; sh->used -= l; }
			}
			break;
		default: BAD("request type %lu\n", (long)r.m.type);
		}
		unlock(&sh->disk_lock);
		r.m.type = r.m.type == REQ_ZERO || r.m.type == REQ_DISCARD ? 2 : 0;	/* "unsupported" or "done" */
		if (whole(f, &r, sizeof(r.m) + back, 1)) break;
	}
	exit(0);
}

/* ---- the user of the files ---- */
static struct ver *next_version(struct file *f, const char *fmt, ...)
{
	struct ver *o, *v; va_list a;

	lock(&sh->exp_lock);
	o = &f->v[f->n - 1]; v = &f->v[f->n]; v->size = o->size; memcpy(v->d, o->d, CAP);
	va_start(a, fmt); vsnprintf(f->what[f->n], 60, fmt, a); va_end(a);
	return v;
}
static void ready(struct file *f) { f->n++; unlock(&sh->exp_lock); }

static void is_safe(struct file *f)	/* only the last version may be found from now on */
{
	lock(&sh->exp_lock);
	if (f->n > 1) { memmove(&f->v[0], &f->v[f->n - 1], sizeof(f->v[0])); memcpy(f->what[0], f->what[f->n - 1], 60); }
	f->n = 1; f->synced = 1; sh->syncs++;
	unlock(&sh->exp_lock);
}

static void user(void)
{
	static uint8_t b[CAP]; char p[32], q[32]; int fd;

	while (!sh->stop) {
		static int renamed[FILES]; int i = rnd(FILES), k = rnd(12), r = 0; struct file *f = &sh->f[i]; uint32_t cap = (uint32_t[]){ 100, 3000, 20000, 60000, CAP, CAP }[i], size = f->v[f->n - 1].size, o, n;
		struct ver *v;

		snprintf(p, 32, "/mnt/f%d", i); snprintf(q, 32, "/mnt/t%d", i);
		o = rnd(rnd(3) ? size + 1 : cap); n = 1 + rnd(rnd(3) ? cap / 8 + 1 : cap); if (o + n > cap) n = cap - o; if (!n) continue;
		for (uint32_t j = 0; j < n; j++) b[j] = 1 + rnd(255);
		if (f->n == VERS) k = 11;
		fd = open(p, O_RDWR);
		if (fd < 0) { BAD("open %s: %d\n", p, errno); return; }
		if (i == ATOMIC && !strcmp(fs, "f2fs")) {
			if (ioctl(fd, F2FS_IOC(1))) { BAD("atomic start %d\n", errno); return; }
			k = 1 + rnd(6);
			v = next_version(f, "atomic, %d writes (size %u)", k, size);
			for (int j = 0; j < k; j++) {
				o = rnd(cap - 100); n = 1 + rnd(rnd(2) ? 100 : cap - o);
				for (uint32_t x = 0; x < n; x++) b[x] = 1 + rnd(255);
				memcpy(v->d + o, b, n); if (o + n > v->size) v->size = o + n;
				r |= pwrite(fd, b, n, o) != n;
			}
			ready(f);
			if (!rnd(6)) {	/* given up: as if it had never been */
				r |= ioctl(fd, F2FS_IOC(5)); lock(&sh->exp_lock); f->n--; unlock(&sh->exp_lock);
			} else r |= ioctl(fd, F2FS_IOC(2));
			if (!r) { fsync(fd); is_safe(f); }
			{ static uint8_t c[CAP]; ssize_t l = pread(fd, c, CAP, 0); v = &f->v[0]; if (l != v->size || memcmp(c, v->d, l)) BAD("%s is wrong without a cut: %zd of %u\n", p, l, v->size); }
			k = -1;
		}
		switch (k) {
		case 0 ... 4:
			v = next_version(f, "write %u+%u (size %u)", o, n, size);
			memcpy(v->d + o, b, n); if (o + n > v->size) v->size = o + n; ready(f);
			r = pwrite(fd, b, n, o) != n;
			break;
		case 5:
			v = next_version(f, "truncate %u (size %u)", o, size);
			if (o < v->size) memset(v->d + o, 0, v->size - o);
			v->size = o; ready(f);
			r = ftruncate(fd, o);
			break;
		case 6:
			if (!strcmp(fs, "vfat") || !strcmp(fs, "exfat")) break;
			v = next_version(f, "hole %u+%u (size %u)", o, n, size);
			memset(v->d + o, 0, n); ready(f);
			r = fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, o, n);
			break;
		case 7: case 8: {	/* a new file takes the place of the old one, the way apps save */
			int t = open(q, O_RDWR | O_CREAT | O_TRUNC, 0644);

			if (t < 0 || write(t, b, n) != n || fsync(t)) { BAD("new file %s: %d\n", q, errno); return; }
			close(t);
			v = next_version(f, "new file of %u", n); memset(v->d, 0, CAP); memcpy(v->d, b, n); v->size = n; ready(f);
			r = rename(q, p); renamed[i] = 1;
			break;
		}
		case 9: sync_file_range(fd, 0, 0, SYNC_FILE_RANGE_WRITE); break;	/* writes without a flush */
		case 10: if (rnd(4)) break; sync(); lock(&sh->exp_lock); unlock(&sh->exp_lock); for (int j = 0; j < FILES; j++) is_safe(&sh->f[j]); break;
		case 11:
			r = rnd(2) || renamed[i] ? fsync(fd) : fdatasync(fd);	/* fdatasync() promises nothing for a new name */
			renamed[i] = 0;
			if (strstr(fs, "fat")) { int d = open("/mnt", O_RDONLY); r |= fsync(d); close(d); }	/* they do not keep a new name otherwise */
			if (!r) is_safe(f);
			break;
		}
		if (r) { BAD("%s: %s failed, errno %d\n", p, f->what[f->n - 1], errno); return; }
		close(fd);
	}
}

/* ---- the power cut ---- */
static void power_cut(int nr)
{
	static uint8_t got[CAP]; int how = rnd(5), r, kept = 0, all = 0; char p[32];

	lock(&sh->exp_lock); lock(&sh->disk_lock);
	memcpy(cut, safe, SIZE); memcpy(snap, sh, sizeof(*sh));
	for (uint32_t i = 0; i < sh->nw; i++)
		for (uint32_t o = 0, c; o < sh->w[i].n; o += c, all++) {
			c = B - (sh->w[i].block * 512 + o) % B; if (c > sh->w[i].n - o) c = sh->w[i].n - o;
			/* none, all, up to some point, or any of them */
			if (how == 0 || (how == 2 && i > sh->nw * (nr % 8) / 8) || (how > 2 && rnd(2))) continue;
			memcpy(cut + sh->w[i].block * 512ul + o, wlog + sh->w[i].at + o, c); kept++;
		}
	unlock(&sh->disk_lock); unlock(&sh->exp_lock);

	mkdir("/cut", 0755);
	if (mount("/dev/loop0", "/cut", fs, 0, opts)) { BAD("cut %d (kind %d, kept %d of %d): no mount, errno %d\n", nr, how, kept, all, errno); return; }
	for (int i = 0; i < FILES; i++) {
		struct file *f = &snap->f[i]; struct stat st; int fd, n = f->n, ok = 0; uint32_t at = 0; ssize_t l;

		if (!f->synced || (strstr(fs, "fat") && n > 1)) continue;	/* without a journal nothing is promised for a file that changes */
		snprintf(p, 32, "/cut/f%d", i); fd = open(p, O_RDONLY);
		if (fd < 0) { BAD("cut %d: %s is gone, errno %d\n", nr, p, errno); goto tell; }
		fstat(fd, &st); l = pread(fd, got, CAP, 0); close(fd);
		if (l != st.st_size) { BAD("cut %d: %s: read %zd of %ld, errno %d\n", nr, p, l, (long)st.st_size, errno); goto tell; }
		if (n == 1 && st.st_size != f->v[0].size) { BAD("cut %d: %s: size %ld, not %u\n", nr, p, (long)st.st_size, f->v[0].size); goto tell; }
		if (i == ATOMIC && !strcmp(fs, "f2fs")) {
			for (ok = 0; ok < n && (st.st_size != f->v[ok].size || memcmp(got, f->v[ok].d, l)); ok++) ;
			if (ok < n) continue;
			BAD("cut %d: %s is neither the old nor the new state, size %ld\n", nr, p, (long)st.st_size);
			for (int j = 0; j < n; j++) for (uint32_t x = 0, y; x < l; x = y) {
				for (y = x; y < l && got[y] == f->v[j].d[y]; y++) ;
				if ((x = y) == l) break;
				for (; y < l && got[y] != f->v[j].d[y]; y++) ;
				if (y - x > 20) say("PC   against state %d: %u to %u differ, %02x %02x not %02x %02x\n", j, x, y, got[x], got[x + 1], f->v[j].d[x], f->v[j].d[x + 1]);
			}
			goto tell;
		}
		/* its index can reach the disk before its data while fsync runs, except in strict mode */
		if (n > 1 && how > 2 && !strcmp(fs, "f2fs") && !strstr(opts, "strict")) continue;
		/* a mixture of the versions since the last fsync is fine, so look at each byte */
		for (at = 0; at < l; at++) {
			for (ok = 0; ok < n && (at < f->v[ok].size ? f->v[ok].d[at] : 0) != got[at]; ok++) ;
			if (ok == n && got[at]) break;
			if (ok == n && n == 1) break;
		}
		if (at == l) continue;
		BAD("cut %d: %s (size %ld): byte %u is %02x\n", nr, p, (long)st.st_size, at, got[at]);
tell:
		say("PC   kind %d, kept %d of %d blocks\n", how, kept, all);
		for (int j = 0; j < n; j++) say("PC   %s, size %u, byte %02x\n", f->what[j], f->v[j].size, f->v[j].d[at < CAP ? at : 0]);
	}
	if (strstr(fs, "fat")) goto out;
	r = open("/cut/new", O_RDWR | O_CREAT, 0644); if (r < 0 || write(r, got, 5000) != 5000 || fsync(r)) BAD("cut %d: write after it, errno %d\n", nr, errno);
	close(r);
out:
	if (umount("/cut")) BAD("umount %d\n", errno);
}

int main(void)
{
	static union { struct dm_ioctl d; char raw[4096]; } u; struct dm_target_spec *t = (void *)(u.raw + sizeof(u.d));
	char b[2048] = "", *p; unsigned long secs = 60, sd = 1; int fd, ctl, l, cuts = 0, pd, pu, st; time_t end;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/mnt", 0755); mkdir("/tmp", 0755);
	mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); mount("t", "/tmp", "tmpfs", 0, 0);
	put("/proc/sys/kernel/printk_devkmsg", "on");
	put("/proc/sys/vm/dirty_writeback_centisecs", "50"); put("/proc/sys/vm/dirty_expire_centisecs", "100");
	fd = open("/proc/cmdline", O_RDONLY); (void)!read(fd, b, sizeof(b) - 1); close(fd);
	if ((p = strstr(b, " fs="))) sscanf(p, " fs=%15s", fs);
	if ((p = strstr(b, " opts="))) sscanf(p, " opts=%255[^ \n]", opts);
	if ((p = strstr(b, " secs="))) secs = strtoul(p + 6, 0, 10);
	if ((p = strstr(b, " seed="))) sd = strtoul(p + 6, 0, 10);

	sh = mem(sizeof(*sh)); snap = mem(sizeof(*sh)); live = mem(SIZE); safe = mem(SIZE); wlog = mem(LOGSZ + (1 << 20));
	fd = open("/disk", O_RDONLY); for (size_t o = 0; o < SIZE; o += st) if ((st = read(fd, live + o, SIZE - o)) <= 0) break;
	close(fd); unlink("/disk"); memcpy(safe, live, SIZE);
	l = open("/tmp/cut", O_RDWR | O_CREAT, 0600); (void)!ftruncate(l, SIZE); cut = mmap(0, SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, l, 0);
	mknod("/dev/loop0", S_IFBLK | 0600, makedev(7, 0)); fd = open("/dev/loop0", O_RDWR); if (ioctl(fd, LOOP_SET_FD, l)) BAD("loop %d\n", errno);
	close(fd);	/* an open device keeps its cache from one cut to the next */

	mknod("/dev/dmc", S_IFCHR | 0600, number("/sys/class/misc/device-mapper/dev")); ctl = open("/dev/dmc", O_RDWR);
#define DM(cmd) ({ u.d.version[0] = 4; u.d.data_size = sizeof(u); u.d.data_start = sizeof(u.d); strcpy(u.d.name, "x"); ioctl(ctl, cmd, &u); })
	if (DM(DM_DEV_CREATE)) BAD("dm %d\n", errno);
	memset(&u, 0, sizeof(u)); u.d.target_count = 1; t->length = SIZE / 512; strcpy(t->target_type, "user"); sprintf((char *)(t + 1), "0 %u disk", SIZE / 512);
	if (DM(DM_TABLE_LOAD)) BAD("dm table %d\n", errno);
	memset(&u, 0, sizeof(u)); if (DM(DM_DEV_SUSPEND)) BAD("dm resume %d\n", errno);
	mknod("/dev/x", S_IFBLK | 0600, u.d.dev); mknod("/dev/udisk", S_IFCHR | 0600, number("/sys/class/misc/dm-user!disk/dev"));
	if (!(pd = fork())) disk();
	usleep(300000);
	if (mount("/dev/x", "/mnt", fs, 0, opts)) { BAD("no mount: %d\n", errno); goto out; }
	for (int i = 0; i < FILES; i++) {
		char n[32]; snprintf(n, 32, "/mnt/f%d", i); fd = open(n, O_RDWR | O_CREAT, 0644); (void)!write(fd, "start", 5); fsync(fd); close(fd);
		sh->f[i].n = 1; sh->f[i].v[0].size = 5; memcpy(sh->f[i].v[0].d, "start", 5); strcpy(sh->f[i].what[0], "start");
	}
	sync(); for (int i = 0; i < FILES; i++) sh->f[i].synced = 1;
	if (!strstr(fs, "fat")) {	/* a hole that goes past the end must not make the file longer */
		struct ver *v = &sh->f[2].v[0];

		memset(v->d, 'h', 9080); memset(v->d + 9080, 0, CAP - 9080); v->size = 12358; strcpy(sh->f[2].what[0], "hole past the end");
		fd = open("/mnt/f2", O_RDWR); (void)!pwrite(fd, v->d, v->size, 0);
		if (fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, 9080, 8207) || fsync(fd)) BAD("hole %d\n", errno);
		close(fd); power_cut(cuts++);
	}
	if (!(pu = fork())) { seed(sd); user(); exit(0); }
	seed(sd + 1000003);
	for (end = time(0) + secs; time(0) < end && sh->bad < 5; cuts++) { usleep(rnd(rnd(2) ? 30000 : 600000)); power_cut(cuts); }
	sh->stop = 1; waitpid(pu, &st, 0);
	if (umount("/mnt")) BAD("last umount %d\n", errno);
out:
	say("PC END bad=%ld cuts=%d syncs=%ld writes=%ld flushes=%ld fua=%ld\n", sh->bad, cuts, sh->syncs, sh->writes, sh->flushes, sh->fuas);
	sleep(1); reboot(RB_POWER_OFF);
	return 0;
}
