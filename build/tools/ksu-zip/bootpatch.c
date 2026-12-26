// SPDX-License-Identifier: GPL-2.0
/*
 * bootpatch <boot partition> <old.ko> <new.ko> <must-have.ko> <out: image as it is> <out: patched image>
 * Swaps one embedded module inside the 6.18 boot image that is on the phone; everything else stays.
 * Exit: 0 done, 2 old module not there exactly once, 3 new module already there, 4 other companion module, 1 anything else.
 * Built freestanding with the kernel's tools/include/nolibc (make-patch.sh).
 */
typedef unsigned int u32; typedef unsigned long long u64; typedef unsigned char u8;

static void die(int code, const char *s) { write(1, s, strlen(s)); write(1, "\n", 1); exit(code); }

static u32 h[5]; static u8 blk[64]; static u64 len;
static u32 rol(u32 x, int n) { return x << n | x >> (32 - n); }
static void block(const u8 *p)
{
	u32 w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f, k, t; int i;
	for (i = 0; i < 16; i++) w[i] = (u32)p[4*i] << 24 | p[4*i+1] << 16 | p[4*i+2] << 8 | p[4*i+3];
	for (; i < 80; i++) w[i] = rol(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
	for (i = 0; i < 80; i++) {
		if (i < 20) { f = (b & c) | (~b & d); k = 0x5a827999; }
		else if (i < 40) { f = b ^ c ^ d; k = 0x6ed9eba1; }
		else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; }
		else { f = b ^ c ^ d; k = 0xca62c1d6; }
		t = rol(a, 5) + f + e + k + w[i]; e = d; d = c; c = rol(b, 30); b = a; a = t;
	}
	h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}
static void upd(const u8 *p, u64 n)
{
	while (n) {
		u32 o = len % 64, c = 64 - o;
		if (c > n) c = n;
		memcpy(blk + o, p, c); len += c; p += c; n -= c;
		if (len % 64 == 0) block(blk);
	}
}
static u32 rd(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

static u64 size[5], off[5];
static void ident(const u8 *b, u8 out[20])
{
	u8 z = 0x80, l[8]; int i; u64 bits;
	h[0] = 0x67452301; h[1] = 0xefcdab89; h[2] = 0x98badcfe; h[3] = 0x10325476; h[4] = 0xc3d2e1f0; len = 0;
	for (i = 0; i < 5; i++) {
		u8 s[4] = { size[i], size[i] >> 8, size[i] >> 16, size[i] >> 24 };
		upd(b + off[i], size[i]); upd(s, 4);
	}
	bits = len * 8; upd(&z, 1); z = 0;
	while (len % 64 != 56) upd(&z, 1);
	for (i = 0; i < 8; i++) l[i] = bits >> (56 - 8 * i);
	upd(l, 8);
	for (i = 0; i < 20; i++) out[i] = h[i / 4] >> (24 - 8 * (i % 4));
}

static u8 *map(u64 n)
{
	u8 *p = mmap(0, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) die(1, "not enough memory");
	return p;
}
static void rdall(int fd, u8 *p, u64 n)
{
	while (n) { long r = read(fd, p, n > 1 << 20 ? 1 << 20 : n); if (r <= 0) die(1, "read error"); p += r; n -= r; }
}
static u8 *file(const char *name, u64 *n)
{
	int fd = open(name, O_RDONLY); long e; u8 *p;
	if (fd < 0 || (e = lseek(fd, 0, SEEK_END)) <= 0) die(1, "cannot open a module file");
	lseek(fd, 0, SEEK_SET); p = map(e); rdall(fd, p, e); close(fd); *n = e; return p;
}
static void save(const char *name, const u8 *p, u64 n)
{
	int fd = open(name, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0) die(1, "cannot write a file");
	while (n) { long r = write(fd, p, n > 1 << 20 ? 1 << 20 : n); if (r <= 0) die(1, "no free space"); p += r; n -= r; }
	if (close(fd)) die(1, "write error");
}
static int count(const u8 *b, u64 n, const u8 *k, u64 kn, u64 *at)
{
	int c = 0; u64 i;
	/* the ELF header is the same in all modules: compare the middle first */
	for (i = 0; i + kn <= n; i += 1)
		if (b[i] == 0x7f && b[i+1] == 'E' && !memcmp(b + i + kn / 2, k + kn / 2, 64) && !memcmp(b + i, k, kn)) { c++; *at = i; }
	return c;
}

int main(int ac, char **av)
{
	u8 hd[4096], id[20], *b, *o, *n, *q; u64 on, nn, qn, ps, end, at = 0, x; int fd, i, c;

	if (ac != 7) die(1, "usage");
	fd = open(av[1], O_RDONLY);
	if (fd < 0) die(1, "cannot open boot");
	rdall(fd, hd, sizeof(hd));
	if (memcmp(hd, "ANDROID!", 8) || rd(hd + 40) != 2 || rd(hd + 36) != 4096) die(1, "not a boot image with header version 2");
	ps = 4096;
	size[0] = rd(hd + 8); size[1] = rd(hd + 16); size[2] = rd(hd + 24); size[3] = rd(hd + 1632); size[4] = rd(hd + 1648);
	for (end = ps, i = 0; i < 5; i++) { off[i] = end; end += (size[i] + ps - 1) / ps * ps; }
	if (end > 201326592) die(1, "bad sizes in the boot header");
	b = map(end); lseek(fd, 0, SEEK_SET); rdall(fd, b, end); close(fd);
	save(av[5], b, end);
	ident(b, id);
	if (memcmp(id, b + 576, 20)) die(1, "the boot header id does not match its content");
	o = file(av[2], &on); n = file(av[3], &nn); q = file(av[4], &qn);
	if (on != nn) die(1, "module sizes differ");
	if (count(b + off[0], size[0], n, nn, &x)) die(3, "already there");
	c = count(b + off[0], size[0], o, on, &at);
	if (c != 1) die(2, "the audio module in this kernel is a different one");
	if (count(b + off[0], size[0], q, qn, &x) != 1) die(4, "the q6 module in this kernel is a different one");
	memcpy(b + off[0] + at, n, nn);
	ident(b, id); memcpy(b + 576, id, 20);
	save(av[6], b, end);
	return 0;
}
