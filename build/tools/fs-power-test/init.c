// SPDX-License-Identifier: GPL-2.0
/*
 * Power cuts. While a process writes, renames and syncs files, the disk that a power cut would leave is put
 * together (the safe writes and some of the others, whole 4 KB blocks) and mounted. A file must then hold what it held at
 * its last fsync, or a later state; never something that was not written to it. Runs as /init in QEMU, "fs=", "opts=",
 * "seed=" and "secs=" on the kernel command line. Prints "PC END bad=0 cuts=N" at the end.
 */
#include "../fs-lib.h"
#include <ftw.h>
#include <sys/quota.h>
#include <sys/statfs.h>
#include <linux/fs.h>
#include <linux/fsverity.h>

#define FILES	24	/* users=N processes change them, each its own; every sixth is of the same kind */
#define KIND(i)	((i) % 6)
#define VERS	10
#define CAP	(100 * 1024)

/* the file that is only changed with F2FS atomic writes, as SQLite does: all of a change or nothing */
#define ATOMIC 3
/* the file that is only replaced, by one with fs-verity, as an app that is installed */
#define VERITY 4
#define F2FS_IOC(n) _IO(0xf5, n)

struct ver { uint32_t size; uint8_t d[CAP]; };
struct file { int n, synced, verity; uint32_t at, len /* of the last version are safe although other changes are not */; struct ver v[VERS]; char what[VERS][60]; };

struct shared {
	volatile int exp_lock, stop;
	volatile long bad, syncs, undos;
	struct file f[FILES];
	int undo;			/* checkpoint=disable is on (1), or is being changed (2) */
	struct ver before[FILES];	/* what a power cut must bring back then */
};

static struct shared *sh, *snap;
static int enc, full, undo, users, quotas;

#define BAD(...) do { __sync_fetch_and_add(&sh->bad, 1); say("PC BAD " __VA_ARGS__); } while (0)

/* enc=1: the files are in a folder with a key */
static int domount(const char *dev, const char *at)
{
	char d[20];

	if (mount(dev, at, fs, 0, opts)) return -1;
	snprintf(d, 20, "%s/e", at); mkdir(d, 0755);
	return enc ? give_key(d) : 0;
}

/* full=1: other files take nearly all of the space and change all the time, so that F2FS has to clean segments */
static void filler(void)
{
	static uint8_t b[256 * 1024]; int fd[64], n = 0; struct statfs st; char p[32];

	memset(b, 0x55, sizeof(b));
	for (; n < 64; n++) {
		if (statfs("/mnt", &st) || (uint64_t)st.f_bavail * st.f_bsize < (6u << 20)) break;
		snprintf(p, 32, "/mnt/e/fill%d", n); fd[n] = open(p, O_RDWR | O_CREAT, 0644);
		for (int i = 0; i < 4; i++) if (write(fd[n], b, sizeof(b)) < 0) break;
		fsync(fd[n]);
	}
	say("PC filler files %d\n", n);
	while (!sh->stop && n) {
		int i = rnd(n);

		for (int j = 0; j < 20; j++) (void)!pwrite(fd[i], b, 4096, rnd(256) * 4096);
		if (!rnd(4)) fdatasync(fd[i]);
		usleep(2000);
	}
}

/* ---- the user of the files ---- */
static struct ver *next_version(struct file *f, const char *fmt, ...)
{
	struct ver *o, *v; va_list a;

	lock(&sh->exp_lock); f->len = 0;
	o = &f->v[f->n - 1]; v = &f->v[f->n]; v->size = o->size; memcpy(v->d, o->d, CAP);
	va_start(a, fmt); vsnprintf(f->what[f->n], 60, fmt, a); va_end(a);
	return v;
}
static void ready(struct file *f) { f->n++; unlock(&sh->exp_lock); }

static void is_safe(struct file *f)	/* only the last version may be found from now on */
{
	lock(&sh->exp_lock);
	if (f->n > 1) { memmove(&f->v[0], &f->v[f->n - 1], sizeof(f->v[0])); memcpy(f->what[0], f->what[f->n - 1], 60); }
	f->n = 1; f->synced = 1; f->len = 0; sh->syncs++;
	unlock(&sh->exp_lock);
}

