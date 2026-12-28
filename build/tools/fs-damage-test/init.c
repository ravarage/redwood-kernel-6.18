// SPDX-License-Identifier: GPL-2.0
/*
 * Damage a small image of F2FS, exFAT, FAT, ext4 or EROFS ("fs=" on the command line), mount it, use everything in it, write to it and unmount it, again and again. The kernel may
 * refuse whatever it likes, but must not crash, hang or touch memory that is not its own. Every round depends on its
 * number only, so "seed=N rounds=1" on the command line repeats round N.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/loop.h>
#include <poll.h>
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
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>

#define BLK		4096
#define MAGIC		0xF2F52010
#define F2FS_IOC(n)	_IO(0xf5, n)
#define IOC_GC		_IOW(0xf5, 6, uint32_t)
#define IOC_GC_RANGE	_IOW(0xf5, 11, uint64_t[3])
#define IOC_DEFRAG	_IOWR(0xf5, 8, uint64_t[2])
#define IOC_PRECACHE	_IO(0xf5, 15)

static int kmsg, lofd, img;
static uint8_t *clean, *dirty;	/* the good image and the mapped file below the loop device */
static size_t nblk;
static uint32_t *used, nused, cp, sit, nat, ssa, mainb;
static uint64_t rs;
static char fs[16] = "f2fs";
static int f2;

static void say(const char *f, ...)
{
	char b[300]; va_list a;

	va_start(a, f); vsnprintf(b, sizeof(b), f, a); va_end(a);
	if (write(kmsg, b, strlen(b)) < 0) _exit(1);
}

static uint32_t rnd(uint32_t n)
{
	rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
	return n ? (rs >> 20) % n : 0;
}

static uint32_t crc(uint32_t c, const uint8_t *p, size_t n)
{
	while (n--) {
		c ^= *p++;
		for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0);
	}
	return c;
}

