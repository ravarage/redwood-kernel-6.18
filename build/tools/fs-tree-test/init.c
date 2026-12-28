// SPDX-License-Identifier: GPL-2.0
/*
 * Names. Files and folders are made, linked, renamed, swapped and deleted at random, some of them in folders that ignore
 * case and are encrypted, as /sdcard on the phone is, and compared with a list in memory: every lookup, the listing of the
 * folders, the number of links, a small content and an attribute; after dropping the caches and after a mount too. Runs as
 * /init in QEMU, "fs=", "opts=", "seed=" and "secs=" on the kernel command line. Prints "TR END bad=0 ops=N" at the end.
 */
#include "../fs-lib.h"
#include <ctype.h>
#include <dirent.h>
#include <strings.h>
#include <sys/xattr.h>
#include <linux/fs.h>

#define DIRS	6
#define NAMES	120	/* per folder */
#define INODES	900
#define HIST	4000
#define SHOWN	16

/* folders 0..DIRS-1 are fixed, with these properties */
static struct { const char *name; int fold, enc; } top[DIRS] = {
	{ "plain" }, { "plain2" }, { "fold", 1 }, { "fold2", 1 }, { "enc", 0, 1 }, { "foldenc", 1, 1 },
};
struct entry { char name[64]; int ino; };		/* ino: index of the inode, -1: no entry */
struct inode {
	int links, dir; uint32_t data, attr;	/* attr 0: none */
	int changed, dropped, kept;		/* since the last sync(): content or attribute, a name less, fsync() */
	char at[72]; int reused;		/* the name it had when it was last safe, and whether another file got that name */
};
static struct entry e[DIRS][NAMES];
static struct inode in[INODES], old_in[INODES];		/* old: at the last sync() */
static struct entry old_e[DIRS][NAMES];
static char touched[20000][84];			/* names that changed since then */
static int ntouched, cuts, given_up;
static char hist[HIST][200];
static unsigned int nh;
static int bad, links = 1, attrs = 1, foldall;

static void note(const char *fmt, ...) { va_list a; va_start(a, fmt); vsnprintf(hist[nh++ % HIST], 200, fmt, a); va_end(a); }
#define BAD(...) do { bad++; say("TR BAD " __VA_ARGS__); for (unsigned int h_ = nh > SHOWN ? nh - SHOWN : 0; h_ < nh; h_++) say("TR   %s\n", hist[h_ % HIST]); } while (0)

static const char *path(const char *at, int d) { static char b[4][40]; static int n; snprintf(b[++n % 4], 40, "%s/%s", at, top[d].name); return b[n % 4]; }

static int folds(int d) { return top[d].fold || foldall; }

/* a few names, so that they meet often; some long, some in other scripts, upper and lower case mixed */
static void name(char *b)
{
	static const char *base[] = { "a", "File", "photo_", "IMG-2026", "a_rather_long_name_of_a_file_as_apps_make_them_", "\xc3\xa4\xc3\xb6", "\xd9\x83\xd9\x88\xd8\xb1\xd8\xaf\xdb\x8c", "x.tmp" };

	sprintf(b, "%s%d", base[rnd(8)], rnd(rnd(4) ? 6 : 40));
	for (int i = 0; b[i]; i++) if (isalpha((unsigned char)b[i]) && !rnd(4)) b[i] ^= 32;
}
static int find_in(struct entry *l, const char *n, int fold)
{
	for (int i = 0; i < NAMES; i++) if (l[i].ino >= 0 && !(fold ? strcasecmp(l[i].name, n) : strcmp(l[i].name, n))) return i;
	return -1;
}
static int find(int d, const char *n) { return find_in(e[d], n, folds(d)); }
static int room(int d) { for (int i = 0; i < NAMES; i++) if (e[d][i].ino < 0) return i; return -1; }
static int newino(void) { for (int i = 0; i < INODES; i++) if (!in[i].links) return i; return -1; }
static void drop(int i) { in[i].links--; in[i].dropped = 1; }

