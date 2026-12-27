// SPDX-License-Identifier: GPL-2.0
/*
 * The USB functions of the phone on a virtual cable (dummy_hcd): FunctionFS the way adb uses it and the accessory mode of
 * Android Auto, with a "PC" that talks to them through usbfs, and tethering (NCM and RNDIS). Every byte is compared. Then the cable is pulled again and
 * again in the middle of transfers. Prints "ST END bad=<n>".
 */
#include "nolibc.h"
#include <linux/usb/functionfs.h>
#include <linux/usbdevice_fs.h>
#include <linux/usb/android_accessory.h>
#include <linux/input.h>
#define AF_PACKET 17
struct ifreq_ { char name[16]; union { int index; short flags; char pad[24]; }; };
struct sockaddr_ll_ { unsigned short family, proto; int index; unsigned short type; unsigned char pkt, alen, addr[8]; };
#define G "/cfg/usb_gadget/g1/"
#define BUF 16384

static int log = 1;
static volatile long *n;	/* shared: failures, stop, bytes back from ffs and from the accessory, cable pulled */
enum { BAD, STOP, FFS, ACC, PULL };
static void say(const char *f, ...)
{
	char b[300]; va_list a; int l;

	va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a); write(log, b, l);
}
#define FAIL(...) do { if (__sync_fetch_and_add(&n[BAD], 1) < 20) say(__VA_ARGS__); } while (0)
static void want(const char *w, long got, long should) { if (got != should) FAIL("ST BAD %s: %ld, should be %ld\n", w, got, should); else say("ST ok %s\n", w); }
static int put(const char *path, const char *v) { int f = open(path, O_WRONLY), r; if (f < 0) return -errno; r = write(f, v, strlen(v)) < 0 ? -errno : 0; close(f); return r; }
static int get(const char *path, char *b, int l) { int f = open(path, O_RDONLY), r; if (f < 0) return -errno; r = read(f, b, l - 1); close(f); if (r > 0 && b[r - 1] == '\n') r--; b[r > 0 ? r : 0] = 0; return r; }
static long number(const char *path) { char b[40]; return get(path, b, 40) > 0 ? atol(b) : -1; }
static void node(const char *cls, const char *path)
{
	char b[80]; int i = 0, m, k;

	snprintf(b, 80, "/sys/class/%s/dev", cls); if (get(b, b, 40) <= 0) { FAIL("ST BAD no %s\n", cls); return; }
	while (b[i] != ':') i++;
	m = atoi(b); k = atoi(b + i + 1); unlink(path); mknod(path, S_IFCHR | 0600, m << 8 | (k & 255) | (k & ~255) << 12);
}
static int insmod(const char *path) { int f = open(path, O_RDONLY), r = syscall(__NR_finit_module, f, "", 0) ? -errno : 0; close(f); return r; }

/* the phone: ffs and accessory send back what they get */
#define EPS(size) { { 9, 4, 0, 0, 2, 255, 0x42, 1, 1 }, { 7, 5, 0x81, 2, size, 0 }, { 7, 5, 0x02, 2, size, 0 } }
struct eps { struct usb_interface_descriptor i; struct usb_endpoint_descriptor_no_audio in, out; } __attribute__((packed));
static const struct { struct usb_functionfs_descs_head_v2 h; __le32 fs, hs; struct eps e[2]; } __attribute__((packed)) descs = {
	{ FUNCTIONFS_DESCRIPTORS_MAGIC_V2, sizeof(descs), FUNCTIONFS_HAS_FS_DESC | FUNCTIONFS_HAS_HS_DESC }, 3, 3, { EPS(64), EPS(512) } };
static const struct { struct usb_functionfs_strings_head h; __le16 lang; char s[14]; } __attribute__((packed)) strs = { { FUNCTIONFS_STRINGS_MAGIC, sizeof(strs), 1, 1 }, 0x409, "ADB Interface" };

