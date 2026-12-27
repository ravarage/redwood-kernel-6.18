// SPDX-License-Identifier: GPL-2.0
/*
 * Binder: a context manager, servers with three threads each and clients. The clients send data, file descriptors, their own
 * objects (the server calls back) and nested buffers the way HALs do; every byte is compared. Meanwhile servers and
 * clients are killed or frozen at random moments. A client that gets no answer for long has hung. In the end nothing may be
 * left in the kernel. Prints "ST END bad=<n>".
 */
#include "nolibc.h"
#include <linux/android/binder.h>
#define MAP (1 << 20)
#define SRV 4
#define CLI 8
#define BIG 60000
typedef unsigned int u; typedef unsigned long ul; typedef unsigned char c8;
enum { PING = 1, FD, BACK, TELL, NEST, ADD, GET, KINDS };

static int log = 1, dev;
static c8 *map;
static volatile long *n;	/* 0 failures, 1 stop, 10.. calls of each kind, 20.. calls without an answer, 40.. progress of each client */
static ul cookies;
struct t { int len, pos, got; c8 out[4096], in[1024]; };
struct ans { ul buf, len; ul *off; };

static void say(const char *f, ...) { char b[300]; va_list a; int l; va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a); write(log, b, l); }
#define FAIL(...) do { if (__sync_fetch_and_add(&n[0], 1) < 20) say(__VA_ARGS__); } while (0)
static void die(void) { syscall(__NR_exit_group, 0); for (;;) ; }
static void *mem(long l) { return mmap(0, l, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
static void fill(c8 *b, int l, u s) { for (int i = 0; i < l; i++) b[i] = s + i * 13 + (i >> 8); }
static int same(const c8 *b, int l, u s) { for (int i = 0; i < l; i++) if (b[i] != (c8)(s + i * 13 + (i >> 8))) return 0; return 1; }
static u rnd(u *s) { *s = *s * 1103515245 + 12345; return *s >> 8 & 0xffffff; }
static void thread(void (*f)(void))
{
	ul *sp = (ul *)((c8 *)mem(262144) + 262144) - 2; sp[0] = (ul)f;
	register long x0 asm("x0") = 0x100 | 0x200 | 0x400 | 0x800 | 0x10000, x1 asm("x1") = (long)sp, x2 asm("x2") = 0, x3 asm("x3") = 0, x4 asm("x4") = 0, x8 asm("x8") = 220;
	asm volatile("svc 0\n cbnz x0,1f\n ldr x1,[sp]\n blr x1\n mov x0,#0\n mov x8,#93\n svc 0\n1:" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4), "+r"(x8) :: "memory", "cc", "x30", "x5", "x6", "x7", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17");
	if (x0 < 0) FAIL("ST BAD clone %ld\n", x0);
}

/* the driver */
static void put(struct t *t, u cmd, const void *arg) { int l = _IOC_SIZE(cmd); memcpy(t->out + t->len, &cmd, 4); memcpy(t->out + t->len + 4, arg, l); t->len += 4 + l; }
static void io(struct t *t, int rd)
{
	struct binder_write_read b = { .write_size = t->len, .write_buffer = (ul)t->out, .read_size = rd ? sizeof t->in : 0, .read_buffer = (ul)t->in };
	long r;

	do r = my_syscall3(__NR_ioctl, dev, BINDER_WRITE_READ, &b); while (r == -EINTR);
	if (r) { FAIL("ST BAD BINDER_WRITE_READ %ld\n", r); die(); }
	if (b.write_consumed != (ul)t->len) FAIL("ST BAD wrote %ld of %d\n", (long)b.write_consumed, t->len);
	t->len = t->pos = 0; t->got = b.read_consumed;
}
static void serve(struct t *t, struct binder_transaction_data *d);
static u next(struct t *t, struct binder_transaction_data *d)	/* the next command that is about a transaction */
{
	for (;;) {
		u c; c8 *a; int l;

		while (t->pos >= t->got) io(t, 1);
		memcpy(&c, t->in + t->pos, 4); a = t->in + t->pos + 4; l = _IOC_SIZE(c); t->pos += 4 + l;
		switch (c) {
		case BR_NOOP: case BR_SPAWN_LOOPER: case BR_RELEASE: case BR_DECREFS: case BR_CLEAR_DEATH_NOTIFICATION_DONE: case BR_CLEAR_FREEZE_NOTIFICATION_DONE: case BR_OK: break;
		case BR_INCREFS: put(t, BC_INCREFS_DONE, a); break;
		case BR_ACQUIRE: put(t, BC_ACQUIRE_DONE, a); break;
		case BR_DEAD_BINDER: n[8]++; put(t, BC_DEAD_BINDER_DONE, a); break;
		case BR_FROZEN_BINDER: n[9]++; put(t, BC_FREEZE_NOTIFICATION_DONE, a); break;
		case BR_TRANSACTION: case BR_REPLY: memcpy(d, a, l); return c;
		case BR_ERROR: FAIL("ST BAD BR_ERROR %d\n", *(int *)a); break;
		default: return c;
		}
	}
}
static void drop(struct t *t, ul buf) { put(t, BC_FREE_BUFFER, &buf); }
static u call(struct t *t, u handle, int code, void *b, long l, ul *off, int no, long sg, struct ans *r)
{
	struct binder_transaction_data_sg s = { { .target.handle = handle, .code = code, .flags = TF_ACCEPT_FDS | (code == TELL ? TF_ONE_WAY : 0), .data_size = l, .offsets_size = no * 8, .data.ptr = { (ul)b, (ul)off } }, sg };
	struct binder_transaction_data d; u c;

	put(t, sg ? BC_TRANSACTION_SG : BC_TRANSACTION, &s);
	for (;;) switch (c = next(t, &d)) {
	case BR_TRANSACTION: serve(t, &d); break;
	case BR_TRANSACTION_COMPLETE: case BR_ONEWAY_SPAM_SUSPECT: case BR_TRANSACTION_PENDING_FROZEN: if (code == TELL) return 0; break;
	case BR_REPLY: r->buf = d.data.ptr.buffer; r->len = d.data_size; r->off = (ul *)d.data.ptr.offsets; return 0;
	case BR_DEAD_REPLY: case BR_FAILED_REPLY: case BR_FROZEN_REPLY: return c;
	default: FAIL("ST BAD command %x\n", c); return c;
	}
}
static void answer(struct t *t, void *b, long l, ul *off, int no)
{
	struct binder_transaction_data d = { .flags = TF_ACCEPT_FDS, .data_size = l, .offsets_size = no * 8, .data.ptr = { (ul)b, (ul)off } }; u c;

	put(t, BC_REPLY, &d); c = next(t, &d);
	if (c != BR_TRANSACTION_COMPLETE && c != BR_DEAD_REPLY && c != BR_FAILED_REPLY) FAIL("ST BAD after a reply: %x\n", c);
}

/* the servers, and what a client does when it is called back */
static u held[SRV];
static int piped(u s) { c8 b[600]; int p[2]; if (pipe(p)) return -1; fill(b, 600, s); write(p[1], b, 600); close(p[1]); return p[0]; }
static int emptied(int f, u s) { c8 b[700]; int g = 0, r; while ((r = read(f, b + g, 700 - g)) > 0) g += r; close(f); return g == 600 && same(b, 600, s); }
static void serve(struct t *t, struct binder_transaction_data *d)
{
	c8 *b = (c8 *)d->data.ptr.buffer, o[64] = {}; ul zero = 0; u s = *(u *)b, i = s % SRV; int l = d->data_size;
	struct flat_binder_object *f = (void *)(b + 8); struct binder_fd_object *x = (void *)(o + 8); struct ans r;

	if (b < map || b + l > map + MAP) FAIL("ST BAD a buffer outside of the mapping\n");
	*(u *)o = s + 1;
	switch (d->code) {
	case PING: case TELL:
		if (!same(b + 4, l - 4, s)) FAIL("ST BAD data of %d bytes\n", l);
		if (d->code == TELL) { drop(t, (ul)b); return; }
		{ c8 *q = mem(l); *(u *)q = s + 1; fill(q + 4, l - 4, s + 1); drop(t, (ul)b); answer(t, q, l, 0, 0); munmap(q, l); } return;
	case FD:
		if (!emptied(dup(((struct binder_fd_object *)f)->fd), s)) FAIL("ST BAD file descriptor\n");	/* the driver closes its own with the buffer */
		x->hdr.type = BINDER_TYPE_FD; x->fd = piped(s + 1); zero = 8; drop(t, (ul)b); answer(t, o, 8 + sizeof *x, &zero, 1); close(x->fd); return;
	case BACK: {
		c8 q[404]; *(u *)q = s + 5; fill(q + 4, 400, s + 5); if (f->hdr.type != BINDER_TYPE_HANDLE) FAIL("ST BAD type %x\n", f->hdr.type);
		if (!call(t, f->handle, PING, q, 404, 0, 0, 0, &r)) { if (r.len != 404 || !same((c8 *)r.buf + 4, 400, s + 6)) FAIL("ST BAD call back\n"); drop(t, r.buf); }
		drop(t, (ul)b); answer(t, o, 8, 0, 0); return; }
	case NEST: {
		struct binder_buffer_object *p = (void *)(b + 8); ul *a = (ul *)p[0].buffer;
		if (d->offsets_size != 16 || a[0] != p[1].buffer || (c8 *)a < map || !same((c8 *)(a + 1), 100, s) || !same((c8 *)p[1].buffer, p[1].length, s + 2)) FAIL("ST BAD nested buffers\n");
		drop(t, (ul)b); answer(t, o, 8, 0, 0); return; }
	case ADD:
		if (held[i]) put(t, BC_RELEASE, &held[i]);
		held[i] = f->handle; put(t, BC_ACQUIRE, &held[i]); drop(t, (ul)b); answer(t, o, 8, 0, 0); return;
	case GET:
		drop(t, (ul)b); f = (void *)(o + 8); f->hdr.type = BINDER_TYPE_HANDLE; f->flags = 0x100; f->handle = held[i]; zero = 8; answer(t, o, 8 + sizeof *f, &zero, held[i] ? 1 : 0); return;
	}
	FAIL("ST BAD code %d\n", d->code);
}
static void loop(void)
{
	struct t *t = mem(sizeof *t); struct binder_transaction_data d; u c = BC_ENTER_LOOPER;

	put(t, c, 0);
	for (;;) if ((c = next(t, &d)) == BR_TRANSACTION) serve(t, &d); else FAIL("ST BAD looper got %x\n", c);
}
static void start(void)
{
	u z = 0;

	if ((dev = open("/binderfs/binder", O_RDWR | O_CLOEXEC)) < 0) { FAIL("ST BAD open %d\n", errno); die(); }
	map = mmap(0, MAP, PROT_READ, MAP_PRIVATE | MAP_NORESERVE, dev, 0); if (map == MAP_FAILED) { FAIL("ST BAD mmap %d\n", errno); die(); }
	ioctl(dev, BINDER_SET_MAX_THREADS, &z);
}
static long object(c8 *b, u s, ul id) { struct flat_binder_object *f = (void *)(b + 8); memset(b, 0, 8 + sizeof *f); *(u *)b = s; f->hdr.type = BINDER_TYPE_BINDER; f->flags = 0x100; f->binder = f->cookie = id; return 8 + sizeof *f; }
static void server(int i)
{
	struct t *t = mem(sizeof *t); c8 b[64]; ul off = 8; struct ans r; long l;

	start(); thread(loop); thread(loop); thread(loop); l = object(b, i, 100 + i);
	while (call(t, 0, ADD, b, l, &off, 1, 0, &r)) usleep(2000);
	drop(t, r.buf); loop();
}

static void client(int id, u seed)
{
	struct t *t = mem(sizeof *t); u h[SRV] = {}; ul ck[SRV] = {}; c8 *b = mem(BIG + 4096); struct ans r;

	start(); thread(loop);
	while (!n[1]) {
		int i = rnd(&seed) % SRV, k = PING + rnd(&seed) % NEST; u s = rnd(&seed), e; long l; ul off[2] = { 8, 8 + sizeof(struct binder_buffer_object) };

		if (!h[i]) {
			struct flat_binder_object *f; struct binder_handle_cookie hc;

			*(u *)b = i; b[4] = 0; if (call(t, 0, GET, b, 8, 0, 0, 0, &r)) { usleep(1000); continue; }
			f = (void *)(r.buf + 8); if (r.len > 8 && f->hdr.type == BINDER_TYPE_HANDLE) h[i] = f->handle;
			if (h[i]) {
				put(t, BC_ACQUIRE, &h[i]); hc.handle = h[i]; hc.cookie = ck[i] = __sync_add_and_fetch(&cookies, 1);
				put(t, BC_REQUEST_DEATH_NOTIFICATION, &hc); put(t, BC_REQUEST_FREEZE_NOTIFICATION, &hc);
			}
			drop(t, r.buf); if (!h[i]) usleep(1000);
			continue;
		}
		*(u *)b = s; r.buf = 0;
		if (k == PING || k == TELL) {
			l = 4 + rnd(&seed) % (rnd(&seed) % 8 ? 600 : k == PING ? BIG : 9000); fill(b + 4, l - 4, s); e = call(t, h[i], k, b, l, 0, 0, 0, &r);
			if (!e && k == PING && (r.len != (ul)l || *(u *)r.buf != s + 1 || !same((c8 *)r.buf + 4, l - 4, s + 1))) FAIL("ST BAD answer of %ld bytes\n", l);
		} else if (k == FD) {
			struct binder_fd_object *x = (void *)(b + 8); int f; memset(b + 4, 0, 60); x->hdr.type = BINDER_TYPE_FD; x->fd = f = piped(s); e = call(t, h[i], k, b, 8 + sizeof *x, off, 1, 0, &r); close(f);
			if (!e && !emptied(dup(((struct binder_fd_object *)(r.buf + 8))->fd), s + 1)) FAIL("ST BAD returned file descriptor\n");
		} else if (k == BACK) {
			l = object(b, s, 1000 + s % 8); e = call(t, h[i], k, b, l, off, 1, 0, &r);
		} else {
			struct binder_buffer_object *p = (void *)(b + 8); c8 a[108], q[333]; int m = 1 + s % 333; memset(b + 4, 0, 100); fill(a + 8, 100, s); fill(q, m, s + 2);
			p[0] = (struct binder_buffer_object){ .hdr.type = BINDER_TYPE_PTR, .buffer = (ul)a, .length = 108 }; p[1] = (struct binder_buffer_object){ .hdr.type = BINDER_TYPE_PTR, .flags = BINDER_BUFFER_FLAG_HAS_PARENT, .buffer = (ul)q, .length = m };
			e = call(t, h[i], k, b, 8 + 2 * sizeof *p, off, 2, 112 + ((m + 7) & ~7), &r);
		}
		if (r.buf) drop(t, r.buf);
		n[40 + id]++;
		if (!e) { __sync_fetch_and_add(&n[10 + k], 1); continue; }
		__sync_fetch_and_add(&n[e == BR_DEAD_REPLY ? 20 : e == BR_FAILED_REPLY ? 21 : 22], 1);
		if (e == BR_DEAD_REPLY || rnd(&seed) % 4 == 0) {
			struct binder_handle_cookie hc = { h[i], ck[i] };
			if (s & 1) put(t, BC_CLEAR_DEATH_NOTIFICATION, &hc);
			put(t, BC_CLEAR_FREEZE_NOTIFICATION, &hc);
			put(t, BC_RELEASE, &h[i]); h[i] = 0;
		} else usleep(1000);
	}
	die();
}

static int left(char *what)	/* objects still in the kernel */
{
	static char b[65536]; int f = open("/binderfs/binder_logs/stats", O_RDONLY), g = 0, r, sum = 0; char *p;

	if (f < 0) { FAIL("ST BAD no statistics %d\n", errno); return 0; }
	while ((r = read(f, b + g, sizeof b - 1 - g)) > 0) g += r;
	close(f); b[g] = 0; what[0] = 0;
	for (p = b; (p = strstr(p, ": active ")); p++) { int v = atoi(p + 9); char *q = p; if (!v) continue; while (q > b && q[-1] != '\n') q--; sum += v; *p = 0; snprintf(what + strlen(what), 60, " %s %d", q, v); *p = ':'; if (strlen(what) > 150) break; }
	return sum;
}
int main(void)
{
	int m, ctl, p[SRV + CLI], idle[CLI] = {}, limit = sizeof(long) * 5 * 15, st; long seen[CLI] = {}; u seed = 1; char what[300]; unsigned long frozen = 0, busy = 0, kills = 0;

	mkdir("/proc", 0755); mount("p", "/proc", "proc", 0, 0); mkdir("/binderfs", 0755); mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11)); log = open("/dev/kmsg", O_WRONLY);
	n = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (mount("binder", "/binderfs", "binder", 0, "stats=global")) FAIL("ST BAD binderfs %d\n", errno);
	if (!(m = fork())) { int z = 0; start(); if (ioctl(dev, BINDER_SET_CONTEXT_MGR, &z)) FAIL("ST BAD manager %d\n", errno); loop(); }
	usleep(100000);
	for (int i = 0; i < SRV + CLI; i++) if (!(p[i] = fork())) i < SRV ? server(i) : client(i - SRV, i * 7717);
	ctl = open("/binderfs/binder", O_RDWR);
	for (int k = 0; k < SECS * 20; k++) {
		int i = rnd(&seed) % (SRV + CLI), r;

		usleep(20000 + rnd(&seed) % 60000);
		if (rnd(&seed) % 3) {
			struct binder_freeze_info f = { p[i = i % SRV], 1, rnd(&seed) % 50 };
			if ((r = my_syscall3(__NR_ioctl, ctl, BINDER_FREEZE, &f)) == 0) frozen++; else if (r == -EAGAIN) busy++; else if (r != -EINVAL) FAIL("ST BAD freeze %d\n", r);	/* EINVAL: it did not open the driver yet */
			usleep(rnd(&seed) % 30000);
		}
		if (rnd(&seed) % 3 == 0) {
			kill(p[i], SIGKILL); if (waitpid(p[i], &st, 0) != p[i] || (st & 127) != SIGKILL) FAIL("ST BAD %s ended with %x\n", i < SRV ? "server" : "client", st); kills++;
			if (!(p[i] = fork())) { close(ctl); i < SRV ? server(i) : client(i - SRV, k * 7717 + i); }
		} else if (i < SRV) { struct binder_freeze_info f = { p[i], 0, 0 }; if ((r = my_syscall3(__NR_ioctl, ctl, BINDER_FREEZE, &f)) && r != -EINVAL) FAIL("ST BAD thaw %d\n", r); }
		for (int c = 0; c < CLI; c++) if (n[40 + c] != seen[c]) { seen[c] = n[40 + c]; idle[c] = 0; } else if (++idle[c] == limit) FAIL("ST BAD client %d waits for ever\n", c);
	}
	for (int k = PING; k <= NEST; k++) { static const char *const w[] = { "", "data", "descriptors", "calls back", "one way", "nested" }; say("ST %s: %ld\n", w[k], n[10 + k]); if (!n[10 + k]) FAIL("ST BAD none\n"); }
	say("ST not answered: dead %ld, failed %ld, frozen %ld\n", n[20], n[21], n[22]); say("ST killed %lu, frozen %lu (%lu busy), told of %ld deaths, %ld freezes\n", kills, frozen, busy, n[8], n[9]);
	n[1] = 1; close(ctl); for (int i = 0; i < SRV + CLI; i++) kill(p[i], SIGKILL); kill(m, SIGKILL); while (waitpid(-1, &st, 0) > 0) ;
	for (int i = 0; i < 100 && left(what); i++) usleep(100000);
	if (left(what)) { static char b[4000]; int f = open("/binderfs/binder_logs/state", O_RDONLY), g; FAIL("ST BAD left in the kernel:%s\n", what); while ((g = read(f, b, 200)) > 0) write(log, b, g); close(f); } else say("ST ok nothing left\n");
	if (umount2("/binderfs", 0)) FAIL("ST BAD umount %d\n", errno);
	say("ST END bad=%ld\n", n[0]); usleep(300000); reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return 0;
}