static void check_file(const char *p, int i, const char *when)
{
	struct stat st; uint32_t v = 0; int fd;

	if (lstat(p, &st)) { BAD("%s: %s: errno %d\n", when, p, errno); return; }
	if (S_ISDIR(st.st_mode) != in[i].dir) { BAD("%s: %s: wrong type\n", when, p); return; }
	if (in[i].dir) return;
	if (links && st.st_nlink != in[i].links) BAD("%s: %s: %d links, not %d\n", when, p, (int)st.st_nlink, in[i].links);
	fd = open(p, O_RDONLY); if (fd < 0 || read(fd, &v, 4) != 4 || v != in[i].data) BAD("%s: %s: holds %08x, not %08x\n", when, p, v, in[i].data);
	if (attrs) { v = 0; if (fgetxattr(fd, "user.t", &v, 4) != 4) v = 0; if (v != in[i].attr) BAD("%s: %s: attribute %08x, not %08x\n", when, p, v, in[i].attr); }
	close(fd);
}

static void check_all(const char *when)
{
	for (int d = 0; d < DIRS && bad < 5; d++) {
		static char seen[NAMES]; char p[300]; struct dirent *de; DIR *h = opendir(path("/mnt", d)); int n = 0;

		if (!h) { BAD("%s: %s: errno %d\n", when, top[d].name, errno); continue; }
		memset(seen, 0, sizeof(seen));
		while ((de = readdir(h))) {
			int i;

			if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
			i = find(d, de->d_name);
			if (i < 0 || strcmp(e[d][i].name, de->d_name)) BAD("%s: %s lists %s, which should %s\n", when, top[d].name, de->d_name, i < 0 ? "not be there" : e[d][i].name);
			else if (seen[i]++) BAD("%s: %s lists %s twice\n", when, top[d].name, de->d_name);
			n++;
			if (bad >= 5) break;
		}
		closedir(h);
		for (int i = 0; i < NAMES && bad < 5; i++) if (e[d][i].ino >= 0) {
			if (!seen[i]) BAD("%s: %s does not list %s\n", when, top[d].name, e[d][i].name);
			snprintf(p, 300, "%s/%.63s", path("/mnt", d), e[d][i].name); check_file(p, e[d][i].ino, when);
		}
	}
}

static int domount(const char *dev, const char *at)
{
	int first;

	if (mount(dev, at, fs, 0, opts)) return -1;
	first = access(path(at, 0), F_OK);
	for (int d = 0; d < DIRS; d++) {
		if (first) mkdir(path(at, d), 0755);
		if (top[d].enc && !foldall && give_key(path(at, d))) { if (!first) return -1; top[d].enc = 0; say("TR %s is not encrypted, errno %d\n", top[d].name, errno); }
		if (first && top[d].fold && !foldall) {
			int f = 0, fd = open(path(at, d), O_RDONLY);

			ioctl(fd, FS_IOC_GETFLAGS, &f); f |= FS_CASEFOLD_FL;
			if (ioctl(fd, FS_IOC_SETFLAGS, &f)) { top[d].fold = 0; say("TR %s does not ignore case, errno %d\n", top[d].name, errno); }
			close(fd);
		}
	}
	return 0;
}

/* ---- power cuts (cut=1) ---- */
static void touch(int d, const char *n) { if (ntouched < 20000) snprintf(touched[ntouched++], 84, "%d/%s", d, n); }
static void safe_name(int i, int d, const char *n) { snprintf(in[i].at, 72, "%d/%.63s", d, n); in[i].reused = 0; }
static void got_name(int i, int d, const char *n)	/* a file gets this name: whose was it? */
{
	char b[72];

	snprintf(b, 72, "%d/%.63s", d, n);
	for (int x = 0; x < INODES; x++) if (x != i && in[x].links && !strcasecmp(in[x].at, b)) in[x].reused = 1;
}
static int is_touched(int d, const char *n)
{
	char b[72];

	snprintf(b, 72, "%d/%s", d, n);
	for (int i = 0; i < ntouched; i++) if (!strcasecmp(touched[i], b)) return 1;
	return ntouched == 20000;
}
static void synced(void)
{
	sync(); note("sync");
	for (int i = 0; i < INODES; i++) in[i].changed = in[i].dropped = in[i].kept = 0;
	for (int d = 0; d < DIRS; d++) for (int i = 0; i < NAMES; i++) if (e[d][i].ino >= 0) safe_name(e[d][i].ino, d, e[d][i].name);
	memcpy(old_e, e, sizeof(e)); memcpy(old_in, in, sizeof(in)); ntouched = 0;
}

