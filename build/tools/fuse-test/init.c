/* A FUSE server and its users in one QEMU guest: on the phone all of /sdcard is FUSE.
 * Files are cached, passed through to a backing file, or direct I/O. Workers write, map, truncate and splice them and know
 * what each page must hold; others list the directory, create and delete files, get killed during a read, and invalidate
 * inodes and names. One directory is served by the kernel from a backing one, the way FUSE-BPF does Android/data. One round without and one with the write-back cache. Each round ends with the server killed under
 * load: everybody gets an error, nobody hangs, and both file systems unmount (nothing is still held).
 * Prints "ST END bad=<n>". */
#include "nolibc.h"
#include <linux/fuse.h>
#include <linux/android_fuse.h>
#include <linux/aio_abi.h>
#define PG 4096UL
#define NF 24		/* checked files, node 2.. */
#define NT 8		/* files that come and go, node 100.. */
#define GROW 50		/* its size changes behind the kernel's back */
#define NS_FILES 64	/* looked up in it by several at once */
#define TREE 60		/* a directory that the kernel serves itself from a backing one (FUSE-BPF) */
#define NP 64		/* pages a file */
#define NW 4
#define NS 4
#define BUF (1024 * 1024 + PG)
typedef unsigned long u;
typedef unsigned char c8;
enum { CACHED, PASS, DIRECT, CACHED2 };

struct shared {
	volatile u bad, state, writeback, size, seen, splices, passes, work[12], ops[64];
	volatile long lookups[128], gen[NT], there[NT];
	volatile int lock, opens[128], id[128];
} static *sh;
static int log, fd, back[128];
static u rs = 88172645463325252UL;

#define setresuid_(u) syscall(__NR_setresuid, u, u, u)
static u rnd(u n){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (rs >> 11) % n; }
static void say(const char *f, ...)
{
	char b[400]; va_list a; int n;

	va_start(a, f); n = vsnprintf(b, sizeof b, f, a); va_end(a);
	write(log, b, n);
}
static void bad(const char *w, long a, long b, long c)
{
	if (__sync_fetch_and_add(&sh->bad, 1) < 200)
		say("ST BAD %s %ld %ld %ld\n", w, a, b, c);
}
#define FAIL(...) do { if (!sh->state) bad(__VA_ARGS__); else _exit(0); } while (0)

static long pr(int f, void *b, u n, u o){ return syscall(__NR_pread64, f, b, n, o); }
static long pw(int f, const void *b, u n, u o){ return syscall(__NR_pwrite64, f, b, n, o); }
static int rename(const char *a, const char *b){ long r = syscall(__NR_renameat2, AT_FDCWD, a, AT_FDCWD, b, 0L); return r; }
static long readlink(const char *p, char *b, u n){ return syscall(__NR_readlinkat, AT_FDCWD, p, b, n); }
static long cut(int f, u n){ return syscall(__NR_ftruncate, f, n); }
static long splice_(int a, int b, u n, int fl){ return syscall(__NR_splice, a, 0L, b, 0L, n, fl); }
static int size_of(const char *p, u *n)
{
	struct statx s;

	if (syscall(__NR_statx, AT_FDCWD, p, 0, 0x7ff, &s) < 0)
		return -errno;
	*n = s.stx_size;
	return 0;
}
static void put(const char *p, const char *v){ int f = open(p, O_WRONLY); if (f >= 0) { write(f, v, strlen(v)); close(f); } }
static char *name(char *b, const char *d, int id)
{
	sprintf(b, "%s/%c%d", d, id == GROW ? 'g' : id >= 100 ? 't' : 'f', id >= 100 ? id - 100 : id == GROW ? 0 : id - 2);
	return b;
}
static int kind(int id){ return id >= 100 ? id & 1 : id == GROW ? CACHED : (id - 2) & 3; }

/* ---- server ---- */
static c8 *in, *out;