/* churn=1: folders and files in many pieces come and go, so that a block holds metadata now and the data of a file soon after */
static void churn(void)
{
	static uint8_t b[4096]; char p[60]; int fd;

	memset(b, 0x44, sizeof(b));
	while (!sh->stop) {
		int n = 20 + rnd(100);

		fd = open("/mnt/e/pieces", O_RDWR | O_CREAT, 0644);
		for (int i = 0; i < n; i++) (void)!pwrite(fd, b, 4096, i * 8192);
		if (rnd(2)) fsync(fd);
		close(fd);
		mkdir("/mnt/e/many", 0755);
		for (int i = 0; i < n; i++) { snprintf(p, 60, "/mnt/e/many/a_long_name_so_that_it_takes_space_%d", i); close(open(p, O_CREAT | O_WRONLY, 0600)); }
		if (rnd(2)) usleep(rnd(20000)); else sync();
		unlink("/mnt/e/pieces");
		for (int i = 0; i < n; i++) { snprintf(p, 60, "/mnt/e/many/a_long_name_so_that_it_takes_space_%d", i); unlink(p); }
		rmdir("/mnt/e/many");
	}
}

/*
 * undo=1: now and then F2FS is told to make no checkpoint for a while, as Android does at the first start after an update.
 * A power cut then has to bring back everything as it was, synced or not, until checkpoints are on again.
 */
static int undo_step(void)
{
	static int ops; int on = !sh->undo;

	if (on ? rnd(150) : ops++ < 100) return 0;
	ops = 0;
	if (on) { sync(); for (int i = 0; i < 6 * users; i++) { is_safe(&sh->f[i]); sh->before[i] = sh->f[i].v[0]; } }
	lock(&sh->exp_lock); sh->undo = 2; unlock(&sh->exp_lock);
	if (mount(0, "/mnt", 0, MS_REMOUNT, on ? "checkpoint=disable" : "checkpoint=enable")) { BAD("remount %d, errno %d\n", on, errno); return -1; }
	if (!on) for (int i = 0; i < 6 * users; i++) is_safe(&sh->f[i]);
	lock(&sh->exp_lock); sh->undo = on; sh->undos += on; unlock(&sh->exp_lock);
	return 0;
}