static uint32_t le(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

/* give a changed checkpoint a right checksum again, in its first and its last block */
static void cp_fix(uint32_t b)
{
	uint8_t *p = dirty + (size_t)b * BLK;
	uint32_t off = le(p + 164), n = le(p + 136), c;	/* checksum_offset, cp_pack_total_block_count */

	if (off < 192 || off > BLK - 4 || off & 3) { off = BLK - 4; memcpy(p + 164, &off, 4); }
	c = crc(MAGIC, p, off);
	if (off < BLK - 4) c = crc(c, p + off + 4, BLK - off - 4);
	memcpy(p + off, &c, 4);
	if (n > 1 && n < 512) memcpy(p + (size_t)(n - 1) * BLK, p, BLK);
}

static uint32_t odd(void)
{
	static const uint32_t v[] = { 0, 1, 2, 3, 0x7f, 0xff, 0x100, 0x1ff, 0x200, 0x3ff, 0xfff, 0x1000, 0xffff, 0x10000, 0x7fffffff,
		0x80000000, 0xfffffffe, 0xffffffff };
	uint32_t k = rnd(12);

	if (k < 6) return v[rnd(sizeof(v) / sizeof(*v))];
	if (k < 9) return used[rnd(nused)];		/* the address of another block */
	if (k < 11) return rnd(700);			/* a node number */
	return rnd(0);
}

/* exFAT has a checksum on its first sectors and one on every set of entries of a file */
static void exfat_fix(uint32_t b)
{
	uint8_t *p = dirty + (size_t)b * BLK;

	if (b < 3) {
		uint32_t c = 0;

		for (int i = 0; i < 11 * 512; i++) if (i != 106 && i != 107 && i != 112) c = (c << 31 | c >> 1) + dirty[i];
		for (int i = 0; i < 512; i += 4) memcpy(dirty + 11 * 512 + i, &c, 4);
		return;
	}
	for (int o = 0; o + 64 <= BLK; o += 32) {
		int n = p[o + 1] + 1; uint16_t c = 0;

		if (p[o] != 0x85 || p[o + 32] != 0xc0 || o + n * 32 > BLK) continue;
		for (int i = 0; i < n * 32; i++) if (i != 2 && i != 3) c = (uint16_t)(c << 15 | c >> 1) + p[o + i];
		memcpy(p + o + 2, &c, 2);
	}
}

/* the other file systems: mostly the first blocks and the blocks that hold little data, which are tables and folders */
static void damage_any(void)
{
	int n = 1 + rnd(rnd(3) ? 3 : 12);

	while (n--) {
		uint32_t b = rnd(3) ? used[rnd(rnd(2) ? nused : nused / 12 + 1)] : used[rnd(nused < 6 ? nused : 6)], o; uint8_t *p = dirty + (size_t)b * BLK;

		o = !b ? rnd(3) ? rnd(120) : 1024 + rnd(256) : rnd(BLK);
		if (rnd(4)) for (int i = 0; i < 40 && !p[o]; i++) o = !b ? rnd(1300) : rnd(BLK);	/* prefer bytes that mean something */
		switch (rnd(6)) {
		case 0: p[o] ^= 1 << rnd(8); break;
		case 1: p[o] = rnd(256); break;
		case 2: { uint32_t v = odd(); memcpy(p + (o & ~3), &v, 4); break; }
		case 3: { uint16_t v = odd(); memcpy(p + (o & ~1), &v, 2); break; }
		case 4: { uint32_t v = le(p + (o & ~3)) + rnd(5) - 2; memcpy(p + (o & ~3), &v, 4); break; }
		case 5: if (b > 2 && !rnd(3)) memcpy(p, dirty + (size_t)used[rnd(nused)] * BLK, BLK); else p[o] = 0xff; break;
		}
		if (!strcmp(fs, "exfat") && rnd(16)) exfat_fix(b);
	}
}

static void damage(void)
{
	int n = 1 + rnd(rnd(3) ? 3 : 12);

	if (!f2) { damage_any(); return; }

	while (n--) {
		uint32_t b, o; uint8_t *p; int incp;

		switch (rnd(8)) {
		case 0: b = cp + 512 * rnd(2); break;				/* checkpoint */
		case 1: b = cp + 512 * rnd(2) + rnd(8); break;			/* orphans and summaries */
		case 2: b = sit + rnd(4) + 512 * rnd(2); break;
		case 3: b = nat + rnd(4) + 512 * rnd(2); break;
		case 4: b = ssa + rnd(24); break;
		default: b = used[rnd(nused)]; break;				/* nodes, folders, data */
		}
		if (b < 2 || b >= nblk) continue;
		p = dirty + (size_t)b * BLK;
		incp = b == cp || b == cp + 512;
		/* the start of a block and its end hold most of the fields */
		o = incp ? rnd(rnd(4) ? 200 : 700) : rnd(3) ? rnd(420) : rnd(3) ? BLK - 1 - rnd(48) : rnd(BLK);
		switch (rnd(6)) {
		case 0: p[o] ^= 1 << rnd(8); break;
		case 1: p[o] = rnd(256); break;
		case 2: case 3: { uint32_t v = odd(); memcpy(p + (o & ~3), &v, 4); break; }
		case 4: { uint32_t v = le(p + (o & ~3)) + rnd(5) - 2; memcpy(p + (o & ~3), &v, 4); break; }
		case 5: if (!incp && !rnd(3)) memcpy(p, dirty + (size_t)used[rnd(nused)] * BLK, BLK); else p[o] = 0xff; break;
		}
		if (incp && rnd(16)) cp_fix(b);
	}
}

static char buf[1 << 17];

static void walk(const char *path, int depth, int *left)
{
	DIR *d = opendir(path);
	struct dirent *e;

	if (!d) return;
	while (*left > 0 && (e = readdir(d))) {
		char p[4096]; struct stat st; int fd;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (snprintf(p, sizeof(p), "%s/%s", path, e->d_name) >= (int)sizeof(p)) continue;
		--*left;
		if (listxattr(p, buf, sizeof(buf)) > 0) getxattr(p, buf, buf + 4096, 65536);
		if (lstat(p, &st)) continue;
		if (S_ISLNK(st.st_mode)) { if (readlink(p, buf, sizeof(buf)) < 0) continue; }
		else if (S_ISDIR(st.st_mode)) { if (depth < 6) walk(p, depth + 1, left); }
		else if (S_ISREG(st.st_mode) && (fd = open(p, O_RDONLY | O_NONBLOCK)) >= 0) {
			off_t o = 0;

			for (int i = 0; i < 12 && pread(fd, buf, sizeof(buf), o) > 0; i++) o += sizeof(buf);
			if (st.st_size > BLK) (void)!pread(fd, buf, BLK, st.st_size - BLK);
			lseek(fd, 1, SEEK_DATA); lseek(fd, 1, SEEK_HOLE); ioctl(fd, IOC_PRECACHE);
			close(fd);
		}
	}
	closedir(d);
}

static void change(void)
{
	char p[100]; int fd, dfd = open("/mnt", O_RDONLY | O_DIRECTORY);

	memset(buf, 'n', sizeof(buf));
	for (int i = 0; i < 24; i++) {
		uint32_t f = rnd(3) ? rnd(60) : 900 + rnd(20), one = 1; uint64_t r[3] = { sizeof(r), 0, 0 };

		snprintf(p, sizeof(p), rnd(4) ? "/mnt/d%u/f%u" : "/mnt/big%u", f % 4, f);
		switch (rnd(13)) {
		case 0: unlink(p); break;
		case 1: (void)!truncate(p, rnd(300000)); break;
		case 2: { char q[100]; snprintf(q, sizeof(q), "/mnt/d%u/r%d", rnd(4), i); (void)!rename(p, q); break; }
		case 3: { char q[100]; snprintf(q, sizeof(q), "/mnt/d%u/l%d", rnd(4), i); (void)!link(p, q); break; }
		case 4: setxattr(p, "user.new", buf, rnd(3000), 0); break;
		case 5: { char q[100]; snprintf(q, sizeof(q), "/mnt/d%u/new%d", rnd(4), i); mkdir(q, 0755); break; }
		case 6: ioctl(dfd, IOC_GC, &one); break;
		case 7: r[1] = mainb + rnd(2048); r[2] = 512; r[0] = 1; ioctl(dfd, IOC_GC_RANGE, r); break;
		case 8: sync(); break;
		default:
			if ((fd = open(p, O_RDWR | O_CREAT | O_NONBLOCK, 0644)) < 0) break;
			(void)!pwrite(fd, buf, 1 + rnd(60000), rnd(4) ? rnd(200000) : rnd(1 << 30));
			if (!rnd(3)) fallocate(fd, rnd(4), rnd(100000), 1 + rnd(200000));
			if (!rnd(4)) { ioctl(fd, F2FS_IOC(1)); (void)!pwrite(fd, buf, 9000, 100); ioctl(fd, F2FS_IOC(2)); }
			if (!rnd(4)) { r[0] = 0; r[1] = 1 << 20; ioctl(fd, IOC_DEFRAG, r); }
			if (!rnd(2)) fsync(fd);
			close(fd);
		}
	}
	close(dfd);
}

/* what a good image holds: small, middle and large files, a hole, links, attributes, a large folder */
static void fill(void)
{
	char p[100], q[100]; int fd;

	memset(buf, 'g', sizeof(buf));
	for (int i = 0; i < 4; i++) { snprintf(p, sizeof(p), "/mnt/d%d", i); mkdir(p, 0755); }
	for (int i = 0; i < 60; i++) {
		snprintf(p, sizeof(p), "/mnt/d%d/f%d", i % 4, i);
		if ((fd = open(p, O_RDWR | O_CREAT, 0644)) < 0) continue;
		(void)!write(fd, buf, i % 3 ? i * 50 : i * 2000);
		if (!(i % 5)) fsetxattr(fd, "user.a", buf, i * 40, 0);
		close(fd);
		snprintf(q, sizeof(q), "/mnt/d%d/s%d", i % 4, i);
		if (!(i % 7)) (void)!symlink(p, q);
		if (!(i % 11)) (void)!link(p, strcat(q, "h"));
	}
	for (int i = 0; i < 4; i++) {
		snprintf(p, sizeof(p), "/mnt/big%d", i);
		if ((fd = open(p, O_RDWR | O_CREAT, 0644)) < 0) continue;
		for (int j = 0; j < 12; j++) (void)!pwrite(fd, buf, 20000, (off_t)j * (i + 1) * 3000000);
		close(fd);
	}
	mkdir("/mnt/many", 0755);
	for (int i = 0; i < 500; i++) { snprintf(p, sizeof(p), "/mnt/many/a_name_of_some_length_%d", i); close(open(p, O_CREAT | O_WRONLY, 0644)); }
	sync();
}

/* ext4 keeps small files in the inode: grow one, and look at what it held and at a write after that, now and after a mount */
static int inline_check(void)
{
	static const char *how[] = { "truncate", "fallocate", "ftruncate", "read and truncate", "hole", "far write" };
	char p[32], b[32]; int bad = 0;

	for (int k = 0; k < 6; k++) { snprintf(p, sizeof(p), "/mnt/in%d", k); int fd = open(p, O_RDWR | O_CREAT, 0644); (void)!write(fd, "hello inline", 12); close(fd); }
	for (int pass = 0; pass < 2; pass++) {
		if (umount("/mnt") || mount("/dev/loop0", "/mnt", fs, 0, "")) return 1;
		for (int k = 0; k < 6; k++) {
			int fd;

			snprintf(p, sizeof(p), "/mnt/in%d", k);
			if (!pass) {
				if (k == 3) { fd = open(p, O_RDONLY); (void)!read(fd, b, 12); close(fd); }
				if (k == 0 || k == 3) (void)!truncate(p, 100000);
				fd = open(p, O_RDWR);
				if (k == 1) fallocate(fd, 0, 0, 100000);
				if (k == 2) (void)!ftruncate(fd, 100000);
				if (k == 4) fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, 50, 100);
				if (k == 5) (void)!pwrite(fd, "x", 1, 90000);
				close(fd);
			}
			memset(b, 0, sizeof(b)); fd = open(p, O_RDONLY); (void)!read(fd, b, 21); close(fd);
			if (memcmp(b, "hello inline", 12)) { bad++; say("FD BAD inline data gone %s: %s\n", pass ? "after a mount" : "at once", how[k]); }
			if (pass && b[20] != 'y') { bad++; say("FD BAD later write gone: %s\n", how[k]); }
			if (!pass) { fd = open(p, O_RDWR); (void)!pwrite(fd, "y", 1, 20); close(fd); }
		}
	}
	return bad;
}

