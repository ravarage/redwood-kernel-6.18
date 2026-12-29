/* A synced write behind the size on disk, while writeback of a later write is changing that size: is the file long enough after a power cut? */
#include "../fs-lib.h"
#include <signal.h>
int main(void)
{
	static uint8_t b[8192] __attribute__((aligned(4096))); int fd, fa, st; long n = 0, bad = 0; time_t end; char what[80];

	start(); if (disk_start() || mount("/dev/x", "/mnt", fs, 0, opts)) { say("RC END bad=1 syncs=0 errno %d\n", errno); stop(); }
	mkdir("/mnt/e", 0755); mkdir("/cut", 0755);
	for (end = time(0) + arg("secs", 60); time(0) < end; n++) {
		struct stat s; int pid, direct = n & 1;

		fd = open("/mnt/e/f", O_RDWR | O_CREAT | O_TRUNC, 0644); fa = open("/mnt/e/f", O_RDWR | (direct ? O_DIRECT : 0));
		memset(b, 1 + n % 200, sizeof(b));
		(void)!write(fd, b, 8192); (void)!write(fd, b, 4106); fsync(fd); sync();
		(void)!pwrite(fd, b, 100, 20000);	/* not synced */
		if (!(pid = fork())) { sync_file_range(fd, 16384, 8192, SYNC_FILE_RANGE_WRITE); exit(0); }
		usleep(rnd(4000));
		struct iovec io = { b, 4096 }; if (pwritev2(fa, &io, 1, 12288, RWF_DSYNC) != 4096) { say("RC BAD errno %d\n", errno); break; }
		cut_disk(0, what, sizeof(what)); waitpid(pid, &st, 0); close(fd); close(fa);
		if (mount("/dev/loop0", "/cut", fs, 0, opts)) { say("RC BAD mount errno %d\n", errno); bad++; break; }
		if (stat("/cut/e/f", &s) || s.st_size < 16384) { if (bad++ < 3) say("RC note try %ld, %s: size %ld, not 16384\n", n, direct ? "direct" : "buffered", (long)s.st_size); }
		umount("/cut");
	}
	say("RC END bad=%ld syncs=%ld\n", bad, n);
	stop(); return 0;
}
