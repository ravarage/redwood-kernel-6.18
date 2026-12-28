// SPDX-License-Identifier: GPL-2.0
/*
 * Change files at random in every way the system has, keep a copy of what they should hold in memory, and compare: at
 * once, after dropping the page cache and after a mount. Runs as /init in QEMU, "fs=", "opts=", "seed=", "secs=" and "enc=1" on the
 * kernel command line. Prints "FX END bad=0 ops=N" at the end.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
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
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <linux/falloc.h>
#include <linux/fscrypt.h>
#include <linux/loop.h>

#define FILES	6
#define MAX	(512 * 1024)
#define HIST	24

struct model {
	char name[32];
	int fd;
	uint32_t size, cap;		/* cap: small files stay small, so that they stay inside the inode */
	uint8_t *d;
	char hist[HIST][72];
	unsigned int nh;
};

static struct model m[FILES];
static uint8_t *buf;
static int enc;
static char fs[16] = "ext4", opts[256];
static uint64_t rs;
static int bad, nbad_ops;

static void say(const char *fmt, ...)
{
	char b[400]; va_list a; int fd, n;

	va_start(a, fmt); n = vsnprintf(b, sizeof(b), fmt, a); va_end(a);
	fd = open("/dev/kmsg", O_WRONLY); (void)!write(fd, b, n); close(fd);
}

static uint32_t rnd(uint32_t n)
{
	rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
	return n ? (uint32_t)(rs >> 11) % n : 0;
}

static void note(struct model *f, const char *fmt, ...)
{
	va_list a;

	va_start(a, fmt); vsnprintf(f->hist[f->nh++ % HIST], 72, fmt, a); va_end(a);
}

static void put(const char *p, const char *v) { int fd = open(p, O_WRONLY); (void)!write(fd, v, strlen(v)); close(fd); }

static void wrong(struct model *f, const char *when, uint32_t at, int is, int want)
{
	bad++;
	say("FX BAD %s %s: byte %u of %u is %02x, not %02x\n", f->name, when, at, f->size, is, want);
	for (unsigned int i = f->nh > HIST ? f->nh - HIST : 0; i < f->nh; i++) say("FX   %u %s\n", i, f->hist[i % HIST]);
}

static void compare(struct model *f, const char *when, const uint8_t *got, uint32_t o, uint32_t n)
{
	if (!memcmp(got, f->d + o, n)) return;
	for (uint32_t i = 0; i < n; i++) if (got[i] != f->d[o + i]) { wrong(f, when, o + i, got[i], f->d[o + i]); break; }
	memcpy(f->d + o, got, n);	/* report each fault once */
}

static void check(struct model *f, const char *when)
{
	struct stat st; ssize_t n;

	if (fstat(f->fd, &st)) return;
	if (st.st_size != f->size) { bad++; say("FX BAD %s %s: size %ld, not %u\n", f->name, when, (long)st.st_size, f->size); wrong(f, "history", 0, 0, 0); f->size = st.st_size; }
	n = pread(f->fd, buf, MAX, 0);
	if (n != f->size) { bad++; say("FX BAD %s %s: read %zd of %u, errno %d\n", f->name, when, n, f->size, errno); return; }
	compare(f, when, buf, 0, n);
}

static void openall(void)
{
	for (int i = 0; i < FILES; i++) {
		struct model *f = &m[i];

		f->fd = open(f->name, O_RDWR | O_CREAT, 0644);
		if (f->fd < 0) { bad++; say("FX BAD open %s: %d\n", f->name, errno); }
	}
}

/* enc=1: the files are in a folder with a key, like everything in /data of the phone. The key goes away with the mount. */
static int domount(void)
{
	struct { struct fscrypt_add_key_arg a; uint8_t raw[64]; } k = { .a.key_spec.type = FSCRYPT_KEY_SPEC_TYPE_IDENTIFIER, .a.raw_size = 64 };
	struct fscrypt_policy_v2 p = { .version = 2, .contents_encryption_mode = FSCRYPT_MODE_AES_256_XTS, .filenames_encryption_mode = FSCRYPT_MODE_AES_256_CTS, .flags = FSCRYPT_POLICY_FLAGS_PAD_32 };
	int fd, r;

	if (mount("/dev/loop0", "/mnt", fs, 0, opts)) return -1;
	if (!enc) return 0;
	for (int i = 0; i < 64; i++) k.raw[i] = i * 7 + 1;
	mkdir("/mnt/e", 0755); fd = open("/mnt/e", O_RDONLY);
	r = ioctl(fd, FS_IOC_ADD_ENCRYPTION_KEY, &k);
	if (!r) { memcpy(p.master_key_identifier, k.a.key_spec.u.identifier, 16); r = ioctl(fd, FS_IOC_SET_ENCRYPTION_POLICY, &p); }
	close(fd);
	return r;
}