static int go(int data)
{
	static const char *opt[] = { "", "nodiscard,noinline_dentry", "gc_merge,checkpoint_merge,atgc", "fsync_mode=strict,noinline_data", "disable_roll_forward",
		"norecovery", "errors=remount-ro", "errors=continue,age_extent_cache" };
	int o = data ? rnd(8) : 0, r;

	if (!f2) return mount("/dev/loop0", "/mnt", fs, !strcmp(fs, "erofs") || (data && !rnd(8)) ? MS_RDONLY : 0,
			      !strcmp(fs, "ext4") && data && rnd(2) ? "errors=continue" : "") ? -errno : 0;
	r = mount("/dev/loop0", "/mnt", "f2fs", o == 5 || (data && !rnd(10)) ? MS_RDONLY : 0, opt[o]);
	return r ? -errno : 0;
}

/* a child does it: a round that takes minutes has met an endless loop */
static int child(void (*fn)(void), int secs)
{
	pid_t p = fork(); int st;

	if (!p) { fn(); _exit(0); }
	for (int i = 0; i < secs * 100; i++) {
		if (waitpid(p, &st, WNOHANG) == p) return WIFEXITED(st) ? 0 : 1;
		usleep(10000);
	}
	kill(p, SIGKILL); usleep(500000);
	return waitpid(p, &st, WNOHANG) == p ? 2 : 3;
}