static void power_cut(void)
{
	static char seen[DIRS][NAMES], found[INODES]; char what[80], p[300]; int how = rnd(5);

	cut_disk(how, what, sizeof(what)); cuts++;
	mkdir("/cut", 0755);
	if (domount("/dev/loop0", "/cut")) { BAD("cut %d (%s): no mount, errno %d\n", cuts, what, errno); return; }
	memset(seen, 0, sizeof(seen)); memset(found, 0, sizeof(found));
	for (int d = 0; d < DIRS && bad < 5; d++) {
		DIR *h = opendir(path("/cut", d)); struct dirent *de; int i;

		if (!h) { BAD("cut %d (%s): %s, errno %d\n", cuts, what, top[d].name, errno); continue; }
		while ((de = readdir(h)) && bad < 5) {
			struct stat st; uint32_t v = 0; int fd;

			if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
			snprintf(p, 300, "%s/%s", path("/cut", d), de->d_name);
			if (foldall) {	/* FAT has no journal: a name can be there in part, but the other files must not suffer */
				i = find_in(old_e[d], de->d_name, 1);
				if (i < 0 || is_touched(d, de->d_name)) continue;
			}
			if (lstat(p, &st)) { BAD("cut %d (%s): %s is listed only, errno %d\n", cuts, what, p, errno); continue; }
			if (!S_ISDIR(st.st_mode)) {
				fd = open(p, O_RDONLY); (void)!read(fd, &v, 4); close(fd);
				for (int n = 0; n < INODES; n++) if (!in[n].dir && in[n].links && in[n].data == v) found[n] = 1;
			}
			for (i = 0; i < NAMES && (old_e[d][i].ino < 0 || strcmp(old_e[d][i].name, de->d_name)); i++) ;
			if (is_touched(d, de->d_name)) { if (i < NAMES) seen[d][i] = 1; continue; }
			if (i == NAMES) { BAD("cut %d (%s): %s was not there\n", cuts, what, p); continue; }
			if (seen[d][i]++) BAD("cut %d (%s): %s is listed twice\n", cuts, what, p);
			i = old_e[d][i].ino;
			if (old_in[i].dir != S_ISDIR(st.st_mode)) { BAD("cut %d (%s): %s has another type\n", cuts, what, p); continue; }
			if (!old_in[i].dir && !in[i].changed && v != old_in[i].data) BAD("cut %d (%s): %s holds %08x, not %08x\n", cuts, what, p, v, old_in[i].data);
		}
		closedir(h);
		for (i = 0; i < NAMES && bad < 5; i++)
			if (old_e[d][i].ino >= 0 && !seen[d][i] && !is_touched(d, old_e[d][i].name)) BAD("cut %d (%s): %s/%s is gone\n", cuts, what, top[d].name, old_e[d][i].name);
	}
	/* a file that was only renamed is there under one name or the other, and one that was synced itself too */
	for (int n = 0; n < INODES && bad < 5 && !foldall; n++) if (!in[n].dir && in[n].links && !in[n].dropped && !found[n] && ((old_in[n].links && !in[n].changed) || in[n].kept)) {
		const char *nm = "?"; int at = 0;

		for (int d = 0; d < DIRS; d++) for (int i = 0; i < NAMES; i++) if (e[d][i].ino == n) nm = e[d][i].name, at = d;
		/* F2FS promises this only with fsync_mode=strict (xfstests generic/342) */
		if (in[n].reused && !strcmp(fs, "f2fs") && !strstr(opts, "strict")) { given_up++; continue; }
		/* without the key, the recovery of F2FS cannot tell that a deleted name differs only in case: then there are both, and the old one is found */
		{ int o = find_in(old_e[at], nm, 1); if (o >= 0 && !strcmp(fs, "f2fs") && !strcmp(top[at].name, "foldenc") && strcmp(old_e[at][o].name, nm)) { given_up++; continue; } }
		say("TR   it was at %s, name reused %d\n", in[n].at, in[n].reused);
		for (unsigned int h = nh > HIST ? nh - HIST : 0; h < nh; h++) if (strcasestr(hist[h % HIST], nm) || strcasestr(hist[h % HIST], strchr(in[n].at, '/') + 1)) say("TR   %u %s\n", nh - h, hist[h % HIST]);
		BAD("cut %d (%s): file %s/%s with %08x is lost%s\n", cuts, what, top[at].name, nm, in[n].data, in[n].kept ? " after fsync" : "");
	}
	if (umount("/cut")) BAD("umount %d\n", errno);
	keep_disk();
}