static void echo(int in, int out, int which)
{
	static char b[BUF]; long r, w;

	while (!n[STOP]) {
		if ((r = read(out, b, BUF)) <= 0) { usleep(3000); continue; }
		for (long o = 0; o < r; o += w) if ((w = write(in, b + o, r - o)) <= 0) break;
		__sync_fetch_and_add(&n[which], r);
	}
	_exit(0);
}
static int ffs_up(int *p)
{
	int c = open("/ffs/ep0", O_RDWR);

	if (c < 0 || write(c, &descs, sizeof descs) != sizeof descs || write(c, &strs, sizeof strs) != sizeof strs) { FAIL("ST BAD ffs %d\n", errno); return -1; }
	if (!(p[0] = fork())) echo(open("/ffs/ep1", O_RDWR), open("/ffs/ep2", O_RDWR), FFS);
	if (!(p[1] = fork())) { struct usb_functionfs_event e[4]; struct pollfd f = { c, POLLIN }; while (!n[STOP]) if (poll(&f, 1, 100) > 0) read(c, e, sizeof e); _exit(0); }
	return c;
}
static void acc_user(void)
{
	while (!n[STOP]) {
		static char b[BUF]; int f = open("/dev/usb_accessory", O_RDWR); long r = 0, w;

		while (f >= 0 && !n[STOP] && (r = read(f, b, BUF)) > 0) { for (long o = 0; o < r; o += w) if ((w = write(f, b + o, r - o)) <= 0) break; __sync_fetch_and_add(&n[ACC], r); }
		close(f); usleep(3000);
	}
	_exit(0);
}

/* the PC */
static struct { int fd, ifs, in[8], out[8], cls[8]; } h;
static int host_open(int ms)
{
	char p[80], b[1024]; int l;

	for (memset(&h, 0, sizeof h); ms > 0; ms -= 20, usleep(20000)) {
		for (int bus = 1; bus < 4; bus++) {
			int d; snprintf(p, 80, "/sys/bus/usb/devices/%d-1/idVendor", bus); if (get(p, b, 20) <= 0 || strcmp(b, "18d1")) continue;
			snprintf(p, 80, "/sys/bus/usb/devices/%d-1/bConfigurationValue", bus); if (number(p) != 1) continue;
			snprintf(p, 80, "/sys/bus/usb/devices/%d-1/devnum", bus); d = number(p);
			unlink("/dev/pc"); mknod("/dev/pc", S_IFCHR | 0600, makedev(189, (bus - 1) * 128 + d - 1)); if ((h.fd = open("/dev/pc", O_RDWR)) < 0) continue;
			l = read(h.fd, b, sizeof b); h.ifs = -1;
			for (int i = 18; i + 1 < l && b[i]; i += b[i]) {
				if (b[i + 1] == 4 && !b[i + 3]) { h.ifs = b[i + 2]; h.cls[h.ifs] = b[i + 6]; }
				if (b[i + 1] == 5 && h.ifs >= 0) { if (b[i + 2] & 0x80) h.in[h.ifs] = (unsigned char)b[i + 2]; else h.out[h.ifs] = b[i + 2]; }
			}
			h.ifs++; for (int i = 0; i < h.ifs; i++) ioctl(h.fd, USBDEVFS_CLAIMINTERFACE, &i);
			return h.ifs;
		}
	}
	return -1;
}
static long bulk(int ep, void *b, int l, int ms) { struct usbdevfs_bulktransfer t = { ep, l, ms, b }; int r = ioctl(h.fd, USBDEVFS_BULK, &t); return r < 0 ? -errno : r; }
static long ctrl(int type, int req, int val, int idx, void *b, int l) { struct usbdevfs_ctrltransfer t = { type, req, val, idx, l, 1000, b }; int r = ioctl(h.fd, USBDEVFS_CONTROL, &t); return r < 0 ? -errno : r; }
static int trip(int i, int l, int seed)
{
	static char a[BUF], b[BUF]; long r, o;

	for (int k = 0; k < l; k++) a[k] = seed + k * 7 + (k >> 8);
	if ((r = bulk(h.out[i], a, l, 3000)) != l) return -1000 + r;
	if (l % 512 == 0 && l < BUF && (r = bulk(h.out[i], a, 0, 3000))) return -1000 + r;	/* nothing else ends such a message */
	for (o = 0; o < l; o += r) if ((r = bulk(h.in[i], b + o, (l - o + 511) & ~511, 3000)) < 0) return -2000 + r;	/* 0: the end of the message before */
	return o == l && !memcmp(a, b, l) ? 0 : -1;
}
static int exits(int p, int sec) { int st; for (int i = 0; i < sec * 20; i++) { if (waitpid(p, &st, WNOHANG) == p) return st; usleep(50000); } return -1; }

