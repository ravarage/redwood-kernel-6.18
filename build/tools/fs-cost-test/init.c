/* what saving costs: flushes, writes and time per operation */
#include "../fs-lib.h"
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
int main(void)
{
	static uint8_t b[65536]; static const char *const what[] = { "overwrite 4k + fdatasync", "append 4k + fsync", "new file 16k + fsync + rename", "sqlite: journal, db, both fsync", "atomic write as Android sqlite", "nothing changed + fsync", "write 64k no sync" };

	start(); if (disk_start() || mount("/dev/x", "/mnt", fs, 0, opts)) { say("CT END bad=1 errno %d\n", errno); stop(); }
	mkdir("/mnt/e", 0755); int fd = open("/mnt/e/f", O_RDWR | O_CREAT, 0644), j = open("/mnt/e/j", O_RDWR | O_CREAT, 0644), a;
	for (int i = 0; i < 16; i++) (void)!write(fd, b, 65536); (void)!write(j, b, 65536); sync();
	for (int k = 0; k < 7; k++) {
		int n = 0; long f0 = dk->flushes, w0 = dk->writes, u0 = dk->fuas; double t = now();
		for (; n < 600; n++) {
			*(int *)b = n;
			switch (k) {
			case 0: (void)!pwrite(fd, b, 4096, rnd(256) * 4096ul); fdatasync(fd); break;
			case 1: a = open("/mnt/e/log", O_WRONLY | O_CREAT | O_APPEND, 0644); (void)!write(a, b, 4096); fsync(a); close(a); break;
			case 2: a = open("/mnt/e/new", O_WRONLY | O_CREAT | O_TRUNC, 0644); (void)!write(a, b, 16384); fsync(a); close(a); rename("/mnt/e/new", "/mnt/e/prefs"); break;
			case 3: (void)!pwrite(j, b, 8192, 0); fdatasync(j); (void)!pwrite(fd, b, 4096, rnd(256) * 4096ul); fdatasync(fd); break;
			case 4: if (ioctl(fd, _IO(0xf5, 1))) continue; for (int i = 0; i < 3; i++) (void)!pwrite(fd, b, 4096, rnd(256) * 4096ul); ioctl(fd, _IO(0xf5, 2)); break;
			case 5: fsync(fd); break;
			case 6: (void)!pwrite(fd, b, 65536, rnd(16) * 65536ul); break;
			}
		}
		t = now() - t; say("CT  %-34s %7.0f us  %.2f flushes  %.2f writes  %.2f fua\n", what[k], t / n * 1e6, (double)(dk->flushes - f0) / n, (double)(dk->writes - w0) / n, (double)(dk->fuas - u0) / n);
		sync();
	}
	say("CT END bad=0 ops=%d\n", 4200); stop(); return 0;
}