static void op(void)
{
	int d = rnd(DIRS), t = rnd(3) ? d : (int)rnd(DIRS), i, j, r, want = 0, k = rnd(16), n; char a[80], b[80], p[300], q[300];

	name(a); name(b); if (k < 14) { touch(d, a); touch(t, b); } snprintf(p, 300, "%s/%s", path("/mnt", d), a); snprintf(q, 300, "%s/%s", path("/mnt", t), b);
	i = find(d, a); j = find(t, b); errno = 0;
	switch (k) {
	case 0 ... 3:	/* a new file, or a new content */
		if (i < 0 && (room(d) < 0 || newino() < 0)) return;
		r = open(p, O_WRONLY | O_CREAT | (k == 0 ? O_EXCL : 0), 0644);
		if (i >= 0 && (k == 0 || in[e[d][i].ino].dir)) want = k == 0 ? EEXIST : EISDIR;
		note("open%s %s = %d", k ? "" : " new", p, r < 0 ? -errno : 0);
		if (r < 0) { if (errno != want) BAD("open %s: errno %d, not %d\n", p, errno, want); return; }
		if (want) { BAD("open %s worked, should be errno %d\n", p, want); close(r); return; }
		if (i < 0) { i = room(d); strcpy(e[d][i].name, a); e[d][i].ino = n = newino(); in[n] = (struct inode){ .links = 1 }; got_name(n, d, a); }
		n = e[d][i].ino; in[n].data = rnd(1 << 30); if (write(r, &in[n].data, 4) != 4) BAD("write %d\n", errno);
		in[n].changed = 1; in[n].kept = !rnd(6) && !fsync(r); if (in[n].kept) { note("fsync"); safe_name(n, d, e[d][i].name); }
		close(r);
		break;
	case 4:
		if (i < 0 && (room(d) < 0 || newino() < 0)) return;
		r = mkdir(p, 0755) ? errno : 0; want = i >= 0 ? EEXIST : 0;
		note("mkdir %s = %d", p, -r);
		if (r != want) { BAD("mkdir %s: %d, not %d\n", p, r, want); return; }
		if (!r) { i = room(d); strcpy(e[d][i].name, a); e[d][i].ino = n = newino(); in[n] = (struct inode){ .links = 1, .dir = 1 }; got_name(n, d, a); }
		break;
	case 5: case 6:
		r = unlink(p) ? errno : 0; want = i < 0 ? ENOENT : in[e[d][i].ino].dir ? EISDIR : 0;
		note("unlink %s = %d", p, -r);
		if (r != want) { BAD("unlink %s: %d, not %d\n", p, r, want); return; }
		if (!r) { drop(e[d][i].ino); e[d][i].ino = -1; }
		break;
	case 7:
		r = rmdir(p) ? errno : 0; want = i < 0 ? ENOENT : !in[e[d][i].ino].dir ? ENOTDIR : 0;
		note("rmdir %s = %d", p, -r);
		if (r != want) { BAD("rmdir %s: %d, not %d\n", p, r, want); return; }
		if (!r) { drop(e[d][i].ino); e[d][i].ino = -1; }
		break;
	case 8 ... 11: {	/* rename, now and then without replacing or as a swap */
		int fl = k == 10 && links ? RENAME_NOREPLACE : k == 11 && links ? RENAME_EXCHANGE : 0, x = i < 0 ? -1 : e[d][i].ino, y = j < 0 ? -1 : e[t][j].ino, same = d == t && i >= 0 && i == j;

		if (!same && y < 0 && room(t) < 0) return;
		r = renameat2(AT_FDCWD, p, AT_FDCWD, q, fl) ? errno : 0;
		note("rename%s %s %s = %d", fl == RENAME_NOREPLACE ? " noreplace" : fl ? " swap" : "", p, q, -r);
		/* what is allowed between folders with and without a key is not the subject here */
		if (r == EXDEV && top[d].enc != top[t].enc) return;
		if (x < 0) want = ENOENT;
		else if (fl == RENAME_NOREPLACE) want = y >= 0 ? EEXIST : 0;
		else if (fl == RENAME_EXCHANGE) want = y < 0 ? ENOENT : 0;
		else if (y >= 0 && x != y && in[x].dir != in[y].dir) want = in[x].dir ? ENOTDIR : EISDIR;
		if (r != want) { BAD("rename %s %s: %d, not %d\n", p, q, r, want); return; }
		if (r || (fl == RENAME_EXCHANGE && x == y)) return;
		if (fl == RENAME_EXCHANGE) { e[d][i].ino = y; e[t][j].ino = x; got_name(y, d, a); got_name(x, t, b); break; }
		if (same) { if (strcmp(a, e[d][i].name) || strcmp(a, b)) { if (folds(d)) strcpy(e[d][i].name, "?"), strcpy(e[d][i].name, a), i = i; } goto look; }
		if (x == y) return;	/* two names of one file: nothing happens */
		if (y >= 0) drop(y); else { j = room(t); strcpy(e[t][j].name, b); }
		e[t][j].ino = x; e[d][i].ino = -1; got_name(x, t, b);
		break;
look:		/* only the case changed, or nothing: take what the file system shows */
		{ DIR *h = opendir(path("/mnt", d)); struct dirent *de; while ((de = readdir(h))) if (!strcasecmp(de->d_name, b)) { if (strcmp(de->d_name, a) && strcmp(de->d_name, b)) say("TR note: %s\n", de->d_name); strcpy(e[d][i].name, de->d_name); } closedir(h); }
		break;
	}
	case 12:
		if (!links || (j < 0 && room(t) < 0)) return;
		r = link(p, q) ? errno : 0;
		note("link %s %s = %d", p, q, -r);
		if (r == EXDEV && top[d].enc != top[t].enc) return;
		want = i < 0 ? ENOENT : j >= 0 ? EEXIST : in[e[d][i].ino].dir ? EPERM : 0;
		if (r != want) { BAD("link %s %s: %d, not %d\n", p, q, r, want); return; }
		if (!r) { j = room(t); strcpy(e[t][j].name, b); e[t][j].ino = e[d][i].ino; in[e[d][i].ino].links++; got_name(e[d][i].ino, t, b); }
		break;
	case 13:
		if (!attrs || i < 0 || in[e[d][i].ino].dir) return;
		n = e[d][i].ino;
		if (in[n].attr && rnd(3) == 0) { r = removexattr(p, "user.t"); in[n].attr = 0; }
		else { static char big[2000]; in[n].attr = 1 + rnd(1 << 30); r = setxattr(p, "user.t", &in[n].attr, 4, 0); if (!rnd(4)) setxattr(p, "user.big", big, rnd(2000), 0); }
		note("attribute %s = %d", p, r ? -errno : 0);
		if (r) BAD("attribute %s: %d\n", p, errno);
		break;
	case 14: case 15:
		r = access(p, F_OK) ? errno : 0;
		if (r != (i < 0 ? ENOENT : 0)) BAD("lookup %s: %d\n", p, r);
		else if (!r) check_file(p, e[d][i].ino, "lookup");
		break;
	}
}