static void user(int me)
{
	static uint8_t b[CAP]; char p[32], q[32]; int fd;

	while (!sh->stop) {
		static int renamed[FILES]; int i = 6 * me + rnd(6), k = rnd(19), r = 0; struct file *f = &sh->f[i]; uint32_t cap = (uint32_t[]){ 100, 3000, 20000, 60000, CAP, CAP }[KIND(i)], size = f->v[f->n - 1].size, o, n;
		struct ver *v;

		if (undo && undo_step()) return;
		snprintf(p, 32, "/mnt/e/f%d", i); snprintf(q, 32, "/mnt/e/t%d", i);
		o = rnd(rnd(3) ? size + 1 : cap); n = 1 + rnd(rnd(3) ? cap / 8 + 1 : cap); if (o + n > cap) n = cap - o; if (!n) continue;
		for (uint32_t j = 0; j < n; j++) b[j] = 1 + rnd(255);
		if (f->n == VERS) k = 11;
		if (KIND(i) == VERITY && !strstr(fs, "fat")) {
			struct fsverity_enable_arg a = { .version = 1, .hash_algorithm = FS_VERITY_HASH_ALG_SHA256, .block_size = 4096 }; int has; struct statfs st;

			if (!rnd(4)) { n = CAP - rnd(5000); for (uint32_t j = 0; j < n; j++) b[j] = 1 + rnd(255); }
			unlink(q); fd = open(q, O_WRONLY | O_CREAT, 0644); r = write(fd, b, n) != n; if (rnd(2)) r |= fsync(fd);
			close(fd); fd = open(q, O_RDONLY);
			fstatfs(fd, &st); if (st.f_bsize < 4096) a.block_size = st.f_bsize;
			has = !ioctl(fd, FS_IOC_ENABLE_VERITY, &a);
			if (r || fsync(fd) || (!has && errno != EOPNOTSUPP)) { BAD("%s: verity, errno %d\n", q, errno); return; }
			v = next_version(f, "verity file of %u", n); memset(v->d, 0, CAP); memcpy(v->d, b, n); v->size = n; ready(f);
			r = rename(q, p);
			if (!r && (rnd(2) || f->n >= VERS - 1)) { r = fsync(fd); is_safe(f); f->verity = has; }
			if (r) { BAD("%s: rename or fsync, errno %d\n", p, errno); return; }
			close(fd);
			continue;
		}
		fd = open(p, O_RDWR);
		if (fd < 0) { BAD("open %s: %d\n", p, errno); return; }
		if (KIND(i) == ATOMIC && !strcmp(fs, "f2fs")) {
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
		case 16 ... 18: {	/* whole blocks are zeroed, taken out or put in between */
			static const int mode[] = { FALLOC_FL_ZERO_RANGE | FALLOC_FL_KEEP_SIZE, FALLOC_FL_COLLAPSE_RANGE, FALLOC_FL_INSERT_RANGE }; static const char *const name[] = { "zero", "collapse", "insert" };

			o &= ~4095u; n = (n + 4095) & ~4095u;
			if (strstr(fs, "fat") || KIND(i) == ATOMIC || o + n >= size || (k == 18 && size + n > cap)) break;
			v = next_version(f, "%s %u+%u (size %u)", name[k - 16], o, n, size);
			if (k == 16) memset(v->d + o, 0, n);
			if (k == 17) { memmove(v->d + o, v->d + o + n, size - o - n); memset(v->d + size - n, 0, n); v->size = size - n; }
			if (k == 18) { memmove(v->d + o + n, v->d + o, size - o); memset(v->d + o, 0, n); v->size = size + n; }
			ready(f);
			r = fallocate(fd, mode[k - 16], o, n);
			if (r && errno == EOPNOTSUPP) { r = 0; lock(&sh->exp_lock); f->n--; unlock(&sh->exp_lock); }
			if (!r && k > 16 && !strcmp(fs, "ext4") && f->n > 1) { r = fsync(fd); if (!r) is_safe(f); }	/* what is written into moved blocks before the journal has the move shows up at the old place */
			break;
		}
		case 7: case 8: {	/* a new file takes the place of the old one, the way apps save */
			int t = open(q, O_RDWR | O_CREAT | O_TRUNC, 0644);

			if (t < 0 || write(t, b, n) != n || fsync(t)) { BAD("new file %s: %d\n", q, errno); return; }
			close(t);
			v = next_version(f, "new file of %u", n); memset(v->d, 0, CAP); memcpy(v->d, b, n); v->size = n; ready(f);
			r = rename(q, p); renamed[i] = 1;
			break;
		}
		case 9: sync_file_range(fd, 0, 0, SYNC_FILE_RANGE_WRITE); break;	/* writes without a flush */
		case 10: if (rnd(4)) break; sync(); for (int j = 6 * me; j < 6 * me + 6; j++) is_safe(&sh->f[j]); break;
		case 12 ... 15: {	/* past the page cache, with io_submit() too, and writes that are safe when they return: at least what they wrote */
			static uint8_t big[CAP + 4096]; uint8_t *a = (void *)(((uintptr_t)big + 4095) & ~4095ul); int dio = k < 14, aio = dio && rnd(2), safe = k > 12, g;
			struct iovec io = { b, n };

			if (dio) { o &= ~4095u; n = (n + 4095) & ~4095u; if (o + n > cap) n = (cap - o) & ~4095u; io = (struct iovec){ a, n }; }
			if (!n) break;
			if (dio) for (uint32_t j = 0; j < n; j++) a[j] = 1 + rnd(255);
			g = open(p, O_RDWR | (dio ? O_DIRECT : 0)); if (g < 0) { if (errno == EINVAL) break; BAD("open %s: %d\n", p, errno); return; }
			v = next_version(f, "%s%s%swrite %u+%u (size %u)", aio ? "async " : "", dio ? "direct " : "", safe ? "synced " : "", o, n, size);
			memcpy(v->d + o, io.iov_base, n); if (o + n > v->size) v->size = o + n; ready(f);
			r = (aio ? aio_write(g, a, n, o, safe ? RWF_DSYNC : 0) : pwritev2(g, &io, 1, o, safe ? RWF_DSYNC : 0)) != n;
			if (safe && !r && !renamed[i]) { if (f->n == 2) is_safe(f); else { lock(&sh->exp_lock); f->at = o; f->len = n; unlock(&sh->exp_lock); } }
			close(g);
			break;
		}
		case 11:
			r = rnd(2) || renamed[i] ? fsync(fd) : fdatasync(fd);	/* fdatasync() promises nothing for a new name */
			renamed[i] = 0;
			if (strstr(fs, "fat")) { int d = open("/mnt/e", O_RDONLY); r |= fsync(d); close(d); }	/* they do not keep a new name otherwise */
			if (!r) is_safe(f);
			break;
		}
		if (r) { BAD("%s: %s failed, errno %d\n", p, f->what[f->n - 1], errno); return; }
		close(fd);
	}
}

