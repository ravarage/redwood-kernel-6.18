/* Check for QEMU: drivers/md/dm-default-key.c, the encryption below /data, on a RAM disk. /plain and /cipher come from
 * run.sh: 8 blocks and the same blocks encrypted by openssl. Prints "ST END bad=<failed checks>". */
#include "nolibc.h"
#include <linux/dm-ioctl.h>
#include <linux/falloc.h>
#include <linux/fs.h>
#define BLK 4096
#define N 8
static int k, ctl, bad, checks;
static char key[129], plain[N * BLK] __attribute__((aligned(4096))), cipher[N * BLK] __attribute__((aligned(4096))), buf[N * BLK] __attribute__((aligned(4096)));
static union { struct dm_ioctl d; char raw[4096]; } u __attribute__((aligned(8)));
static void say(const char *f, ...) { char c[600]; va_list a; int n; va_start(a, f); n = vsnprintf(c, sizeof(c), f, a); va_end(a); write(k, c, n); }
static void want(const char *w, long got, long should) { checks++; if (got != should) { bad++; say("ST BAD %s: %ld, should be %ld\n", w, got, should); } }

static int dm(unsigned long cmd, const char *name, unsigned int flags, const char *type, const char *table, unsigned long len)
{
	struct dm_target_spec *t = (void *)(u.raw + sizeof(u.d));

	memset(&u, 0, sizeof(u)); u.d.version[0] = 4; u.d.data_size = sizeof(u); u.d.data_start = sizeof(u.d); u.d.flags = flags;
	strlcpy(u.d.name, name, sizeof(u.d.name));
	if (table) { u.d.target_count = 1; t->length = len; strlcpy(t->target_type, type, 16); strlcpy((char *)(t + 1), table, 3000); }
	return ioctl(ctl, cmd, &u) < 0 ? -errno : 0;
}
static int load(const char *name, const char *table, unsigned long len) { return dm(DM_TABLE_LOAD, name, 0, "default-key", table, len); }

static int map(const char *name, const char *opts)
{
	char t[600], p[40];

	want("create", dm(DM_DEV_CREATE, name, 0, 0, 0, 0), 0);
	snprintf(t, 600, "aes-xts-plain64 %s 0 /dev/ram0 0 %s", key, opts);
	want("load", load(name, t, 16384), 0); want("resume", dm(DM_DEV_SUSPEND, name, 0, 0, 0, 0), 0);
	dm(DM_DEV_STATUS, name, 0, 0, 0, 0); snprintf(p, 40, "/dev/%s", name); mknod(p, S_IFBLK | 0600, u.d.dev);
	return open(p, O_RDWR | O_DIRECT);
}
static int unmap(const char *name, int fd) { close(fd); return dm(DM_DEV_REMOVE, name, 0, 0, 0, 0); }

/* positioned, because the writers of the load part share the file */
static long put(int fd, int blk, int n) { return syscall(__NR_pwrite64, fd, buf, n * BLK, (long)blk * BLK) < 0 ? -errno : 0; }
static long get(int fd, int blk, int n) { memset(buf, 0x55, sizeof(buf)); return syscall(__NR_pread64, fd, buf, n * BLK, (long)blk * BLK) == n * BLK ? 0 : -1; }
static void magic(int blk) { memcpy(buf + blk * BLK + 1024, "\x10\x20\xf5\xf2", 4); }

