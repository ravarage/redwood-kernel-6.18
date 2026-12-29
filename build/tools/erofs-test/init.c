// SPDX-License-Identifier: GPL-2.0
/*
 * Is what comes out of a compressed EROFS image behind dm-verity right? That is how /system and the other parts of the ROM
 * are read. What a file holds follows from its number, so every read can be compared: at random places, mapped, direct and
 * from start to end, by several processes, with little memory. verity-damage=1: some blocks of the disk are damaged, and a
 * read must then fail or be right. file=1: the image is mounted from its file, as an APEX is, by a task whose files the
 * readers may not use (policy.conf): SELinux must look at who mounted it, not at who reads. "init <folder>" on the host makes the files; as /init in QEMU it prints
 * "ER END bad=0 reads=N".
 */
#include "../fs-lib.h"
#include <dirent.h>
#include <signal.h>
#include <sys/xattr.h>

#define FILES	150
#define MAX	(6u << 20)

static struct { volatile long bad, reads, errors, kind[5]; volatile int stop; } *sh;

static uint32_t mix(uint32_t a, uint32_t b) { uint64_t x = (a * 0x9e3779b97f4a7c15ull) ^ (b * 0xc2b2ae3d27d4eb4full); x ^= x >> 31; x *= 0xbf58476d1ce4e5b9ull; return x >> 29; }

static uint32_t size_of(int i)
{
	switch (i % 5) {
	case 0: return mix(i, 7) % 5000;			/* fits next to the inode, or nearly */
	case 1: return mix(i, 7) % 70000;
	case 2: return (1 + mix(i, 7) % 200) * 4096;
	case 3: return mix(i, 7) % 1000000;
	default: return mix(i, 7) % MAX;
	}
}

/* 512 bytes of file @i: a word list that repeats, zeros, noise, or what another file has at the same place */
static void piece(int i, uint32_t nr, uint8_t *b)
{
	static const char *w[] = { "android", ".permission.", "const-string v0, ", "\n\t<item name=\"", "true\"/>", "libbinder.so", "0x7f0b", "    " };
	uint32_t run = nr / 24, k = mix(i, run) % 8;

	if (i % 7 == 6) { i -= 1; k = mix(i, run) % 8; }		/* a copy of the file before it, for dedupe */
	if (k == 0) memset(b, 0, 512);
	else if (k == 1) for (int j = 0; j < 512; j += 4) { uint32_t v = mix(i * 100003 + nr, j); memcpy(b + j, &v, 4); }
	else for (int j = 0, n = 0; j < 512; n++) {
		const char *s = w[mix(i + nr / (k > 5 ? 8 : 1), n) % 8];

		for (; *s && j < 512; s++) b[j++] = *s;
	}
}

static int host(const char *dir)
{
	char p[300]; uint8_t b[512]; FILE *f;

	for (int i = 0; i < FILES; i++) {
		uint32_t l = size_of(i);

		if (i % 30 == 0) { snprintf(p, 300, "%s/d%d", dir, i / 30); mkdir(p, 0755); }
		snprintf(p, 300, "%s/d%d/f%d", dir, i / 30, i); f = fopen(p, "w");
		for (uint32_t o = 0; o < l; o += 512) { piece(i, o / 512, b); fwrite(b, 1, l - o < 512 ? l - o : 512, f); }
		if (fclose(f)) return 1;
		if (setxattr(p, "user.nr", &i, 4, 0)) return 1;
	}
	snprintf(p, 300, "%s/many", dir); mkdir(p, 0755);
	for (int i = 0; i < 2000; i++) { snprintf(p, 300, "%s/many/a_name_that_is_not_short_%d", dir, i); if (symlink(p + strlen(dir), p)) return 1; }
	return 0;
}

static void bad(const char *what, int i, uint32_t o) { if (__sync_fetch_and_add(&sh->bad, 1) < 10) say("ER BAD file %d (size %u): %s at %u, errno %d\n", i, size_of(i), what, o, errno); }

