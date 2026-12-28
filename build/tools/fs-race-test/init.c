/* One task writes blocks and calls fdatasync(), another one syncs the same file. bad = blocks that were not safe when fdatasync() returned. */
#include "../fs-lib.h"
#include <signal.h>
int main(void)
{
	static uint8_t b[4096]; int fd, pid, st; long n = 0, lost = 0; time_t end;

	start(); if (disk_start() || mount("/dev/x", "/mnt", fs, 0, "")) { say("RC END bad=1 syncs=0 errno %d\n", errno); stop(); }
	mkdir("/mnt/e", 0755); fd = open("/mnt/e/f", O_RDWR | O_CREAT, 0644);
	for (int i = 0; i < 64; i++) (void)!write(fd, b, 4096);
	fsync(fd); sync();
	if (!(pid = fork())) { seed(arg("seed", 1) + 9); for (;;) { fdatasync(fd); usleep(rnd(6000)); } }
	for (end = time(0) + arg("secs", 60); time(0) < end; n++) {
		int hit = 0;

		for (int i = 0; i < 4096; i += 4) *(uint32_t *)(b + i) = rnd(~0u);
		if (pwrite(fd, b, 4096, rnd(64) * 4096ul) != 4096 || fdatasync(fd)) { say("RC BAD errno %d\n", errno); break; }
		lock(&dk->lock);
		for (uint32_t i = 0; i < dk->nw; i++) for (uint32_t o = 0; o + 4096 <= dk->w[i].n; o += 4096) hit |= !memcmp(wlog + dk->w[i].at + o, b, 4096);
		unlock(&dk->lock);
		lost += hit; if (rnd(2)) usleep(rnd(3000));
	}
	kill(pid, 9); waitpid(pid, &st, 0);
	say("RC END bad=%ld syncs=%ld flushes=%ld\n", lost, n, dk->flushes);
	stop(); return 0;
}