int main(void)
{
	static const char big[] = "4 allow_discards sector_size:4096 iv_large_sectors protect_f2fs_superblocks";
	static const char *const broken[] = {
		"", "aes-xts-plain64", "aes-xts-plain64 00 0 /dev/ram0 0", "aes-xts-plain64 KEY 0 /dev/ram0", "aes-cbc-essiv KEY 0 /dev/ram0 0",
		"aes-xts-plain64 KEY x /dev/ram0 0", "aes-xts-plain64 KEY 0 /dev/none 0", "aes-xts-plain64 KEY 0 /dev/ram0 0 1 sector_size:4096",
		"aes-xts-plain64 KEY 0 /dev/ram0 0 2 sector_size:3000 iv_large_sectors", "aes-xts-plain64 KEY 0 /dev/ram0 0 9 a b",
		"aes-xts-plain64 KEY 0 /dev/ram0 0 1 nonsense", "aes-xts-plain64 KEY 0 /dev/ram0 0 3 sector_size:4096",
		"aes-xts-plain64 KEY 0 /dev/ram0 0 1 protect_f2fs_superblocks", "aes-xts-plain64 KEY 0 /dev/ram0 0 1 wrappedkey_v0",
		"aes-xts-plain64 KEY 0 /dev/ram0 8 3 sector_size:4096 iv_large_sectors protect_f2fs_superblocks",
	};
	char t[700], *p; const char *q;
	unsigned long long r[2] = { 0, BLK };
	int f, fd, raw, i, j, n, st;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); k = open("/dev/console", O_WRONLY);
	f = open("/key", O_RDONLY); read(f, key, 128); close(f);
	f = open("/plain", O_RDONLY); want("plain", read(f, plain, sizeof(plain)), sizeof(plain)); close(f);
	f = open("/cipher", O_RDONLY); want("cipher", read(f, cipher, sizeof(cipher)), sizeof(cipher)); close(f);
	raw = open("/dev/ram0", O_RDWR | O_DIRECT); ctl = open("/dev/control", O_RDWR); want("devices", raw >= 0 && ctl >= 0, 1);

	say("ST data on the disk\n");
	memcpy(buf, cipher, sizeof(buf)); want("raw write", put(raw, 0, N), 0);
	fd = map("a", "3 allow_discards sector_size:4096 iv_large_sectors");
	want("read", get(fd, 0, N), 0); want("decrypted", memcmp(buf, plain, sizeof(buf)), 0);
	for (i = 0; i < N; i++) { want("read one", get(fd, i, 1), 0); want("decrypted one", memcmp(buf, plain + i * BLK, BLK), 0); }
	memset(buf, 0, sizeof(buf)); put(raw, 0, N);
	memcpy(buf, plain, sizeof(buf)); want("write", put(fd, 0, N), 0); fsync(fd);
	want("raw read", get(raw, 0, N), 0); want("encrypted", memcmp(buf, cipher, sizeof(buf)), 0);
	r[0] = 0; want("discard without the guard", ioctl(fd, BLKDISCARD, r), 0);
	want("remove", unmap("a", fd), 0);

	say("ST guard of the superblocks\n");
	fd = map("b", big);
	memset(buf, 0x11, sizeof(buf)); magic(0); magic(1);
	want("both", put(fd, 0, 2), 0); want("both and more", put(fd, 0, N), 0); want("flush", fsync(fd), 0);
	memmove(buf, buf + BLK, BLK); want("first", put(fd, 0, 1), 0); want("second", put(fd, 1, 1), 0);
	memset(buf, 0, sizeof(buf));
	want("zero first", put(fd, 0, 1), -EIO); want("zero second", put(fd, 1, 1), -EIO); want("zero many", put(fd, 0, N), -EIO); want("zero from second", put(fd, 1, 3), -EIO);
	magic(0); want("second bad", put(fd, 0, 2), -EIO);
	for (i = 0; i < 2; i++) {
		r[0] = i * BLK; want("discard", ioctl(fd, BLKDISCARD, r) < 0, 1); want("zeroout", ioctl(fd, BLKZEROOUT, r) < 0, 1); want("secure discard", ioctl(fd, BLKSECDISCARD, r) < 0, 1);
	}
	want("read back", get(fd, 0, 2), 0); want("still there", !memcmp(buf + 1024, "\x10\x20\xf5\xf2", 4) && !memcmp(buf + BLK + 1024, "\x10\x20\xf5\xf2", 4) && buf[0] == 0x11, 1);
	memset(buf, 0x22, sizeof(buf)); want("other blocks", put(fd, 2, 4), 0); r[0] = 2 * BLK; want("other discard", ioctl(fd, BLKDISCARD, r), 0);
	want("status", dm(DM_TABLE_STATUS, "b", DM_STATUS_TABLE_FLAG, 0, 0, 0), 0); p = u.raw + u.d.data_start + sizeof(struct dm_target_spec);
	want("no key in the table", !!strstr(p, key), 0); want("options in the table", !!strstr(p, " 4 allow_discards sector_size:4096 iv_large_sectors protect_f2fs_superblocks"), 1);

	say("ST broken tables\n");
	dm(DM_DEV_CREATE, "c", 0, 0, 0, 0);
	for (i = 0; i < (int)(sizeof(broken) / sizeof(*broken)); i++) {
		for (q = broken[i], j = 0; *q; q++) if (!strncmp(q, "KEY", 3)) { memcpy(t + j, key, 128); j += 128; q += 2; } else t[j++] = *q;
		t[j] = 0; n = load("c", t, 16384); checks++; if (!n) { bad++; say("ST BAD table accepted: %s\n", broken[i]); }
	}
	want("remove", dm(DM_DEV_REMOVE, "c", 0, 0, 0, 0), 0);

	/* four writers, each on its own block, while the mapping is suspended and resumed */
	say("ST load\n");
	for (i = 0; i < 4; i++) if (!fork()) {
		for (j = n = 0; j < 1500; j++) { memset(buf, j + i, BLK); if (put(fd, 8 + i * 9, 1) || get(fd, 8 + i * 9, 1) || buf[0] != (char)(j + i) || buf[4095] != (char)(j + i)) n = 1; }
		_exit(n);
	}
	for (i = 0; i < 40; i++) { want("suspend", dm(DM_DEV_SUSPEND, "b", DM_SUSPEND_FLAG, 0, 0, 0), 0); msleep(5); want("resume", dm(DM_DEV_SUSPEND, "b", 0, 0, 0, 0), 0); msleep(10); }
	for (i = 0; i < 4; i++) { wait(&st); want("writer", st, 0); }
	want("remove", unmap("b", fd), 0);
	say("ST checks %d\nST END bad=%d\n", checks, checks > 100 ? bad : -1);
	msleep(200); reboot(RB_POWER_OFF); return 0;
}
