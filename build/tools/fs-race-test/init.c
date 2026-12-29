/* One task writes blocks and syncs them, another one syncs the same file. bad = blocks that were not safe when the sync returned. */
#include "../fs-lib.h"
#include <signal.h>
int main(void)
{
	static uint8_t b[4096] __attribute__((aligned(4096))); int fd, pid = 0, st; long n = 0, lost = 0; time_t end;

	start(); if (disk_start() || mount("/dev/x", "/mnt", fs, 0, opts)) { say("RC END bad=1 syncs=0 errno %d\n", errno); stop(); }
	mkdir("/mnt/e", 0755); fd = open("/mnt/e/f", O_RDWR | O_CREAT, 0644);
	for (int i = 0; i < 64; i++) (void)!write(fd, b, 4096);
	fsync(fd); sync();
	int how = arg("how", 0), fa = open("/mnt/e/f", O_RDWR | (how == 4 ? O_DSYNC : O_DIRECT)); uint8_t *map = mmap(0, 64 * 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (!arg("alone", 0) && !(pid = fork())) { seed(arg("seed", 1) + 9); for (;;) { fdatasync(fd); usleep(rnd(6000)); } }
	for (end = time(0) + arg("secs", 60); time(0) < end; n++) {
		int hit = 0;

		for (int i = 0; i < 4096; i += 4) *(uint32_t *)(b + i) = rnd(~0u);
		uint32_t pg = rnd(64), bad;
		if (how == 3) { memcpy(map + pg * 4096, b, 4096); bad = msync(map + pg * 4096, 4096, MS_SYNC); }
		else if (how >= 5) { struct iovec v = { b, 4096 }; int fl = how > 6 ? RWF_DSYNC : 0; bad = (how % 2 ? pwritev2(fa, &v, 1, pg * 4096ul, fl) : aio_write(fa, b, 4096, pg * 4096ul, fl)) != 4096; }
		else bad = pwrite(how == 4 ? fa : fd, b, 4096, pg * 4096ul) != 4096;
		if (how < 3 || how == 5 || how == 6) bad |= how == 0 || how > 4 ? fdatasync(fd) : how == 1 ? fsync(fd) : syncfs(fd);
		if (bad) { say("RC BAD errno %d\n", errno); break; }
		lock(&dk->lock);
		for (uint32_t i = 0; i < dk->nw; i++) for (uint32_t o = 0; o + 4096 <= dk->w[i].n; o += 4096) hit |= !memcmp(wlog + dk->w[i].at + o, b, 4096);
		for (uint32_t o = 0; hit && o < SIZE; o += 4096) hit = !!memcmp(safe + o, b, 4096);	/* what the cleaner copies is still at the old place */
		unlock(&dk->lock);
		lost += hit; if (rnd(2)) usleep(rnd(3000));
	}
	if (pid) { kill(pid, 9); waitpid(pid, &st, 0); }
	say("RC END bad=%ld syncs=%ld flushes=%ld\n", lost, n, dk->flushes);
	stop(); return 0;
}