static void use(void)
{
	int left = 700, r = go(1);

	if (r) _exit(0);
	walk("/mnt", 0, &left);
	change();
	left = 200; walk("/mnt", 0, &left);
	if (umount("/mnt")) umount2("/mnt", MNT_DETACH);
	_exit(0);
}

static long arg(const char *n, long def)
{
	char b[2048]; int fd = open("/proc/cmdline", O_RDONLY); ssize_t l = read(fd, b, sizeof(b) - 1); char *p;

	close(fd); b[l > 0 ? l : 0] = 0; p = strstr(b, n);
	return p ? atol(p + strlen(n)) : def;
}

int main(void)
{
	struct stat st; long n = 0, seed, rounds, secs, bad = 0, ok0; time_t t0; int fd;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/mnt", 0755); mkdir("/tmp", 0755);
	mount("proc", "/proc", "proc", 0, 0); mount("sys", "/sys", "sysfs", 0, 0); mount("tmp", "/tmp", "tmpfs", 0, "size=90%");
	kmsg = open("/dev/kmsg", O_WRONLY); mknod("/dev/loop0", S_IFBLK | 0600, makedev(7, 0));
	{ char b[2048] = "", *p; fd = open("/proc/cmdline", O_RDONLY); (void)!read(fd, b, sizeof(b) - 1); close(fd); if ((p = strstr(b, " fs="))) sscanf(p, " fs=%15s", fs); }
	f2 = !strcmp(fs, "f2fs"); seed = arg("seed=", 1); rounds = arg("rounds=", 1 << 30); secs = arg("secs=", 60);

	fd = open("/disk", O_RDONLY); img = open("/tmp/i", O_RDWR | O_CREAT, 0600); lofd = open("/dev/loop0", O_RDWR);
	if (fstat(fd, &st) || ftruncate(img, st.st_size)) { say("FD BAD no image\n"); goto out; }
	nblk = st.st_size / BLK; clean = malloc(st.st_size); used = malloc(nblk * 4);
	dirty = mmap(0, st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, img, 0);
	for (off_t o = 0; o < st.st_size; o += 1 << 20) if (pread(fd, clean, 1 << 20, o) != 1 << 20 || pwrite(img, clean, 1 << 20, o) < 0) { say("FD BAD copy\n"); goto out; }
	close(fd); unlink("/disk");
	if (ioctl(lofd, LOOP_SET_FD, img) || go(0)) { say("FD BAD first mount %d\n", errno); goto out; }
	if (!strcmp(fs, "ext4")) bad = inline_check();
	if (strcmp(fs, "erofs")) fill();
	if (umount("/mnt")) { say("FD BAD first umount %d\n", errno); goto out; }
	fsync(lofd); ioctl(lofd, BLKFLSBUF, 0);
	memcpy(clean, dirty, st.st_size);
	if (f2) cp = le(clean + 1024 + 76), sit = le(clean + 1024 + 80), nat = le(clean + 1024 + 84), ssa = le(clean + 1024 + 88), mainb = le(clean + 1024 + 92);
	for (size_t b = mainb; b < nblk; b++) for (int i = 0; i < BLK; i += 8) if (*(uint64_t *)(clean + b * BLK + i)) { used[nused++] = b; break; }
	say("FD layout cp %u sit %u nat %u ssa %u main %u used %u\n", cp, sit, nat, ssa, mainb, nused);
	if (!nused) goto out;

	ok0 = 0;
	for (t0 = time(0); n < rounds && time(0) - t0 < secs; n++, seed++) {
		int r;

		for (size_t b = 0; b < nblk; b++) if (memcmp(dirty + b * BLK, clean + b * BLK, BLK)) memcpy(dirty + b * BLK, clean + b * BLK, BLK);
		rs = seed * 0x9E3779B97F4A7C15ull | 1; rnd(0); rnd(0);
		damage();
		ioctl(lofd, BLKFLSBUF, 0);
		say("FD seed %ld\n", seed);
		r = child(use, 120);
		if (r >= 2) { bad++; say("FD BAD seed %ld takes for ever (%d)\n", seed, r); if (r == 3) break; }
		umount2("/mnt", MNT_DETACH);
		fd = open("/sys/block/loop0/stat", O_RDONLY);
		if (fd >= 0) { unsigned long a, b, c, d, w = 0; ssize_t l = read(fd, buf, 400); close(fd); if (l > 0) { buf[l] = 0; if (sscanf(buf, "%lu %lu %lu %lu %lu", &a, &b, &c, &d, &w) == 5) { static unsigned long lw; ok0 += w != lw; lw = w; } } }
	}
	say("FD END bad=%ld rounds=%ld written=%ld last=%ld\n", bad, n, ok0, seed - 1);
out:
	sleep(1); reboot(RB_POWER_OFF);
	return 0;
}
