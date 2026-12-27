// SPDX-License-Identifier: GPL-2.0
/*
 * incfs under load: files and directories that come and go in one mount, from several processes, the way app installs
 * that stream do. Every file must be announced once and be gone once in .index and .incomplete, and nothing may hang.
 */
#include "nolibc.h"
#include <linux/incrementalfs.h>
#include <linux/inotify.h>

#define M "/m"
#define JOBS 7
static volatile long *n;	/* 0..6 rounds of a job, then the ones below */
enum { FILES = 10, BAD, STOP };

static int log = 1;
static void say(const char *f, ...)
{
	char b[300]; va_list a; int l;

	va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a);
	write(log, b, l);
}
#define FAIL(...) do { if (__sync_fetch_and_add(&n[BAD], 1) < 20) say(__VA_ARGS__); } while (0)
static int rename(const char *a, const char *b){ return syscall(__NR_renameat2, AT_FDCWD, a, AT_FDCWD, b, 0L); }

static int create(int cmd, const char *dir, const char *name, int id, long i, unsigned long size)
{
	struct incfs_new_file_args a = { .size = size, .mode = S_IFREG | 0555, .file_name = (unsigned long)name,
					 .directory_path = (unsigned long)dir };

	memcpy(a.file_id.bytes, &i, 8); a.file_id.bytes[15] = id + 1;
	return ioctl(cmd, INCFS_IOC_CREATE_FILE, &a) ? errno : 0;
}
static void job(int id)
{
	char p[100], q[100], f[40]; int cmd = open(M "/" INCFS_PENDING_READS_FILENAME, O_RDONLY), r;

	if (cmd < 0) FAIL("ST BAD commands %d\n", errno);
	for (long i = 0; !n[STOP]; i++, n[id]++) {
		const char *dir = id & 1 ? "sub" : 0;

		if (id < 4) {				/* a file in the root or below it, half of them stay incomplete */
			sprintf(f, "f%d_%ld", id, i);
			if ((r = create(cmd, dir, f, id, i, i & 1 ? 4096 : 0))) { FAIL("ST BAD create %s %d\n", f, r); continue; }
			__sync_fetch_and_add(&n[FILES], 1);
			sprintf(p, M "/%s%s", dir ? "sub/" : "", f);
			if (unlink(p)) FAIL("ST BAD unlink %s %d\n", p, errno);
		} else if (id < 6) {			/* directories */
			sprintf(p, M "/%sd%ld", dir ? "sub/" : "", i % 3); mkdir(p, 0755);
			sprintf(q, M "/%se%ld", dir ? "" : "sub/", i % 3); rename(p, q); rmdir(q); rmdir(p);
		} else {				/* less memory */
			if ((r = open("/proc/sys/vm/drop_caches", O_WRONLY)) >= 0) { write(r, "2", 1); close(r); }
			usleep(300000);
		}
	}
	_exit(0);
}
/* a full disk: neither the folders of incfs nor one in it can be made */
static void full(void)
{
	char o[24]; int mounts = 0, dirs = 0;

	mkdir("/f", 0777); mount("f", "/f", "tmpfs", 0, 0);
	for (int i = 0; i < 6000; i++) { close(open("/f/x", O_CREAT | O_RDWR, 0600)); unlink("/f/x"); }
	for (int k = 1; k < 8 && !dirs; k++) {
		snprintf(o, sizeof o, "nr_inodes=%d", k);
		if (mount("f", "/f", "tmpfs", MS_REMOUNT, o)) continue;
		if (mount("/f", M, INCFS_NAME, 0, 0)) { if (errno != ENOSPC) FAIL("ST BAD full, mount: %d\n", errno); mounts++; continue; }
		if (!mkdir(M "/a", 0755)) FAIL("ST BAD full, but there is a folder\n"); else if (errno != ENOSPC) FAIL("ST BAD full, mkdir: %d\n", errno); else dirs++;
		if (umount2(M, 0)) FAIL("ST BAD full, umount: %d\n", errno);
	}
	say("ST full disk: %d mounts, %d folders refused\n", mounts, dirs); if (!mounts || !dirs) FAIL("ST BAD full: not tried\n");
	if (umount2("/f", 0)) FAIL("ST BAD full, umount of the disk: %d\n", errno);
}

int main(void)
{
	static char b[1 << 16]; int p[JOBS], st, in, wi, wd, l; long made[2] = {0, 0}, gone[2] = {0, 0}, lost = 0;

	mkdir("/proc", 0755); mkdir("/b", 0777); mkdir(M, 0777); mkdir("/dev", 0755);
	mount("proc", "/proc", "proc", 0, 0); mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11)); log = open("/dev/kmsg", O_WRONLY);
	n = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (mount("b", "/b", "tmpfs", 0, 0)) FAIL("ST BAD tmpfs %d\n", errno);
	for (int i = 0; i < 6000; i++) {	/* incfs has the low inode numbers for itself */
		close(open("/b/x", O_CREAT | O_RDWR, 0600)); unlink("/b/x");
	}
	if (mount("/b", M, INCFS_NAME, 0, "read_timeout_ms=50,sysfs_name=test") || mkdir(M "/sub", 0755)) FAIL("ST BAD mount %d\n", errno);
	in = syscall(__NR_inotify_init1, (long)O_NONBLOCK);
	wi = syscall(__NR_inotify_add_watch, in, M "/" INCFS_INDEX_NAME, (long)(IN_CREATE | IN_DELETE));
	wd = syscall(__NR_inotify_add_watch, in, M "/" INCFS_INCOMPLETE_NAME, (long)(IN_CREATE | IN_DELETE));
	if (wi < 0 || wd < 0) FAIL("ST BAD watch %d\n", errno);
	for (int k = 0; k < JOBS; k++) if (!(p[k] = fork())) job(k);
	for (int t = 0; t < SECS * 20 + 100; t++) {
		if (t == SECS * 20) n[STOP] = 1;
		usleep(50000);
		while ((l = read(in, b, sizeof b)) > 0)
			for (char *x = b; x < b + l; x += sizeof(struct inotify_event) + ((struct inotify_event *)x)->len) {
				struct inotify_event *e = (void *)x;

				if (e->mask & IN_Q_OVERFLOW) lost++;
				if (e->mask & IN_CREATE) made[e->wd == wd]++;
				if (e->mask & IN_DELETE) gone[e->wd == wd]++;
			}
	}
	for (int k = 0; k < JOBS; k++) if (waitpid(p[k], &st, WNOHANG) != p[k]) FAIL("ST BAD job %d hangs after %ld rounds\n", k, n[k]);
	say("ST files %ld, directories %ld, index +%ld -%ld, incomplete +%ld -%ld, lost %ld\n", n[FILES], n[4] + n[5],
	    made[0], gone[0], made[1], gone[1], lost);
	if (!lost && (made[0] != n[FILES] || gone[0] != n[FILES] || made[1] != gone[1])) FAIL("ST BAD events\n");
	close(in);
	if (!n[BAD] && umount2(M, 0)) FAIL("ST BAD umount %d\n", errno);
	if (!n[BAD]) full();
	say("ST END bad=%ld\n", n[BAD]); usleep(300000); reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return 0;
}