/* ---- the power cut ---- */
/* F2FS counts the space of each user in files of its own, which a cut must not leave wrong without telling fsck */
static uint64_t used, inodes;
static int count(const char *p, const struct stat *st, int flag, struct FTW *w) { used += st->st_blocks / 8 * 4096ull /* the rest is inline data */; inodes++; return 0; }
static int quota_differs(const char *at, char *what, size_t len)
{
	struct dqblk q;

	if (quotactl(QCMD(Q_GETQUOTA, USRQUOTA), "/dev/loop0", 0, (void *)&q)) return 0;	/* not counted, or known to be wrong */
	used = inodes = 0; nftw(at, count, 16, FTW_PHYS); quotas++;
	snprintf(what, len, "space %llu, counted %llu; files %llu, counted %llu", (long long)used, (long long)q.dqb_curspace, (long long)inodes, (long long)q.dqb_curinodes);
	return used != q.dqb_curspace || inodes != q.dqb_curinodes;
}

static void power_cut(int nr)
{
	static uint8_t got[CAP], *before; int how = rnd(5), r; char p[32], what[80], q[200];

	lock(&sh->exp_lock);
	cut_disk(how, what, sizeof(what)); memcpy(snap, sh, sizeof(*sh));
	unlock(&sh->exp_lock);

	mkdir("/cut", 0755);
	if (!before) before = mem(SIZE);
	memcpy(before, cut, SIZE);
	if (domount("/dev/loop0", "/cut")) { BAD("cut %d (%s): no mount, errno %d\n", nr, what, errno); return; }
	if (!strcmp(fs, "f2fs") && quota_differs("/cut", q, sizeof(q))) {
		BAD("cut %d (%s): %s\n", nr, what, q);
		umount("/cut"); memcpy(cut, before, SIZE); ioctl(open("/dev/loop0", O_RDWR), BLKFLSBUF, 0);
		if (mount("/dev/loop0", "/cut", fs, MS_RDONLY, "norecovery")) { say("PC   mount %d\n", errno); return; }
		else say("PC   without the recovery: %s: %s\n", quota_differs("/cut", q, sizeof(q)) ? "wrong" : "right", q);
		umount("/cut"); return;
	}
	for (int i = 0; i < 6 * users; i++) {
		struct file *f = &snap->f[i]; struct stat st; int fd, n = f->n, ok = 0; uint32_t at = 0; ssize_t l;

		if (!f->synced || (strstr(fs, "fat") && n > 1)) continue;	/* without a journal nothing is promised for a file that changes */
		snprintf(p, 32, "/cut/e/f%d", i); fd = open(p, O_RDONLY);
		if (fd < 0) { BAD("cut %d: %s is gone, errno %d\n", nr, p, errno); goto tell; }
		fstat(fd, &st); l = pread(fd, got, CAP, 0);
		if (f->verity) {	/* they all have it since the first one */
			struct { struct fsverity_digest d; uint8_t raw[64]; } d = { .d.digest_size = 64 };

			if (ioctl(fd, FS_IOC_MEASURE_VERITY, &d)) { BAD("cut %d: %s: no verity, errno %d\n", nr, p, errno); close(fd); goto tell; }
		}
		close(fd);
		if (l != st.st_size) { BAD("cut %d: %s: read %zd of %ld, errno %d\n", nr, p, l, (long)st.st_size, errno); goto tell; }
		if (!snap->undo && n == 1 && st.st_size != f->v[0].size) { BAD("cut %d: %s: size %ld, not %u\n", nr, p, (long)st.st_size, f->v[0].size); goto tell; }
		if (snap->undo) {
			if (l == snap->before[i].size && !memcmp(got, snap->before[i].d, l)) continue;
			if (snap->undo == 2) continue;	/* or what it is now */
			for (at = 0; at < l && got[at] == snap->before[i].d[at]; at++) ;
			BAD("cut %d without checkpoints: %s: size %ld, not %u; byte %u differs\n", nr, p, (long)st.st_size, snap->before[i].size, at); goto tell;
		}
		if (KIND(i) == ATOMIC && !strcmp(fs, "f2fs")) {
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
		if (f->len && ((uint64_t)l < f->at + f->len || memcmp(got + f->at, f->v[n - 1].d + f->at, f->len))) {
			for (at = f->at; at < l && got[at] == f->v[n - 1].d[at]; at++) ;
			BAD("cut %d: %s (size %ld): byte %u is not what the synced write %u+%u wrote\n", nr, p, (long)st.st_size, at, f->at, f->len); goto tell;
		}
		/* its index can reach the disk before its data while fsync runs, except in strict mode */
		if (n > 1 && !strcmp(fs, "f2fs") && (slow || (how > 2 && !strstr(opts, "strict")))) continue;
		if (n > 1 && strstr(opts, "data=writeback")) continue;	/* that is what this mode gives up */
		/* a mixture of the versions since the last fsync is fine, so look at each byte */
		for (at = 0; at < l; at++) {
			for (ok = 0; ok < n && (at < f->v[ok].size ? f->v[ok].d[at] : 0) != got[at]; ok++) ;
			if (ok == n && got[at]) break;
			if (ok == n && n == 1) break;
		}
		if (at == l) continue;
		BAD("cut %d: %s (size %ld): byte %u is %02x\n", nr, p, (long)st.st_size, at, got[at]);
tell:
		say("PC   %s\n", what);
		for (int j = 0; j < n; j++) say("PC   %s, size %u, byte %02x\n", f->what[j], f->v[j].size, f->v[j].d[at < CAP ? at : 0]);
	}
	if (strstr(fs, "fat")) goto out;
	r = open("/cut/e/new", O_RDWR | O_CREAT, 0644); if (r < 0 || write(r, got, 5000) != 5000 || fsync(r)) BAD("cut %d: write after it, errno %d\n", nr, errno);
	close(r);
out:
	r = !strcmp(fs, "f2fs") && quota_differs("/cut", q, sizeof(q)); if (r) BAD("cut %d (%s), after a write: %s\n", nr, what, q);
	if (umount("/cut")) BAD("umount %d\n", errno);
	if (!strcmp(fs, "f2fs") && !r) {
		if (domount("/dev/loop0", "/cut")) { BAD("cut %d (%s): no second mount, errno %d\n", nr, what, errno); return; }
		if (quota_differs("/cut", q, sizeof(q))) BAD("cut %d (%s), after umount: %s\n", nr, what, q);
		if (umount("/cut")) BAD("umount %d\n", errno);
	}
	keep_disk();
}

/* syncer=1: somebody else syncs the same files all the time, which must not make the fsync() of their writer believe that nothing is left */
static void syncer(void)
{
	while (!sh->stop) {
		char p[32]; int fd;

		snprintf(p, 32, "/mnt/e/f%d", rnd(6 * users)); fd = open(p, O_RDONLY); if (fd < 0) continue;
		for (int i = rnd(20); i; i--) rnd(2) ? fsync(fd) : fdatasync(fd);
		close(fd);
	}
}

/* fdatasync() right after some blocks of a large file have changed, and nothing else: their addresses are not in the inode then */
static void far_blocks(void)
{
	static const int mode[] = { FALLOC_FL_ZERO_RANGE, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE }; static uint8_t b[400 << 10], c[8192]; char what[80];

	for (int k = 0; k < 2; k++) {
		int fd = open("/mnt/e/large", O_RDWR | O_CREAT | O_TRUNC, 0644), bad = 0;

		memset(b, 'x', sizeof(b)); (void)!pwrite(fd, b, sizeof(b), 0); (void)!pwrite(fd, b, 8192, 8 << 20); fsync(fd); sync();
		if (fallocate(fd, mode[k], 8 << 20, 4096)) { if (errno != EOPNOTSUPP) BAD("fallocate %x, errno %d\n", mode[k], errno); close(fd); continue; }
		if (fdatasync(fd)) BAD("fdatasync %d\n", errno);
		close(fd);
		cut_disk(0, what, sizeof(what)); mkdir("/cut", 0755);
		if (domount("/dev/loop0", "/cut")) { BAD("large file: no mount, errno %d\n", errno); return; }
		fd = open("/cut/e/large", O_RDONLY); if (pread(fd, c, 8192, 8 << 20) != 8192) bad = 1;
		for (int i = 0; i < 8192; i++) bad |= c[i] != (i < 4096 ? 0 : 'x');
		if (bad) BAD("large file: fallocate %x is lost after fdatasync()\n", mode[k]);
		close(fd); umount("/cut");
	}
	unlink("/mnt/e/large");
}

int main(void)
{
	int fd, cuts = 0, pu[FILES / 6], pf = 0, pc = 0, ps = 0, pl = 0, st; unsigned long sd; time_t end;

	start(); enc = arg("enc", 0); full = arg("full", 0); undo = arg("undo", 0); users = undo ? 1 : arg("users", 1); sd = arg("seed", 1);
	sh = mem(sizeof(*sh)); snap = mem(sizeof(*sh));
	if (disk_start()) BAD("no disk, errno %d\n", errno);
	if (domount("/dev/x", "/mnt")) { BAD("no mount: %d\n", errno); goto out; }
	for (int i = 0; i < 6 * users; i++) {
		char n[32]; snprintf(n, 32, "/mnt/e/f%d", i); fd = open(n, O_RDWR | O_CREAT, 0644); (void)!write(fd, "start", 5); fsync(fd); close(fd);
		sh->f[i].n = 1; sh->f[i].v[0].size = 5; memcpy(sh->f[i].v[0].d, "start", 5); strcpy(sh->f[i].what[0], "start");
	}
	sync(); for (int i = 0; i < 6 * users; i++) sh->f[i].synced = 1;
	if (!strstr(fs, "fat")) {	/* a hole that goes past the end must not make the file longer */
		struct ver *v = &sh->f[2].v[0];

		memset(v->d, 'h', 9080); memset(v->d + 9080, 0, CAP - 9080); v->size = 12358; strcpy(sh->f[2].what[0], "hole past the end");
		fd = open("/mnt/e/f2", O_RDWR); (void)!pwrite(fd, v->d, v->size, 0);
		if (fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, 9080, 8207) || fsync(fd)) BAD("hole %d\n", errno);
		close(fd); power_cut(cuts++);
		far_blocks();
	}
	if (full && !(pf = fork())) { seed(sd + 77); filler(); exit(0); }
	pl = cleaner("/mnt/e", 6 * users);
	if (arg("churn", 0) && !(pc = fork())) { seed(sd + 99); churn(); exit(0); }
	if (arg("syncer", 0) && !(ps = fork())) { seed(sd + 111); syncer(); exit(0); }
	for (int i = 0; i < users; i++) if (!(pu[i] = fork())) { seed(sd + 1000 * i); user(i); exit(0); }
	seed(sd + 1000003);
	for (end = time(0) + arg("secs", 60); time(0) < end && sh->bad < 5; cuts++) { usleep(rnd(rnd(2) ? 30000 : 600000)); power_cut(cuts); }
	sh->stop = 1; for (int i = 0; i < users; i++) waitpid(pu[i], &st, 0); if (pf) waitpid(pf, &st, 0); if (pc) waitpid(pc, &st, 0); if (ps) waitpid(ps, &st, 0); if (pl) { cl->stop = 1; waitpid(pl, &st, 0); }
	if (umount("/mnt")) BAD("last umount %d\n", errno);
	if (dk->bad) BAD("the disk got a request it does not know\n");
out:
	say("PC END bad=%ld cuts=%d syncs=%ld writes=%ld flushes=%ld fua=%ld undos=%ld quotas=%d\n", sh->bad, cuts, sh->syncs, dk->writes, dk->flushes, dk->fuas, sh->undos, quotas);
	stop();
	return 0;
}