/* tethering: frames of every size through both network devices, as fast as they go */
static int eth(const char *name)
{
	struct ifreq_ i = {}; struct sockaddr_ll_ a = { AF_PACKET, 0xb588 }; int s = syscall(__NR_socket, AF_PACKET, 3, 0xb588);

	strlcpy(i.name, name, 16); i.flags = 1; if (ioctl(s, 0x8914, &i) || ioctl(s, 0x8933, &i)) return -1;
	a.index = i.index; return syscall(__NR_bind, s, &a, sizeof a) ? -1 : s;
}
static void fill(unsigned char *b, int l, unsigned int k, int dir)
{
	memset(b, 0xff, 6); memset(b + 6, 2, 6); b[12] = 0x88; b[13] = 0xb5; b[14] = dir; memcpy(b + 16, &k, 4); memcpy(b + 20, &l, 4);
	for (int i = 24; i < l; i++) b[i] = i * 5 + k;
}
static void tether(int from, int to, int dir, int count)
{
	static unsigned char b[2000], c[2000]; unsigned int seen = 0, k = 0; int l; struct pollfd p = { to, POLLIN };

	while (seen < (unsigned int)count) {
		for (int i = 0; i < 16 && k < (unsigned int)count; i++, k++) { l = 60 + k * 131 % 1455; fill(b, l, k, dir); if (write(from, b, l) != l) { FAIL("ST BAD send %d\n", errno); return; } }
		while (seen < k) {
			unsigned int no;

			if (poll(&p, 1, 2000) <= 0) { FAIL("ST BAD tethering %d: %u of %u frames\n", dir, seen, k); return; }
			l = read(to, c, sizeof c); if (l < 24 || c[14] != dir) continue;	/* our own, seen on the way out */
			memcpy(&no, c + 16, 4); fill(b, 60 + no * 131 % 1455, no, dir);
			if (no != seen || l != (int)(60 + no * 131 % 1455) || memcmp(b, c, l)) { FAIL("ST BAD tethering %d: frame %u is %u, %d bytes\n", dir, seen, no, l); return; }
			seen++;
		}
	}
	say("ST ok %d frames %s\n", count, dir ? "to the phone" : "to the PC");
}
int main(void)
{
	static const unsigned char mouse[] = { 5, 1, 9, 2, 0xa1, 1, 9, 1, 0xa1, 0, 5, 9, 0x19, 1, 0x29, 3, 0x15, 0, 0x25, 1, 0x95, 3, 0x75, 1, 0x81, 2, 0x95, 1, 0x75, 5, 0x81, 1, 5, 1, 9, 0x30, 9, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 8, 0x95, 2, 0x81, 6, 0xc0, 0xc0 };
	char udc[60], b[400]; int p[6], f, ffs, r;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/cfg", 0755); mkdir("/ffs", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); mount("c", "/cfg", "configfs", 0, 0);
	mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11)); log = open("/dev/kmsg", O_WRONLY);
	n = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	want("dummy_hcd", insmod("/dummy_hcd.ko"), 0); strcpy(udc, "dummy_udc.0");

	mkdir(G, 0755); put(G "idVendor", "0x18d1"); put(G "idProduct", "0x2d01"); mkdir(G "strings/0x409", 0755); put(G "strings/0x409/serialnumber", "test"); mkdir(G "configs/b.1", 0755);
	want("ffs function", mkdir(G "functions/ffs.adb", 0755), 0); want("accessory function", mkdir(G "functions/accessory.gs2", 0755), 0);
	want("mount", mount("adb", "/ffs", "functionfs", 0, 0), 0); if ((ffs = ffs_up(p)) < 0) goto end;
	symlink("/cfg/usb_gadget/g1/functions/ffs.adb", G "configs/b.1/f1"); symlink("/cfg/usb_gadget/g1/functions/accessory.gs2", G "configs/b.1/f2");
	node("misc/usb_accessory", "/dev/usb_accessory"); if (!(p[2] = fork())) acc_user();
	want("cable in", put(G "UDC", udc), 0); want("interfaces", host_open(10000), 2); usleep(200000);
	get("/sys/class/android_usb/android0/state", b, 40); want("state", strcmp(b, "CONFIGURED"), 0);

	/* every length around the packet size, then many */
	for (int i = 0; i < 2; i++) {
		static const int len[] = { 1, 63, 64, 65, 511, 512, 513, 1024, 4096, 16383, 16384 };
		for (int k = 0; k < 11; k++) if ((r = trip(i, len[k], k + i))) FAIL("ST BAD %s with %d bytes: %d\n", i ? "accessory" : "ffs", len[k], r);
		for (int k = 0; k < 300 && !n[BAD]; k++) if ((r = trip(i, 1 + (k * 7919) % BUF, k))) FAIL("ST BAD %s round %d: %d\n", i ? "accessory" : "ffs", k, r);
	}
	say("ST bytes: ffs %ld, accessory %ld\n", n[FFS], n[ACC]);

	/* what a car does before accessory mode, then a mouse of the car */
	f = open("/dev/usb_accessory", O_RDWR); b[0] = b[1] = 0; want("protocol", ctrl(0xc0, ACCESSORY_GET_PROTOCOL, 0, 0, b, 2), 2); want("version", b[0], 2);
	want("not started", ioctl(f, ACCESSORY_IS_START_REQUESTED, 0), 0); strcpy(b, "Car"); want("string", ctrl(0x40, ACCESSORY_SEND_STRING, 0, ACCESSORY_STRING_MODEL, b, 4), 4);
	want("string of 300", ctrl(0x40, ACCESSORY_SEND_STRING, 0, ACCESSORY_STRING_URI, memset(b, 'u', 300), 300), 300); want("bad string index", ctrl(0x40, ACCESSORY_SEND_STRING, 0, 77, b, 4), 4);
	usleep(50000); want("string there", ioctl(f, ACCESSORY_GET_STRING_MODEL, b), 4); want("same", strcmp(b, "Car"), 0); want("long string cut", ioctl(f, ACCESSORY_GET_STRING_URI, b), 256);
	want("start", ctrl(0x40, ACCESSORY_START, 0, 0, 0, 0), 0); want("started", ioctl(f, ACCESSORY_IS_START_REQUESTED, 0), 1); close(f);
	want("mouse", ctrl(0x40, ACCESSORY_REGISTER_HID, 1, sizeof mouse, 0, 0), 0); want("description 1", ctrl(0x40, ACCESSORY_SET_HID_REPORT_DESC, 1, 0, (void *)mouse, 20), 20);
	want("wrong place", ctrl(0x40, ACCESSORY_SET_HID_REPORT_DESC, 1, 21, (void *)mouse, 5) < 0, 1); want("description 2", ctrl(0x40, ACCESSORY_SET_HID_REPORT_DESC, 1, 20, (void *)mouse + 20, sizeof mouse - 20), sizeof mouse - 20);
	f = -1; for (int i = 0; i < 40 && f < 0; i++) { usleep(50000); for (int k = 0; k < 10; k++) { char s[60]; snprintf(s, 60, "/sys/class/input/event%d/device/capabilities/rel", k); if (get(s, b, 20) > 0 && b[0] != '0') { snprintf(s, 60, "input/event%d", k); node(s, "/dev/ev"); f = open("/dev/ev", O_RDONLY | O_NONBLOCK); } } }
	want("input device", f >= 0, 1); { char e[3] = { 1, 5, -3 }; struct input_event v[8]; int x = 0, y = 0, k = 0, l; want("move", ctrl(0x40, ACCESSORY_SEND_HID_EVENT, 1, 0, e, 3), 3); usleep(100000); l = read(f, v, sizeof v);
		for (int i = 0; i < l / (int)sizeof *v; i++) { if (v[i].type == EV_REL) *(v[i].code ? &y : &x) = v[i].value; if (v[i].type == EV_KEY && v[i].value) k = v[i].code; } want("x", x, 5); want("y", y, -3); want("button", k, BTN_LEFT); }
	close(f); want("mouse away", ctrl(0x40, ACCESSORY_UNREGISTER_HID, 1, 0, 0, 0), 0); want("twice", ctrl(0x40, ACCESSORY_UNREGISTER_HID, 1, 0, 0, 0) < 0, 1);
	for (int i = 1; i < 40; i++) ctrl(0x40, ACCESSORY_REGISTER_HID, i, sizeof mouse, 0, 0), ctrl(0x40, ACCESSORY_SET_HID_REPORT_DESC, i, 0, (void *)mouse, sizeof mouse);	/* the cable goes with these still there */
	close(h.fd);

	/* pulled in the middle, by a phone that changes its functions or a PC that resets */
	if (!(p[3] = fork())) { for (int k = 0; !n[STOP]; k++) { if (host_open(200) < 0) continue; for (int j = 0; j < 200 && trip(j & 1, 1 + (j * 977) % BUF, j) > -2; j++) ; if (k % 3 == 2) ioctl(h.fd, USBDEVFS_RESET, 0); close(h.fd); } _exit(0); }
	for (int k = 0; k < ROUNDS; k++) { usleep(150000 + k * 7919 % 300000); if ((r = put(G "UDC", "\n"))) FAIL("ST BAD unplug %d\n", r); if ((r = put(G "UDC", udc))) FAIL("ST BAD plug %d\n", r); }
	kill(p[3], 9); want("PC ends", exits(p[3], 20) >= 0, 1); want("PC again", host_open(10000), 2); usleep(300000);
	for (int i = 0; i < 2; i++) { while (bulk(h.in[i], b, sizeof b & ~511, 200) >= 0) ; want(i ? "accessory after that" : "ffs after that", trip(i, 5000, 9), 0); }
	close(h.fd); say("ST bytes: ffs %ld, accessory %ld\n", n[FFS], n[ACC]);

	n[STOP] = 1; want("unplug", put(G "UDC", "\n"), 0); for (int i = 0; i < 3; i++) { kill(p[i], 9); want("user ends", exits(p[i], 20) >= 0, 1); } close(ffs);
	unlink(G "configs/b.1/f1"); unlink(G "configs/b.1/f2"); want("ffs away", rmdir(G "functions/ffs.adb"), 0); want("accessory away", rmdir(G "functions/accessory.gs2"), 0); want("umount", umount2("/ffs", 0), 0);
	rmdir(G "configs/b.1"); rmdir(G "strings/0x409"); want("gadget away", rmdir(G), 0);
	/* tethering */
	{ static const char *const mod[] = { "/mii.ko", "/usbnet.ko", "/cdc_ether.ko", "/cdc_ncm.ko", "/rndis_host.ko" }; for (int i = 0; i < 5; i++) insmod(mod[i]); }
	mkdir(G, 0755); put(G "idVendor", "0x18d1"); put(G "idProduct", "0x4eeb"); mkdir(G "configs/b.1", 0755);
	for (int k = 0; k < 10; k++) {
		static const char *const fn[] = { "ncm.gs6", "rndis.rndis" }; const char *w = fn[k / 5]; char q[80];

		if (k % 5 == 0) {
			unlink(G "configs/b.1/f1"); rmdir(G "functions/ncm.gs6"); snprintf(q, 80, G "functions/%s", w); want(w, mkdir(q, 0755), 0);
			snprintf(q, 80, G "functions/%s/host_addr", w); put(q, "02:00:00:00:00:01"); snprintf(q, 80, G "functions/%s/dev_addr", w); put(q, "02:00:00:00:00:02");
			snprintf(q, 80, G "functions/%s", w); symlink(q, G "configs/b.1/f1");
		}
		char pc[20], ph[20]; int a = -1, c = -1; want("tethering on", put(G "UDC", udc), 0); snprintf(q, 80, G "functions/%s/ifname", w); get(q, ph, 20);
		for (int i = 0; i < 100 && a < 0; i++) { usleep(100000); snprintf(pc, 20, "%s", "usb1"); a = eth(pc); if (a < 0) a = eth(strcpy(pc, "eth0")); }
		c = eth(ph); if (a < 0 || c < 0) { FAIL("ST BAD no network device: %s %d, PC %d\n", ph, c, a); break; }
		for (int i = 0; i < 60; i++) { snprintf(q, 80, "/sys/class/net/%s/carrier", pc); if (number(q) == 1) { snprintf(q, 80, "/sys/class/net/%s/carrier", ph); if (number(q) == 1) break; } usleep(100000); }
		usleep(300000); tether(c, a, 0, 2000); tether(a, c, 1, 2000);
		if (!(p[4] = fork())) { static unsigned char x[1500]; fill(x, 1500, 0, 2); while (write(k & 1 ? a : c, x, 1500) > 0) ; _exit(0); }
		usleep(100000); want("tethering off under load", put(G "UDC", "\n"), 0); close(a); close(c); kill(p[4], 9); want("sender ends", exits(p[4], 20) >= 0, 1); if (n[BAD]) break;
	}
end:
	say("ST END bad=%ld\n", n[BAD]); usleep(300000); reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return 0;
}