int main(void)
{
	static char buf[1 << 20]; unsigned long ops = 0; int l, fd, with_cuts; ssize_t n; time_t end; const char *dev = "/dev/loop0";

	start(); with_cuts = arg("cut", 0);
	if (strstr(fs, "fat")) links = attrs = 0, foldall = 1;
	for (int d = 0; d < DIRS; d++) for (int i = 0; i < NAMES; i++) e[d][i].ino = -1;
	if (with_cuts) { dev = "/dev/x"; if (disk_start()) BAD("no disk, errno %d\n", errno); }
	else {
		fd = open("/disk", O_RDONLY); l = open("/tmp/i", O_RDWR | O_CREAT, 0600);
		while ((n = read(fd, buf, sizeof(buf))) > 0) (void)!write(l, buf, n);
		close(fd); unlink("/disk"); loop(l);
	}
	if (domount(dev, "/mnt")) { BAD("no mount: %d\n", errno); goto out; }
	synced();
	for (end = time(0) + arg("secs", 60); time(0) < end && bad < 5; ops++) {
		op();
		if (with_cuts) {
			if (!rnd(200)) synced();
			if (!rnd(60)) power_cut();
			continue;
		}
		if (!rnd(300)) { put("/proc/sys/vm/drop_caches", "3"); note("drop caches"); check_all("without caches"); }
		else if (!rnd(300)) check_all("at once");
		else if (!rnd(700)) { if (umount("/mnt") || domount(dev, "/mnt")) { BAD("mount %d\n", errno); break; } note("mount"); check_all("after a mount"); }
	}
	if (umount("/mnt") || domount(dev, "/mnt")) BAD("mount %d\n", errno); else if (bad < 5) check_all("at the end");
	umount("/mnt");
out:
	say("TR END bad=%d ops=%lu cuts=%d renamed-and-lost=%d\n", bad, ops, cuts, given_up);
	stop();
	return 0;
}