static void reply(u unique, int err, u n)
{
	struct fuse_out_header *h = (void *)out;

	h->len = sizeof(*h) + n; h->error = err; h->unique = unique;
	while (write(fd, out, h->len) < 0 && errno != ENOENT && sh->state < 2) {
		int e = errno;

		bad("reply", e, err, n);
		if (e != ENOMEM) break;	/* a request without an answer blocks its user for ever */
		msleep(1);
	}
}
static void attr(struct fuse_attr *a, int id)
{
	struct statx s = {0};

	memset(a, 0, sizeof(*a));
	a->ino = id; a->nlink = 1; a->blksize = PG; a->mode = id == 1 || id == TREE ? S_IFDIR | 0755 : S_IFREG | 0644;
	if (id == GROW) {
		a->size = sh->size;
	} else if (id > 1) {
		syscall(__NR_statx, back[id], "", AT_EMPTY_PATH, 0x7ff, &s);
		a->size = s.stx_size; a->blocks = s.stx_blocks;
		a->mtime = s.stx_mtime.tv_sec; a->mtimensec = s.stx_mtime.tv_nsec;
	}
}
static int find(const char *n)
{
	int i = atoi(n + 1);

	if (n[0] == 'f' && i < NF)
		return i + 2;
	if (n[0] == 'g')
		return GROW;
	if (n[0] == 'd')
		return TREE;
	if (n[0] == 't' && i < NT && sh->there[i])
		return i + 100;
	return 0;
}
static void entry(struct fuse_entry_out *e, int id)
{
	memset(e, 0, sizeof(*e));
	e->nodeid = id; e->generation = id >= 100 ? sh->gen[id - 100] : 0;
	e->entry_valid = e->attr_valid = rnd(4) ? 1000 : 0;
	__sync_fetch_and_add(&sh->lookups[id], 1);
	attr(&e->attr, id);
}
static void forget(int id, long n)
{
	if (id > 1 && __sync_sub_and_fetch(&sh->lookups[id], n) < 0)
		bad("forgotten too often", id, n, sh->lookups[id]);
}
/* all opens of a file must name the same backing id */
static int backing(int id, int n)
{
	struct fuse_backing_map m = { .fd = back[id] };
	int r;

	while (__sync_lock_test_and_set(&sh->lock, 1)) usleep(10);
	if (n > 0 && !sh->opens[id]) {
		sh->id[id] = ioctl(fd, FUSE_DEV_IOC_BACKING_OPEN, &m);
		if (sh->id[id] <= 0 && sh->state < 2)
			bad("backing open", id, sh->id[id], errno);
	}
	sh->opens[id] += n; r = sh->id[id];
	if (!sh->opens[id] && ioctl(fd, FUSE_DEV_IOC_BACKING_CLOSE, &r) && sh->state < 2)
		bad("backing close", id, r, errno);
	__sync_lock_release(&sh->lock);
	return r;
}
static void opened(struct fuse_open_out *o, int id)
{

	memset(o, 0, sizeof(*o));
	if (kind(id) == DIRECT) {
		o->open_flags = FOPEN_DIRECT_IO;
	} else if (kind(id) == PASS) {
		o->backing_id = backing(id, 1);
		o->open_flags = FOPEN_PASSTHROUGH;
		sh->passes++;
	} else if (rnd(2)) {
		o->open_flags = FOPEN_KEEP_CACHE;
	}
}
/* the way libfuse answers a read: header and file pages through a pipe, pages moved when possible */
static int splice_reply(int id, u unique, u n, u off)
{
	static int p[2]; 
	struct fuse_out_header *h = (void *)out;
	struct { void *b; u n; } v = { h, sizeof(*h) };
	long r, o = off;

	if (!p[0]) {
		pipe(p);
		syscall(__NR_fcntl, p[1], 1031 /* F_SETPIPE_SZ */, 1 << 21);
	}
	h->len = sizeof(*h) + n; h->error = 0; h->unique = unique;
	if (syscall(__NR_vmsplice, p[1], &v, 1L, 0L) != sizeof(*h))
		return bad("vmsplice", errno, 0, 0), 0;
	for (u t = 0; t < n; t += r) {
		r = syscall(__NR_splice, back[id], &o, p[1], 0L, n - t, 1 /* MOVE */);
		if (r <= 0) {	/* truncated meanwhile: start again with an empty pipe */
			close(p[0]); close(p[1]); p[0] = 0;
			return 0;
		}
	}
	r = splice_(p[0], fd, h->len, 1);
	if (r != h->len) {
		if (errno != ENOENT && sh->state < 2)
			bad("splice reply", r, errno, n);
		close(p[0]); close(p[1]); p[0] = 0;
		return 0;	/* answer again without the pipe */
	}
	sh->splices++;
	return 1;
}
static void serve(int me)
{
	struct fuse_in_header *h; c8 *a, *o; long r, n; int id;

	rs += 7919 * (me + 1);
	in = mmap(0, BUF, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	out = mmap(0, BUF, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	h = (void *)in; a = in + sizeof(*h); o = out + sizeof(struct fuse_out_header);
	for (;;) {
		r = read(fd, in, BUF);
		if (r < 0) {
			if (errno == ENODEV)
				_exit(0);
			if (errno != ENOENT && errno != EINTR && errno != EAGAIN && errno != EPERM /* not mounted yet */)
				bad("server read", errno, 0, 0);
			continue;
		}
		id = h->nodeid; n = 0;
		if (h->opcode < 64)
			sh->ops[h->opcode]++;
		if (!rnd(200))
			usleep(rnd(3000));
		switch (h->opcode) {
		case FUSE_INIT: {
			struct fuse_init_in *i = (void *)a; struct fuse_init_out *t = (void *)o; u f = i->flags | (u)i->flags2 << 32;
			u want = FUSE_ASYNC_READ | FUSE_ATOMIC_O_TRUNC | FUSE_BIG_WRITES | FUSE_DO_READDIRPLUS | FUSE_READDIRPLUS_AUTO |
				FUSE_PARALLEL_DIROPS | FUSE_MAX_PAGES | FUSE_SPLICE_READ | FUSE_SPLICE_WRITE | FUSE_SPLICE_MOVE |
				FUSE_INIT_EXT | FUSE_PASSTHROUGH | (sh->writeback ? FUSE_WRITEBACK_CACHE : 0);

			if ((f & want) != want)
				bad("missing features", want & ~f, 0, 0);
			memset(t, 0, sizeof(*t));
			t->major = 7; t->minor = i->minor; t->max_readahead = i->max_readahead; t->flags = want; t->flags2 = want >> 32;
			t->max_background = 16; t->congestion_threshold = 12; t->max_write = 1 << 20; t->max_pages = 256; t->time_gran = 1;
			t->max_stack_depth = 2;
			reply(h->unique, 0, sizeof(*t));
			break;
		}
		case FUSE_FORGET: forget(id, ((struct fuse_forget_in *)a)->nlookup); break;
		case FUSE_BATCH_FORGET: {
			struct fuse_batch_forget_in *b = (void *)a; struct fuse_forget_one *f = (void *)(b + 1);

			for (u i = 0; i < b->count; i++)
				forget(f[i].nodeid, f[i].nlookup);
			break;
		}
		case FUSE_INTERRUPT: break;
		case FUSE_LOOKUP:
			if (!(id = find((char *)a))) {
				reply(h->unique, -ENOENT, 0);
				break;
			}
			entry((void *)o, id);
			if (id == GROW && !rnd(4))
				usleep(rnd(200));
			if (id == TREE) {
				struct fuse_entry_bpf_out *b = (void *)(o + sizeof(struct fuse_entry_out));

				*b = (struct fuse_entry_bpf_out){ .backing_action = FUSE_ACTION_REPLACE, .backing_fd = back[TREE],
								  .bpf_action = FUSE_ACTION_REMOVE };
				n = sizeof(*b);
			}
			reply(h->unique, 0, sizeof(struct fuse_entry_out) + n);
			break;
		case FUSE_SETATTR: {
			struct fuse_setattr_in *s = (void *)a;

			if (s->valid & FATTR_SIZE && cut(back[id], s->size))
				bad("server truncate", id, s->size, errno);
		}	/* fall through */
		case FUSE_GETATTR: {
			struct fuse_attr_out *t = (void *)o;

			memset(t, 0, sizeof(*t));
			t->attr_valid = 1000; attr(&t->attr, id);
			reply(h->unique, 0, sizeof(*t));
			break;
		}
		case FUSE_OPEN: opened((void *)o, id); goto opened;
		case FUSE_CREATE: {
			int i = atoi((char *)a + sizeof(struct fuse_create_in) + 1);

			id = 100 + i; cut(back[id], 0); sh->gen[i]++; sh->there[i] = 1;
			entry((void *)o, id); n = sizeof(struct fuse_entry_out); opened((void *)(o + n), id);
		}
opened:			reply(h->unique, 0, n + sizeof(struct fuse_open_out));
			break;
		case FUSE_UNLINK: sh->there[atoi((char *)a + 1)] = 0; reply(h->unique, 0, 0); break;
		case FUSE_READ: {
			struct fuse_read_in *q = (void *)a; struct fuse_attr t;

			attr(&t, id);
			n = q->offset >= t.size ? 0 : t.size - q->offset < q->size ? t.size - q->offset : q->size;
			if (kind(id) == PASS)
				bad("read of a passed file reached the server", id, q->offset, q->size);
			if (n && id != GROW && rnd(2) && splice_reply(id, h->unique, n, q->offset))
				break;
			n = n ? pr(back[id], o, n, q->offset) : 0;
			reply(h->unique, 0, n < 0 ? 0 : n);
			break;
		}
		case FUSE_WRITE: {
			struct fuse_write_in *q = (void *)a; struct fuse_write_out *t = (void *)o;

			memset(t, 0, sizeof(*t));
			t->size = pw(back[id], q + 1, q->size, q->offset);
			if (t->size != q->size)
				bad("server write", id, t->size, q->size);
			reply(h->unique, 0, sizeof(*t));
			break;
		}
		case FUSE_OPENDIR: memset(o, 0, sizeof(struct fuse_open_out)); reply(h->unique, 0, sizeof(struct fuse_open_out)); break;
		case FUSE_READDIR: case FUSE_READDIRPLUS: {
			struct fuse_read_in *q = (void *)a; int plus = h->opcode == FUSE_READDIRPLUS; char b[32];

			for (u i = q->offset; i < NF; i++) {
				u l = strlen(name(b, "", i + 2)) - 1, s = plus ? sizeof(struct fuse_direntplus) : sizeof(struct fuse_dirent);
				struct fuse_dirent *d;

				s = (s + l + 7) & ~7UL;
				if (n + s > q->size)
					break;
				memset(o + n, 0, s);
				if (plus)
					entry((void *)(o + n), i + 2);
				d = (void *)(o + n + (plus ? sizeof(struct fuse_entry_out) : 0));
				d->ino = i + 2; d->off = i + 1; d->namelen = l; d->type = 8; memcpy(d->name, b + 1, l);
				n += s;
			}
			reply(h->unique, 0, n);
			break;
		}
		case FUSE_RELEASE: if (kind(id) == PASS) backing(id, -1);	/* fall through */
		case FUSE_RELEASEDIR: case FUSE_FLUSH: case FUSE_FSYNC: case FUSE_ACCESS: reply(h->unique, 0, 0); break;
		case FUSE_STATFS: memset(o, 0, sizeof(struct fuse_statfs_out)); reply(h->unique, 0, sizeof(struct fuse_statfs_out)); break;
		case FUSE_DESTROY: reply(h->unique, 0, 0); break;
		default: reply(h->unique, -ENOSYS, 0);
		}
	}
}

/* ---- users ---- */
static u val(int id, u pg, u gen, u w){ return gen ? (id * 1000003UL + pg) * 0x9e3779b97f4a7c15UL + gen * 0xff51afd7ed558ccdUL + w : 0; }
static void fill(u *b, int id, u pg, u gen){ for (u w = 0; w < PG / 8; w++) b[w] = val(id, pg, gen, w); }
static void same(const char *w, const u *b, int id, u pg, u gen)
{
	for (u i = 0; i < PG / 8; i++)
		if (b[i] != val(id, pg, gen, i)) {
			for (u g = gen > 9 ? gen - 9 : 0; g < gen; g++)
				if (b[i] == val(id, pg, g, i)) {
					bad(w, id * 1000 + pg, i, (long)g - (long)gen);	/* an old version */
					return;
				}
			bad(w, id * 1000 + pg, i, b[i]);
			return;
		}
}
static void worker(int me)
{
	static u gen[NF / NW][NP], size[NF / NW], serial, b[8 * PG / 8]; static int f[NF / NW], pi[2];
	char p[32]; u n, pg, s; long r;

	rs += 104729 * (me + 1); pipe(pi);
	for (int i = 0; i < NF / NW; i++)
		if ((f[i] = open(name(p, "/m", me * (NF / NW) + i + 2), O_RDWR)) < 0 || cut(f[i], 0))
			bad("open", me, i, errno);
	while (sh->state != 1) {
		int i = rnd(NF / NW), id = me * (NF / NW) + i + 2, k = kind(id), op = rnd(20);

		pg = rnd(NP); n = 1 + rnd(8); if (pg + n > NP) n = NP - pg;
		sh->work[me]++;
		if (op < 6) {					/* write */
			serial++;
			for (u j = 0; j < n; j++) fill(b + j * PG / 8, id, pg + j, serial);
			r = pw(f[i], b, n * PG, pg * PG);
			if (r != n * PG) FAIL("write", id, r, errno);
			for (u j = 0; j < n; j++) gen[i][pg + j] = serial;
			if (pg + n > size[i]) size[i] = pg + n;
		} else if (op < 11) {				/* read */
			r = pr(f[i], b, n * PG, pg * PG);
			s = pg >= size[i] ? 0 : size[i] - pg < n ? size[i] - pg : n;
			if (r != s * PG) FAIL("read length", id * 1000 + pg, r, s * PG);
			for (u j = 0; j < s; j++) same("read", b + j * PG / 8, id, pg + j, gen[i][pg + j]);
		} else if (op < 14 && k != DIRECT && size[i]) {	/* shared mapping */
			volatile u *m = mmap(0, size[i] * PG, PROT_READ | PROT_WRITE, MAP_SHARED, f[i], 0);

			if (m == MAP_FAILED) { FAIL("mmap", id, errno, 0); continue; }
			pg = rnd(size[i]);
			same("mapping", (u *)m + pg * PG / 8, id, pg, gen[i][pg]);
			if (op == 13) {
				fill((u *)m + pg * PG / 8, id, pg, ++serial); gen[i][pg] = serial;
				if (rnd(2) && syscall(__NR_msync, m, size[i] * PG, 4 /* MS_SYNC */)) FAIL("msync", id, errno, 0);
			}
			munmap((void *)m, size[i] * PG);
		} else if (op == 14) {				/* truncate, both ways */
			s = rnd(NP + 1);
			if (cut(f[i], s * PG)) FAIL("truncate", id, s, errno);
			for (u j = s; j < NP; j++) gen[i][j] = 0;
			size[i] = s;
		} else if (op == 15) {				/* what the backing file got */
			if (syscall(__NR_fsync, f[i])) FAIL("fsync", id, errno, 0);
			for (u j = 0; j < size[i]; j++) {
				if (pr(back[id], b, PG, j * PG) != PG) FAIL("backing length", id, j, size[i]);
				same("backing file", b, id, j, gen[i][j]);
			}
		} else if (op == 16) {				/* open again */
			close(f[i]);
			if ((f[i] = open(name(p, "/m", id), O_RDWR)) < 0) FAIL("open again", id, errno, 0);
		} else if (op == 17 && pg < size[i]) {		/* splice out */
			long o = pg * PG, t = 0;

			r = syscall(__NR_splice, f[i], &o, pi[1], 0L, PG, 0L);
			if (r <= 0) { FAIL("splice", id, r, errno); continue; }
			while (t < r) { long x = read(pi[0], (c8 *)b + t, r - t); if (x <= 0) break; t += x; }
			if (r == PG) same("splice", b, id, pg, gen[i][pg]);
		} else if (op == 18 && k == PASS) {			/* splice in */
			fill(b, id, pg, ++serial); write(pi[1], b, PG); long o = pg * PG, t = 0;

			while (t < PG && (r = syscall(__NR_splice, pi[0], 0L, f[i], &o, PG - t, 0L)) > 0) t += r;
			if (t != PG) FAIL("splice in", id, t, errno);
			gen[i][pg] = serial; if (pg + 1 > size[i]) size[i] = pg + 1;
		} else if (op == 19) {
			r = size_of(name(p, "/m", id), &s);
			if (r || s != size[i] * PG) FAIL("size", id, r ? r : s, size[i] * PG);
		}
	}
	_exit(0);
}
static void lister(void)
{
	static c8 b[8192]; int f, r, n;

	while (sh->state != 1) {
		if ((f = open("/m", O_RDONLY | O_DIRECTORY)) < 0) { FAIL("opendir", errno, 0, 0); continue; }
		for (n = 0; (r = syscall(__NR_getdents64, f, b, sizeof b)) > 0;)
			for (int o = 0; o < r; o += *(unsigned short *)(b + o + 16)) n++;
		if (r < 0) FAIL("getdents", r, errno, 0);
		else if (n != NF) FAIL("entries", n, NF, 0);
		close(f); sh->work[4]++;
	}
	_exit(0);
}
static void churn(void)		/* create, write, delete while open, read, close */
{
	static u b[PG / 8]; char p[32]; u g = 0;

	while (sh->state != 1) {
		int i = rnd(NT), f = open(name(p, "/m", 100 + i), O_CREAT | O_EXCL | O_RDWR, 0644);

		if (f < 0) { FAIL("create", i, errno, 0); continue; }
		fill(b, 100 + i, 0, ++g);
		if (write(f, b, PG) != PG) FAIL("write new", i, errno, 0);
		if (unlink(p)) FAIL("unlink", i, errno, 0);
		memset(b, 0, PG);
		if (pr(f, b, PG, 0) != PG) FAIL("read deleted", i, errno, 0);
		else same("deleted", b, 100 + i, 0, g);
		close(f);
		if (open(p, O_RDONLY) >= 0) bad("still there", i, 0, 0);
		sh->work[5]++;
	}
	_exit(0);
}
static void grown(void)		/* a size that was announced must be seen; with the write-back cache the kernel's own size counts */
{
	while (sh->state != 1) {
		u want = __atomic_load_n(&sh->seen, __ATOMIC_ACQUIRE), s = 0; int r = size_of("/m/g0", &s);

		if (r) FAIL("stat", r, 0, 0);
		else if (s < want && !sh->writeback) bad("old size after invalidation", s, want, 0);
		sh->work[6]++;
	}
	_exit(0);
}
static void notifier(void)	/* part of the server */
{
	struct { struct fuse_out_header h; union { struct fuse_notify_inval_inode_out i; struct fuse_notify_inval_entry_out e; }; char n[32]; } m;
	char b[32];

	while (sh->state != 1) {
		memset(&m, 0, sizeof m);
		if (rnd(3)) {
			u s = __sync_add_and_fetch(&sh->size, 1);

			m.h.error = FUSE_NOTIFY_INVAL_INODE; m.i.ino = GROW; m.i.off = -1; m.h.len = sizeof(m.h) + sizeof(m.i);
			if (write(fd, &m, m.h.len) > 0)
				__atomic_store_n(&sh->seen, s, __ATOMIC_RELEASE);
		} else {
			int id = rnd(4) ? rnd(NF) + 2 : GROW; u l;

			if (rnd(2)) {
				m.h.error = FUSE_NOTIFY_INVAL_INODE; m.i.ino = id; m.i.off = 0; m.i.len = 0; m.h.len = sizeof(m.h) + sizeof(m.i);
			} else {
				l = strlen(name(b, "", id)) - 1; m.h.error = FUSE_NOTIFY_INVAL_ENTRY; m.e.parent = 1; m.e.namelen = l;
				memcpy((char *)(&m.e + 1), b + 1, l); m.h.len = sizeof(m.h) + sizeof(m.e) + l + 1;
			}
			write(fd, &m, m.h.len);
		}
		if (!rnd(8)) put("/proc/sys/vm/drop_caches", rnd(2) ? "2" : "3");
		usleep(rnd(500)); sh->work[7]++;
	}
	_exit(0);
}
static void killed(void)	/* a reader that dies during its request */
{
	static c8 b[NP * PG]; char p[32];

	while (sh->state != 1) {
		int c = fork();

		if (c < 0) continue;	/* kill(-1) would end every process */
		if (!c)
			for (;;) {
				int f = open(name(p, "/m", 2 + rnd(NF)), O_RDONLY);

				if (f < 0) _exit(0);
				pr(f, b, sizeof b, 0); close(f);
			}
		usleep(rnd(20000)); kill(c, 9); waitpid(c, 0, 0); rnd(2);
	}
	_exit(0);
}

/* ---- the tree with a backing directory ---- */
static u ctx;
static long aio(int f, int op, void *b, u n, u o)
{
	struct iocb c = { .aio_lio_opcode = op, .aio_fildes = f, .aio_buf = (u)b, .aio_nbytes = n, .aio_offset = o }, *p = &c;
	struct io_event e = {0};

	if (!ctx && syscall(__NR_io_setup, 8, &ctx)) return -errno;
	if (syscall(__NR_io_submit, ctx, 1L, &p) != 1) return -errno;
	if (syscall(__NR_io_getevents, ctx, 1L, 1L, &e, 0L) != 1) return -errno;
	return e.res;
}
#define T(w, x) do { errno = 0; if (!(x)) FAIL(w, errno, me, n); } while (0)
static void tree(int me)
{
	static u b[4 * PG / 8]; char d[48], p[64], q[64], x[64]; u n = 0, s; int f, g; long o, r;

	rs += 15485863 * (me + 1); sprintf(d, "/m/d/w%d", me); mkdir(d, 0755);
	sprintf(x, "%s/dir", d); rmdir(x);	/* the round before was cut off anywhere */
	while (sh->state != 1) {
		n++; sprintf(p, "%s/a%lu", d, n % 7); sprintf(q, "%s/b%lu", d, n % 5); unlink(p);
		T("tree create", (f = open(p, O_CREAT | O_TRUNC | O_RDWR | (n & 1 ? O_DIRECT : 0), 0644)) >= 0);
		for (int j = 0; j < 4; j++) fill(b + j * PG / 8, me, j, n);
		if (n & 2) T("tree write", pw(f, b, 4 * PG, 0) == 4 * PG);
		else T("tree aio write", aio(f, IOCB_CMD_PWRITE, b, 4 * PG, 0) == 4 * PG);
		T("tree size", !size_of(p, &s) && s == 4 * PG);
		memset(b, 0, sizeof b);
		if (n & 4) T("tree read", pr(f, b, 4 * PG, 0) == 4 * PG);
		else T("tree aio read", aio(f, IOCB_CMD_PREAD, b, 4 * PG, 0) == 4 * PG);
		for (int j = 0; j < 4; j++) same("tree data", b + j * PG / 8, me, j, n);
		volatile u *m = mmap(0, 4 * PG, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
		T("tree mmap", m != MAP_FAILED);
		same("tree mapping", (u *)m + PG / 8, me, 1, n); fill((u *)m, me, 9, n); munmap((void *)m, 4 * PG);
		T("tree read 2", pr(f, b, PG, 0) == PG); same("tree mapped write", b, me, 9, n);
		T("tree fsync", !syscall(__NR_fsync, f));
		T("tree fallocate", !syscall(__NR_fallocate, f, 3L, 2 * PG, PG));
		T("tree seek", lseek(f, 0, 4 /* SEEK_HOLE */) == 2 * PG);
		T("tree truncate", !cut(f, PG) && !size_of(p, &s) && s == PG);
		T("tree rename", !rename(p, q) && size_of(p, &s) == -ENOENT && !size_of(q, &s) && s == PG);
		T("tree link", !link(q, p) || errno == EEXIST);
		T("tree unlink", !unlink(p)); T("tree symlink", !symlink("b0", p));
		T("tree readlink", readlink(p, x, sizeof x) == 2 && x[0] == 'b'); T("tree unlink 2", !unlink(p));
		if (!syscall(__NR_setxattr, q, "user.t", "abc", 3L, 0L)) {
			T("tree getxattr", syscall(__NR_getxattr, q, "user.t", x, sizeof x) == 3 && x[2] == 'c');
			T("tree listxattr", syscall(__NR_listxattr, q, x, sizeof x) >= 7);
			T("tree no xattr", syscall(__NR_getxattr, q, "user.none", x, sizeof x) == -1 && errno == ENODATA);
		} else if (errno != EOPNOTSUPP) FAIL("tree setxattr", errno, me, n);
		T("tree open", (g = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644)) >= 0); o = r = 0;
		T("tree copy", syscall(__NR_copy_file_range, f, &o, g, &r, PG, 0L) == PG && pr(g, b, PG, 0) == PG); same("tree copied", b, me, 9, n);
		T("tree append", !close(g) && (g = open(p, O_WRONLY | O_APPEND)) >= 0 && write(g, b, 8) == 8 && !size_of(p, &s) && s == PG + 8);
		close(g); close(f);
		if (!rnd(4)) {	/* no permission: must fail and keep nothing */
			int c = fork(), st = 1;

			if (!c) { setresuid_(1000); _exit(open(q, O_RDWR) < 0 && errno == EACCES ? 0 : 1); }
			waitpid(c, &st, 0); if (st) FAIL("tree permission", st, me, n);
		}
		sprintf(x, "%s/dir", d); T("tree mkdir", !mkdir(x, 0755)); T("tree rmdir", !rmdir(x));
		if (!rnd(6)) {
			T("tree opendir", (f = open(d, O_RDONLY | O_DIRECTORY)) >= 0); static c8 e[512]; int c = 0;

			while ((r = syscall(__NR_getdents64, f, e, 100 + rnd(400))) > 0) for (int i = 0; i < r; i += *(unsigned short *)(e + i + 16)) c++;
			if (r || c < 3 || c > 14) FAIL("tree getdents", r, c, n); close(f);
		}
		sh->work[8]++;
	}
	_exit(0);
}
/* many at the same names, and somebody who works on the backing directory itself, as installd and MediaProvider do */
static void fight(int me)
{
	static u b[PG / 8]; char p[64], q[64]; const char *top = me == 3 ? "/b/d" : "/m/d";

	rs += 32452843 * (me + 1);
	while (sh->state != 1) {
		sprintf(p, "%s/x%lu", top, rnd(4)); sprintf(q, "%s/x%lu/y%lu", top, rnd(4), rnd(3));
		switch (rnd(9)) {
		case 0: case 1: mkdir(p, 0755); break;
		case 2: rmdir(p); rmdir(q); break;
		case 3: case 4: rename(p, q); break;
		case 5: rename(q, p); break;
		case 6: { int f = open(q, O_CREAT | O_RDWR, 0644); if (f >= 0) { write(f, b, PG); pr(f, b, PG, 0); close(f); } break; }
		case 7: unlink(p); unlink(q); break;
		case 8: { u s; size_of(p, &s); size_of(q, &s); link(p, q); break; }
		}
		sh->work[9 + (me == 3)]++;
	}
	_exit(0);
}
/* the same files looked up by several at once: a file that exists must never have the path of a deleted one */
static void seer(int me)
{
	char p[32], q[32], x[64]; long r;

	while (sh->state != 1)
		for (u i = 0; i < NS_FILES && sh->state != 1; i++) {
			sprintf(p, "/m/d/r%lu", i); int f = open(p, O_PATH);

			if (f < 0) { FAIL("tree look", errno, me, i); continue; }
			sprintf(q, "/proc/self/fd/%d", f); r = readlink(q, x, sizeof x);
			if (r != (long)strlen(p)) FAIL("tree path of a deleted file", r, me, i);
			close(f); sh->work[11]++;
		}
	_exit(0);
}

static int start(void (*f)(int), int a){ int p; while ((p = fork()) < 0) msleep(10); if (!p) { f(a); _exit(0); } return p; }
static void round_(int writeback)
{
	int srv[NS + 1], use[NW + 15], n = 0, died = 0; char o[80]; void *users[] = { lister, churn, grown, killed };

	memset((void *)sh->lookups, 0, sizeof sh->lookups); memset((void *)sh->there, 0, sizeof sh->there);
	memset((void *)sh->opens, 0, sizeof sh->opens); sh->lock = 0;
	sh->state = 0; sh->writeback = writeback;
	if ((fd = open("/dev/fuse", O_RDWR)) < 0) { bad("/dev/fuse", errno, 0, 0); return; }
	sprintf(o, "fd=%d,rootmode=40000,user_id=0,group_id=0,allow_other", fd);
	for (int i = 0; i < NS; i++) srv[i] = start(serve, i);
	if (mount("t", "/m", "fuse", 0, o)) { bad("mount", errno, 0, 0); return; }
	srv[NS] = start((void *)notifier, 0); close(fd);
	for (int i = 0; i < NW; i++) use[n++] = start(worker, i);
	for (int i = 0; i < 4; i++) use[n++] = start((void (*)(int))users[i], 0);
	for (int i = 0; i < 4; i++) { use[n++] = start(tree, i); use[n++] = start(fight, i); }
	for (int i = 0; i < 3; i++) use[n++] = start(seer, i);
	for (int i = 0; i < SECS; i++) sleep(1);
	sh->state = 2;	/* errors are fine from here */
	/* first the notifier: it may wait for a directory that waits for the servers */
	usleep(1000); for (int i = NS; i >= 0; i--) { kill(srv[i], 9); if (i == NS) waitpid(srv[i], 0, 0); }
	for (int i = 0; i < NS; i++) waitpid(srv[i], 0, 0);
	msleep(300); sh->state = 1; int dumped = 0;
	for (int i = 0; i < n; i++) {
		int st = 1, t = 0;

		while (waitpid(use[i], &st, WNOHANG) <= 0 && t++ < 200) {
			msleep(100);
			if (t == 150 && !dumped++) { mknod("/dev/null", S_IFCHR | 0600, makedev(1, 3)); put("/proc/sysrq-trigger", "w"); put("/proc/sysrq-trigger", "l"); }
		}
		if (t > 200) say("ST stuck %d\n", i);
		else if (st && st != 7) say("ST died %d status %x\n", i, st);	/* 7: the mapping of a dead server */
		else continue;
		died++;
	}
	__sync_fetch_and_add(&sh->bad, died);
	if (umount2("/m", 0)) bad("umount", errno, 0, 0);
	say("ST round %d: work %lu %lu %lu %lu list %lu new %lu stat %lu notify %lu\n", writeback, sh->work[0], sh->work[1], sh->work[2],
	    sh->work[3], sh->work[4], sh->work[5], sh->work[6], sh->work[7]);
	say("ST server: read %lu (%lu spliced), write %lu, passed opens %lu, announced size %lu\n", sh->ops[FUSE_READ], sh->splices,
	    sh->ops[FUSE_WRITE], sh->passes, sh->seen);
	say("ST tree: %lu, fights %lu, behind its back %lu, looked up %lu\n", sh->work[8], sh->work[9], sh->work[10], sh->work[11]);
	for (int i = 0; i < 12; i++) if (!sh->work[i]) bad("no work", i, 0, 0);
	if (!sh->splices || !sh->passes || !sh->ops[FUSE_WRITE] || !sh->seen) bad("no server work", 0, 0, 0);
}
int main(void)
{
	char p[32];

	mkdir("/proc", 0755); mkdir("/b", 0755); mkdir("/m", 0755); mount("proc", "/proc", "proc", 0, 0);
	mknod("/dev/fuse", S_IFCHR | 0600, makedev(10, 229)); mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11)); log = open("/dev/kmsg", O_WRONLY);
	sh = mmap(0, sizeof *sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (mount("b", "/b", "tmpfs", 0, 0)) bad("tmpfs", errno, 0, 0);
	for (int i = 2; i < 128; i++)
		if (i < NF + 2 || (i >= 100 && i < 100 + NT)) back[i] = open(name(p, "/b", i), O_CREAT | O_RDWR, 0644);
	mkdir("/b/d", 0755); back[TREE] = open("/b/d", O_RDONLY | O_DIRECTORY);
	for (int i = 0; i < NS_FILES; i++) { sprintf(p, "/b/d/r%d", i); close(open(p, O_CREAT | O_RDWR, 0644)); }
	round_(0); round_(1);
	for (int i = 2; i < 128; i++) if (back[i]) close(back[i]);
	msleep(500); if (umount2("/b", 0)) bad("a backing file is still held", errno, 0, 0);
	say("ST END bad=%lu\n", sh->bad); msleep(300); reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return 0;
}