static int same(int i, uint32_t o, const uint8_t *got, uint32_t n)
{
	uint8_t b[512];

	for (uint32_t x = 0, c; x < n; x += c) {
		uint32_t in = (o + x) % 512;

		c = 512 - in; if (c > n - x) c = n - x;
		piece(i, (o + x) / 512, b);
		if (memcmp(b + in, got + x, c)) { for (uint32_t y = 0; y < c; y++) if (b[in + y] != got[x + y]) { bad("wrong byte", i, o + x + y); return 0; } }
	}
	return 1;
}

static void reader(int damage)
{
	static uint8_t raw[(1 << 20) + 4096]; uint8_t *buf = (uint8_t *)(((uintptr_t)raw + 4095) & ~4095ul); char p[64], q[64];

	while (!sh->stop && sh->bad < 10) {
		int i = rnd(FILES), k = rnd(5), fd; uint32_t l = size_of(i), o = l ? rnd(l) : 0, n = 1 + rnd(rnd(2) ? 5000 : 1 << 20), nr = -1; ssize_t r;

		snprintf(p, 64, "/mnt/d%d/f%d", i / 30, i);
		fd = open(p, O_RDONLY | (k == 3 ? O_DIRECT : 0));
		if (fd < 0) { if (damage && errno == EIO) { sh->errors++; continue; } if (k != 3 || errno != EINVAL) bad("open", i, 0); continue; }
		if (n > l - o) n = l - o;
		if (k == 4) { o = 0; n = l; } else if (k == 3) { o &= ~4095u; n = (n + 4095) & ~4095u; }
		if (k == 2 && !damage && n) {			/* mapped: a damaged block would be a signal here */
			uint8_t *m = mmap(0, l, PROT_READ, MAP_SHARED, fd, 0);

			if (m == MAP_FAILED) bad("mmap", i, 0); else { same(i, o, m + o, n); munmap(m, l); }
		} else for (uint32_t x = 0; x < n; x += r) {
			r = pread(fd, buf, n - x < 1 << 20 ? n - x : 1 << 20, o + x);
			if (r < 0 && damage && errno == EIO) { sh->errors++; break; }
			if (r <= 0) { if (k != 3) bad(r ? "read" : "short", i, o + x); break; }
			if (!same(i, o + x, buf, r)) break;
			if (k == 3) break;
		}
		if (!rnd(4)) posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
		if (!rnd(20) && (fgetxattr(fd, "user.nr", &nr, 4) != 4 || nr != i) && !damage) bad("attribute", i, nr);
		if (!rnd(20)) {
			i = rnd(2000); snprintf(p, 64, "/mnt/many/a_name_that_is_not_short_%d", i); r = readlink(p, q, 63);
			if (!(r < 0 && damage) && (r != strlen(p + 4) || memcmp(q, p + 4, r))) bad("link", 0, i);
		}
		close(fd); __sync_fetch_and_add(&sh->reads, 1); __sync_fetch_and_add(&sh->kind[k], 1);
	}
	exit(0);
}

/* Loads /policy: this task is opener_t from now on */
static int load_policy(void)
{
	static char b[65536]; int f = open("/policy", O_RDONLY), n = read(f, b, sizeof(b)), l, r;

	close(f); mkdir("/sys", 0755); mount("s", "/sys", "sysfs", 0, 0);
	if (mount("s", "/sys/fs/selinux", "selinuxfs", 0, 0)) return -1;
	l = open("/sys/fs/selinux/load", O_WRONLY); r = write(l, b, n); close(l);
	return r != n;
}

/* This task is reader_t from now on. @image was opened by opener_t: using it must fail, or the policy does nothing. */
static void other_domain(int image)
{
	char b; int f = open("/proc/self/attr/current", O_WRONLY), n = write(f, "u:r:reader_t", 12);

	close(f);
	if (n != 12 || pread(image, &b, 1, 0) != -1 || errno != EACCES) bad("policy", 0, n);
}

