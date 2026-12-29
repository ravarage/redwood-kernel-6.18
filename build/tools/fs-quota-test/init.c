// SPDX-License-Identifier: GPL-2.0
/*
 * The space that F2FS has counted for a user after a power cut, against what the files have. A checkpoint has to write both
 * in the same state, or tell fsck. Tasks allocate blocks ahead of writes, sync the files of each other and make
 * checkpoints. Runs as /init in QEMU, "opts=", "seed=", "secs=" and "remount=" on the kernel command line. Prints
 * "QT END bad=0 cuts=N counted=N" at the end; "counted" are the cuts after which the count was not marked for a repair.
 */
#include "../fs-lib.h"
#include <ftw.h>
#include <sys/quota.h>

#define FILES	4
#define BLK	4096
#define BAD(...) do { bad++; say("QT BAD " __VA_ARGS__); } while (0)

static volatile int *stop_all;
static uint64_t used;
static int bad, cuts, counted;

static int open_file(int i, int flags) { char p[40]; snprintf(p, 40, "/mnt/f%d", i); return open(p, O_RDWR | flags, 0644); }

static void writer(int me)
{
	static uint8_t raw[3 * BLK]; uint8_t *a = (void *)(((uintptr_t)raw + BLK - 1) & ~(BLK - 1ul)); int f = open_file(me, 0), d = open_file(me, O_DIRECT);

	memset(raw, 'x', sizeof(raw));
	for (int i = 0; !*stop_all; i++) {
		off_t o = rnd(250) * BLK;

		if (i % 60 == 0) { (void)!ftruncate(f, 0); (void)!ftruncate(f, 1 << 20); }
		if (rnd(2)) (void)!pwrite(d, a, BLK * (1 + rnd(2)), o); else (void)!pwrite(f, a, 2 * BLK, o);
		if (!rnd(4)) usleep(rnd(2000));
	}
}
static void syncer(void)
{
	int f[FILES];

	for (int i = 0; i < FILES; i++) f[i] = open_file(i, 0);
	while (!*stop_all) fsync(f[rnd(FILES)]);
}
/* the fsync() of a file with two names makes a checkpoint, and does not hold off a remount as syncfs() does */
static void checkpoints(void)
{
	int all = open("/mnt", O_RDONLY);

	while (!*stop_all) {
		int fd = open("/mnt/one", O_CREAT | O_RDWR, 0644);

		(void)!link("/mnt/one", "/mnt/two"); if (rnd(2)) syncfs(all); else fsync(fd);
		close(fd); unlink("/mnt/one"); unlink("/mnt/two");
	}
}
static void remounter(void)
{
	for (int i = 0; !*stop_all; i++) if (mount(0, "/mnt", 0, MS_REMOUNT, i % 2 ? "background_gc=on" : "background_gc=off")) { say("QT note: remount, errno %d\n", errno); return; }
}

static int count(const char *p, const struct stat *st, int flag, struct FTW *w) { used += st->st_blocks / 8 * BLK; /* the rest is inline data */ return 0; }

static void power_cut(void)
{
	struct dqblk q; char what[80];

	cut_disk(0, what, sizeof(what)); cuts++; mkdir("/cut", 0755);
	if (mount("/dev/loop0", "/cut", fs, 0, 0)) { BAD("cut %d: no mount, errno %d\n", cuts, errno); return; }
	if (!quotactl(QCMD(Q_GETQUOTA, USRQUOTA), "/dev/loop0", 0, (void *)&q)) {
		counted++; used = 0; nftw("/cut", count, 16, FTW_PHYS);
		if (used != q.dqb_curspace) BAD("cut %d: %llu bytes used, %llu counted\n", cuts, (long long)used, (long long)q.dqb_curspace);
	}
	if (umount("/cut")) BAD("umount %d\n", errno);
}

int main(void)
{
	pid_t c[FILES + 4]; int n = 0; time_t end; unsigned long sd;

	start(); sd = arg("seed", 1); stop_all = mem(BLK);
	if (disk_start() || mount("/dev/x", "/mnt", fs, 0, opts)) { BAD("no mount, errno %d\n", errno); goto out; }
	for (int i = 0; i < FILES; i++) close(open_file(i, O_CREAT));
	for (int i = 0; i < FILES + 4; i++) {
		if (i == FILES + 3 && !arg("remount", 0)) break;
		if ((c[n++] = fork())) continue;
		seed(sd + 1000 * i);
		if (i < FILES) writer(i); else if (i < FILES + 2) syncer(); else if (i == FILES + 2) checkpoints(); else remounter();
		exit(0);
	}
	seed(sd + 1000003);
	for (end = time(0) + arg("secs", 60); time(0) < end && bad < 5; ) { usleep(rnd(100000)); power_cut(); }
	*stop_all = 1; while (n) waitpid(c[--n], 0, 0);
	if (umount("/mnt")) BAD("last umount %d\n", errno);
	if (dk->bad) BAD("the disk got a request it does not know\n");
out:
	say("QT END bad=%d cuts=%d counted=%d\n", bad, cuts, counted);
	stop();
	return 0;
}