static void remount(void)
{
	for (int i = 0; i < FILES; i++) close(m[i].fd);
	if (umount("/mnt")) { bad++; say("FX BAD umount %d\n", errno); }
	if (domount()) { say("FX BAD mount %d\n", errno); bad++; }
	openall();
	for (int i = 0; i < FILES; i++) { note(&m[i], "mount"); check(&m[i], "after a mount"); }
}

static void grow(struct model *f, uint32_t to)
{
	if (to > f->size) { memset(f->d + f->size, 0, to - f->size); f->size = to; }
}

static uint32_t rounded(uint32_t v) { return rnd(3) ? v : v & ~4095u; }

static void op(struct model *f)
{
	uint32_t o = rounded(rnd(rnd(3) ? f->size + 1 : f->cap)), n = rounded(1 + rnd(rnd(4) ? f->cap / 16 + 1 : f->cap / 2)), old = f->size;
	int k = rnd(24), r;

	if (!n) n = 1;
	if (o + n > f->cap) n = f->cap - o;
	if (!n) return;
	errno = 0;
	switch (k) {
	case 0 ... 5:	/* write: with a gap, by vector, past the end */
		for (uint32_t i = 0; i < n; i++) buf[i] = 1 + rnd(255);
		if (k == 5 && n > 1) { struct iovec v[2] = { { buf, n / 2 }, { buf + n / 2, n - n / 2 } }; r = pwritev(f->fd, v, 2, o); }
		else r = pwrite(f->fd, buf, n, o);
		note(f, "write %u+%u (size %u) = %d", o, n, old, r);
		if (r > 0) { grow(f, o + r); memcpy(f->d + o, buf, r); }
		break;
	case 6: case 7:
		r = pread(f->fd, buf, n, o);
		note(f, "read %u+%u = %d", o, n, r);
		if (r > 0 && o + r <= f->size) compare(f, "on read", buf, o, r);
		break;
	case 8: case 9:	/* by name as well: such a file was never opened for writing */
		if (k == 8) { if (rnd(3) == 0) { close(f->fd); r = truncate(f->name, o); f->fd = open(f->name, O_RDWR); } else r = truncate(f->name, o); }
		else r = ftruncate(f->fd, o);
		note(f, "%struncate %u (size %u) = %d", k == 8 ? "" : "f", o, old, r);
		if (!r) { grow(f, o); f->size = o; }
		break;
	case 10: case 11:
		r = fallocate(f->fd, k == 10 ? 0 : FALLOC_FL_KEEP_SIZE, o, n);
		note(f, "fallocate%s %u+%u (size %u) = %d", k == 10 ? "" : " keep", o, n, old, r ? -errno : 0);
		if (!r && k == 10) grow(f, o + n);
		break;
	case 12: case 13:
		r = fallocate(f->fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, o, n);
		note(f, "hole %u+%u (size %u) = %d", o, n, old, r ? -errno : 0);
		if (!r && o < f->size) memset(f->d + o, 0, (o + n > f->size ? f->size : o + n) - o);
		break;
	case 14:
		r = rnd(2);
		{ int keep = r; r = fallocate(f->fd, FALLOC_FL_ZERO_RANGE | (keep ? FALLOC_FL_KEEP_SIZE : 0), o, n);
		note(f, "zero%s %u+%u (size %u) = %d", keep ? " keep" : "", o, n, old, r ? -errno : 0);
		if (!r) { if (!keep) grow(f, o + n); if (o < f->size) memset(f->d + o, 0, (o + n > f->size ? f->size : o + n) - o); } }
		break;
	case 15:
		o &= ~4095u; n = (n + 4095) & ~4095u;
		if (o + n >= f->size) return;
		r = fallocate(f->fd, FALLOC_FL_COLLAPSE_RANGE, o, n);
		note(f, "collapse %u+%u (size %u) = %d", o, n, old, r ? -errno : 0);
		if (!r) { memmove(f->d + o, f->d + o + n, f->size - o - n); f->size -= n; }
		break;
	case 16:
		o &= ~4095u; n = (n + 4095) & ~4095u;
		if (o >= f->size || f->size + n > f->cap) return;
		r = fallocate(f->fd, FALLOC_FL_INSERT_RANGE, o, n);
		note(f, "insert %u+%u (size %u) = %d", o, n, old, r ? -errno : 0);
		if (!r) { memmove(f->d + o + n, f->d + o, f->size - o); memset(f->d + o, 0, n); f->size += n; }
		break;
	case 17: case 18: {	/* through a mapping */
		uint32_t b = o & ~4095u; uint8_t *p;

		if (o >= f->size) return;
		if (o + n > f->size) n = f->size - o;
		p = mmap(0, o + n - b, PROT_READ | PROT_WRITE, MAP_SHARED, f->fd, b);
		if (p == MAP_FAILED) return;
		if (k == 17) {
			for (uint32_t i = 0; i < n; i++) p[o - b + i] = f->d[o + i] = 1 + rnd(255);
			if (rnd(2)) msync(p, o + n - b, MS_SYNC);
			note(f, "mmap write %u+%u (size %u)", o, n, old);
		} else { memcpy(buf, p + o - b, n); note(f, "mmap read %u+%u", o, n); compare(f, "on mmap read", buf, o, n); }
		munmap(p, o + n - b);
		break;
	}
	case 19: {	/* from one file to another, or within one */
		struct model *t = &m[rnd(FILES)]; off_t a = o, b = rounded(rnd(t->cap));

		if (o >= f->size) return;
		if (o + n > f->size) n = f->size - o;
		if (b + n > t->cap || (t == f && b + n > o && o + n > b)) return;
		r = copy_file_range(f->fd, &a, t->fd, &b, n, 0);
		b -= r > 0 ? r : 0;
		note(t, "copy %u+%u of %s to %ld (size %u) = %d", o, n, strrchr(f->name, '/') + 1, (long)b, t->size, r);
		if (r > 0) { grow(t, b + r); memmove(t->d + b, f->d + o, r); }
		break;
	}
	case 20: {	/* past the page cache */
		int fd = open(f->name, O_RDWR | O_DIRECT); uint32_t a = o & ~4095u, l = (n + 4095) & ~4095u;

		if (fd < 0) return;
		if (a + l > f->cap) { close(fd); return; }
		if (rnd(2)) {
			for (uint32_t i = 0; i < l; i++) buf[i] = 1 + rnd(255);
			r = pwrite(fd, buf, l, a);
			note(f, "direct write %u+%u (size %u) = %d", a, l, old, r);
			if (r > 0) { grow(f, a + r); memcpy(f->d + a, buf, r); }
		} else { r = pread(fd, buf, l, a); note(f, "direct read %u+%u (size %u) = %d", a, l, old, r); if (r > 0 && a + r <= f->size) compare(f, "on direct read", buf, a, r); }
		close(fd);
		break;
	}
	case 21: fsync(f->fd); note(f, "fsync"); break;
	case 22: put("/proc/sys/vm/drop_caches", "3"); note(f, "drop caches"); check(f, "after dropping the cache"); break;
	case 23:	/* a new file under the old name */
		if (rnd(4)) { check(f, "at once"); break; }
		close(f->fd); unlink(f->name); f->size = 0; f->fd = open(f->name, O_RDWR | O_CREAT, 0644); note(f, "new file");
		break;
	}
	if (errno == EIO || errno == EUCLEAN) { nbad_ops++; say("FX BAD errno %d: %s\n", errno, f->hist[(f->nh - 1) % HIST]); bad++; }
}