int main(int argc, char **argv)
{
	static uint8_t b[1 << 20];
	char table[200], root[65] = "", *p; unsigned long blocks, secs, sd; int fd, l, st, damage, n = 0, file; ssize_t r; pid_t hog; struct dirent *de; DIR *h;

	if (getpid() != 1) return argc < 2 || host(argv[1]);
	start(); blocks = arg("blocks", 0); secs = arg("secs", 40); sd = arg("seed", 1); damage = arg("verity-damage", 0);
	if ((p = strstr(cmdline, " root="))) sscanf(p, " root=%64s", root);
	sh = mem(sizeof(*sh));
	mkdir("/d", 0755); mount("t", "/d", "ramfs", 0, 0);	/* so that the image itself is not swapped or dropped */
	fd = open("/disk", O_RDONLY); l = open("/d/i", O_RDWR | O_CREAT, 0600);
	while ((r = read(fd, b, sizeof(b))) > 0) (void)!write(l, b, r);
	close(fd); unlink("/disk");
	if (damage) for (int i = 0; i < 40; i++) { off_t o = (off_t)(20 + rnd(blocks - 20)) * 4096 + rnd(4096); (void)!pread(l, b, 1, o); b[0] ^= 1 << rnd(8); (void)!pwrite(l, b, 1, o); }
	if ((file = arg("file", 0))) {
		close(l); l = open("/d/i", O_RDONLY);
		if (load_policy()) bad("load policy", 0, 0);
		if (mount("/d/i", "/mnt", "erofs", MS_RDONLY, opts)) { bad("mount", 0, 0); goto out; }
		goto mounted;
	}
	if (loop(l)) bad("loop", 0, 0);
	sprintf(table, "1 7:0 7:0 4096 4096 %lu %lu sha256 %s -%s", blocks, blocks, root, sd & 1 ? " 1 ignore_zero_blocks" : "");
	if (dm("v", "/dev/v", DM_READONLY_FLAG, blocks * 8, "verity", table)) bad("dm", 0, 0);
	if (mount("/dev/v", "/mnt", "erofs", MS_RDONLY, opts)) { if (!damage) bad("mount", 0, 0); goto out; }
mounted:
	if (file && !(fd = fork())) { other_domain(l); h = opendir("/mnt/many"); if (!h || !readdir(h)) bad("listing as another domain", 0, 0); exit(0); }
	if (file) waitpid(fd, &st, 0);
	h = opendir("/mnt/many"); while (h && (de = readdir(h))) n++;
	if (h) closedir(h);
	if (n != 2002 && !damage) bad("listing", 0, n);
	for (int i = 0; i < 6; i++) if (!fork()) { seed(sd * 100 + i); if (file) other_domain(l); reader(damage); }
	if (!(hog = fork())) {	/* takes and gives back memory, so that pages and compressed pages are reclaimed all the time */
		for (;;) { size_t m = (size_t)(arg("hog", 200)) << 20; char *x = mmap(0, m, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); for (size_t o = 0; o < m; o += 4096) x[o] = 1; munmap(x, m); usleep(20000); }
	}
	for (time_t end = time(0) + secs; time(0) < end && sh->bad < 10; ) { usleep(700000); if (!rnd(4)) put("/proc/sys/vm/drop_caches", rnd(2) ? "3" : "1"); }
	sh->stop = 1; kill(hog, 9);
	while (wait(&st) > 0) if (st && WTERMSIG(st) != 9) { errno = st; bad("a reader died", 0, 0); }
	if (umount("/mnt")) bad("umount", 0, 0);
out:
	say("ER END bad=%ld reads=%ld (random %ld, %ld, mapped %ld, direct %ld, whole %ld) errors=%ld\n", sh->bad, sh->reads, sh->kind[0], sh->kind[1], sh->kind[2], sh->kind[3], sh->kind[4], sh->errors);
	stop();
	return 0;
}