int main(void)
{
	char b[2048] = "", *p; unsigned long secs = 60, seed = 1, ops = 0; int l, fd; time_t end;

	mkdir("/proc", 0755); mkdir("/mnt", 0755); mkdir("/tmp", 0755);
	mount("proc", "/proc", "proc", 0, 0); mount("t", "/tmp", "tmpfs", 0, 0);
	put("/proc/sys/kernel/printk_devkmsg", "on");
	fd = open("/proc/cmdline", O_RDONLY); (void)!read(fd, b, sizeof(b) - 1); close(fd);
	if ((p = strstr(b, " fs="))) sscanf(p, " fs=%15s", fs);
	if ((p = strstr(b, " opts="))) sscanf(p, " opts=%255[^ \n]", opts);
	if ((p = strstr(b, " secs="))) secs = strtoul(p + 6, 0, 10);
	if ((p = strstr(b, " seed="))) seed = strtoul(p + 6, 0, 10);
	enc = !!strstr(b, " enc=1");
	rs = seed * 0x9e3779b97f4a7c15ull | 1; for (int i = 0; i < 8; i++) rnd(1);
	buf = mmap(0, MAX + 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	mknod("/dev/loop0", S_IFBLK | 0600, makedev(7, 0));
	fd = open("/disk", O_RDONLY); l = open("/tmp/i", O_RDWR | O_CREAT, 0600);
	{ ssize_t n; while ((n = read(fd, buf, MAX)) > 0) (void)!write(l, buf, n); }
	close(fd); unlink("/disk");
	fd = open("/dev/loop0", O_RDWR);
	if (ioctl(fd, LOOP_SET_FD, l) || domount()) { say("FX BAD no mount: %d\n", errno); bad++; goto out; }
	for (int i = 0; i < FILES; i++) {
		snprintf(m[i].name, sizeof(m[i].name), enc ? "/mnt/e/f%d" : "/mnt/f%d", i);
		m[i].cap = (uint32_t[]){ 100, 3000, 20000, 70000, 300000, MAX }[i]; m[i].d = calloc(1, MAX + 8192);
	}
	openall();
	for (end = time(0) + secs; time(0) < end && bad < 5; ops++) {
		op(&m[rnd(FILES)]);
		if (!rnd(400)) remount();
	}
	if (bad < 5) remount();
	umount("/mnt");
out:
	say("FX END bad=%d ops=%lu\n", bad, ops);
	sync(); sleep(1); reboot(RB_POWER_OFF);
	return 0;
}
