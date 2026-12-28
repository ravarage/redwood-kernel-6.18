/* Gamepads for QEMU: a DualSense Edge and three Switch pads made with UHID, and the USB keyboard, mouse and tablet of QEMU.
 * Prints "HT BAD ..." for each wrong result, "HT OLD ..." for what a kernel without the newer HID fixes cannot do and
 * "HT END bad=<n> fixes=<n>/5". */
#include "nolibc.h"
#include <linux/input.h>
#include <linux/uhid.h>
enum { EDGE, CLONE, HORI, PDP, PADS };
static const struct { const char *name; int bus, vid, pid; } pad[PADS] = {
	{ "Test Edge", BUS_USB, 0x054c, 0x0df2 }, { "Test clone", BUS_BLUETOOTH, 0x057e, 0x2009 },
	{ "Test HORI", BUS_BLUETOOTH, 0x0f0d, 0x00f6 }, { "Test PDP", BUS_BLUETOOTH, 0x0e6f, 0x018c },
};
static struct shared { volatile int buttons, battery, pairs, rumble, started, stop; } *sh;
static int errors, fixes;

static void check(const char *what, long is, long lo, long hi)
{
	if (is >= lo && is <= hi)
		return;
	errors++;
	printf("HT BAD %s is %ld, should be %ld to %ld\n", what, is, lo, hi);
}

static void fixed(const char *what, int ok)
{
	fixes += ok;
	if (!ok)
		printf("HT OLD %s\n", what);
}

static long now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int get(const char *f, char *b, int n)
{
	int fd = open(f, O_RDONLY), r = -1;

	if (fd >= 0) {
		r = read(fd, b, n - 1);
		close(fd);
	}
	b[r < 0 ? 0 : r] = 0;
	return r;
}

static long num(const char *f)
{
	char b[32];

	return get(f, b, sizeof(b)) > 0 ? atol(b) : -1;
}

/* one report of n bytes: id, then vendor data */
static int rep(uint8_t *d, int id, int kind, int n)
{
	const uint8_t r[] = { 0x85, id, 0x09, 0x20, 0x95, n, kind, 0x02 };

	memcpy(d, r, sizeof(r));
	return sizeof(r);
}

static void send(int fd, const uint8_t *d, int n)
{
	static struct uhid_event e;

	e.type = UHID_INPUT2;
	e.u.input2.size = n;
	memcpy(e.u.input2.data, d, n);
	write(fd, &e, sizeof(e));
}

static void answer(int fd, int p, struct uhid_event *e)
{
	uint8_t r[49] = { 0x21, 0, 0x8e, 0, 0, 0, 0, 0x08, 0x80, 0, 0x08, 0x80, 0x70, 0x80 };
	int i;

	if (e->type == UHID_START) {
		sh[p].started = 1;
	} else if (e->type == UHID_GET_REPORT) {
		int id = e->u.get_report.rnum;
		uint32_t req = e->u.get_report.id;
		uint8_t *d = e->u.get_report_reply.data;

		memset(e, 0, sizeof(*e));
		e->type = UHID_GET_REPORT_REPLY;
		e->u.get_report_reply.id = req;
		e->u.get_report_reply.size = id == 5 ? 41 : id == 9 ? 20 : 64;
		d[0] = id;
		for (i = 1; i < 7; i++)
			d[i] = id == 9 ? i : 0;
		for (i = 7; id == 5 && i < 35; i += 4) {	/* calibration: +8192 and -8192 */
			d[i + 1] = 0x20;
			d[i + 3] = 0xe0;
		}
		write(fd, e, sizeof(*e));
	} else if (e->type == UHID_OUTPUT && p != EDGE) {
		if (e->u.output.data[0] == 0x10)
			sh[p].rumble++;
		if (e->u.output.data[0] != 1)
			return;
		r[14] = e->u.output.data[10];
		if (r[14] == 2) {	/* who are you: firmware, type, MAC */
			r[17] = p == CLONE ? 3 : 6;
			r[19] = 0x10 + p;
		} else {		/* flash: address and length again */
			memcpy(r + 15, e->u.output.data + 11, 5);
		}
		send(fd, r, sizeof(r));
	}
}

static void device(int p)
{
	static struct uhid_event e;
	uint8_t in[64], *d = e.u.create2.rd_data;
	int fd = open("/dev/uhid", O_RDWR), n = 0;
	const uint8_t head[] = { 0x06, 0x00, 0xff, 0x09, 0x01, 0xa1, 0x01, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08 };
	long next = 0;

	e.type = UHID_CREATE2;
	strcpy((char *)e.u.create2.name, pad[p].name);
	snprintf((char *)e.u.create2.uniq, 32, "00:00:00:00:00:%02x", p + 1);
	e.u.create2.bus = pad[p].bus;
	e.u.create2.vendor = pad[p].vid;
	e.u.create2.product = pad[p].pid;
	memcpy(d, head, sizeof(head));
	n = sizeof(head);
	if (p == EDGE) {
		n += rep(d + n, 1, 0x81, 63);
		n += rep(d + n, 2, 0x91, 62);
		n += rep(d + n, 5, 0xb1, 40);
		n += rep(d + n, 9, 0xb1, 19);
		n += rep(d + n, 0x20, 0xb1, 63);
	} else {
		n += rep(d + n, 0x21, 0x81, 48);
		n += rep(d + n, 0x30, 0x81, 48);
		n += rep(d + n, 1, 0x91, 48);
		n += rep(d + n, 0x10, 0x91, 48);
		n += rep(d + n, 0x80, 0x91, 48);
	}
	d[n++] = 0xc0;
	e.u.create2.rd_size = n;
	if (write(fd, &e, sizeof(e)) != sizeof(e)) {
		printf("HT BAD uhid %d %d\n", fd, errno);
		_exit(1);
	}
	while (!sh[p].stop) {
		struct pollfd pf = { .fd = fd, .events = POLLIN };

		if (poll(&pf, 1, 2) > 0 && read(fd, &e, sizeof(e)) > 0)
			answer(fd, p, &e);
		if (!sh[p].started || now() < next)
			continue;
		memset(in, 0, sizeof(in));
		if (p == EDGE) {
			next = now() + 8;
			in[0] = 1;
			memset(in + 1, 0x80, 4);
			in[8] = 8;
			in[10] = sh[p].buttons;
			in[33] = in[37] = 0x80;
			in[53] = sh[p].battery;
			send(fd, in, 64);
		} else {
			next = now() + (sh[p].pairs ? 30 : 12);
			in[0] = 0x30;
			in[2] = 0x8e;
			in[3] = sh[p].buttons;
			in[7] = in[10] = 0x08;
			in[8] = in[11] = 0x80;
			in[12] = 0x70;
			send(fd, in, 49);
			if (sh[p].pairs)
				send(fd, in, 49);
		}
	}
	close(fd);
	_exit(0);
}

static int plug(int p)
{
	int pid;

	memset(sh + p, 0, sizeof(*sh));
	sh[p].battery = 5;
	sh[p].pairs = p == CLONE;
	pid = fork();
	if (!pid)
		device(p);
	return pid;
}

static void unplug(int p, int pid)
{
	sh[p].stop = 1;
	waitpid(pid, NULL, 0);
}

/* the event device with exactly this name */
static int find(const char *name, int tries)
{
	char f[64], b[80], dev[32];
	int i, fd;

	while (tries--) {
		for (i = 0; i < 40; i++) {
			snprintf(f, sizeof(f), "/sys/class/input/event%d/device/name", i);
			if (get(f, b, sizeof(b)) <= 0)
				continue;
			b[strlen(b) - 1] = 0;
			if (strcmp(b, name))
				continue;
			snprintf(f, sizeof(f), "/sys/class/input/event%d/dev", i);
			get(f, b, sizeof(b));
			snprintf(dev, sizeof(dev), "/dev/event%d", i);
			unlink(dev);
			mknod(dev, S_IFCHR | 0600, makedev(atoi(b), atoi(strchr(b, ':') + 1)));
			fd = open(dev, O_RDWR);
			if (fd >= 0)
				return fd;
		}
		msleep(100);
	}
	return -1;
}

static int key(int fd, int code)
{
	uint8_t k[KEY_MAX / 8 + 1] = { 0 };

	ioctl(fd, EVIOCGKEY(sizeof(k)), k);
	return k[code / 8] >> (code % 8) & 1;
}

static void edge(void)
{
	static const int code[] = { BTN_TRIGGER_HAPPY1, BTN_TRIGGER_HAPPY2, BTN_TRIGGER_HAPPY3, BTN_TRIGGER_HAPPY4 };
	const char *bat = "/sys/class/power_supply/ps-controller-battery-06:05:04:03:02:01/capacity";
	int pid = plug(EDGE), fd = find(pad[EDGE].name, 80), i, ok = 1;
	long seq;

	check("Edge gamepad", fd, 0, 99);
	sh[EDGE].buttons = 1;
	msleep(150);
	check("home button", key(fd, BTN_MODE), 1, 1);
	for (i = 0; i < 4; i++) {
		sh[EDGE].buttons = 16 << i;
		msleep(150);
		ok &= key(fd, code[i]);
	}
	fixed("extra buttons of the DualSense Edge", ok);
	sh[EDGE].buttons = 0;
	check("battery", num(bat), 55, 55);
	for (i = 0; i < 20; i++) {	/* until the uevents of the start are over */
		seq = num("/sys/kernel/uevent_seqnum");
		msleep(500);
		if (num("/sys/kernel/uevent_seqnum") == seq)
			break;
	}
	check("tries until no more uevents", i, 0, 19);
	sh[EDGE].battery = 3;
	msleep(700);
	check("battery", num(bat), 35, 35);
	fixed("news of the battery level", num("/sys/kernel/uevent_seqnum") > seq);
	close(fd);
	unplug(EDGE, pid);
}

/* X and Y of a Switch pad, bit 0 is Y and bit 1 is X, HORI has them the other way round */
static void letters(int p)
{
	int pid = plug(p), fd = find(pad[p].name, p == CLONE ? 150 : 60), ok = fd >= 0, x = p == HORI ? BTN_WEST : BTN_NORTH;

	if (ok) {
		sh[p].buttons = 2;
		msleep(200);
		ok = key(fd, x) && !key(fd, BTN_WEST + BTN_NORTH - x);
		sh[p].buttons = 1;
		msleep(200);
		ok &= key(fd, BTN_WEST + BTN_NORTH - x) && !key(fd, x);
		close(fd);
	}
	fixed(pad[p].name, ok);
	unplug(p, pid);
}

/* a game that changes the strength ten times a second for t ms, returns the packets that reached the pad */
static int shake(int fd, struct ff_effect *f, int t)
{
	struct input_event e = { .type = EV_FF, .value = 1 };
	int n = sh[CLONE].rumble;
	long end = now() + t;

	while (now() < end) {
		f->u.rumble.strong_magnitude = f->u.rumble.weak_magnitude ^= 0x3000;
		check("rumble effect", ioctl(fd, EVIOCSFF, f), 0, 0);
		e.code = f->id;
		write(fd, &e, sizeof(e));
		msleep(100);
	}
	return sh[CLONE].rumble - n;
}

/* a pad with even timing rumbles, a third-party one that sends its reports in pairs has to as well */
static void rumble(void)
{
	int pid = plug(CLONE), fd = find(pad[CLONE].name, 150), n, even;
	struct ff_effect f = { .type = FF_RUMBLE, .id = -1, .replay.length = 2000 };

	check("clone gamepad", fd, 0, 99);
	sh[CLONE].buttons = 2;
	msleep(200);
	check("X of the clone", key(fd, BTN_NORTH), 1, 1);
	f.u.rumble.weak_magnitude = 0x8000;
	sh[CLONE].pairs = 0;
	msleep(500);
	even = shake(fd, &f, 2000);
	sh[CLONE].pairs = 1;
	shake(fd, &f, 5000);
	n = shake(fd, &f, 2000);
	printf("HT rumble packets in 2 s: %d even, %d in pairs\n", even, n);
	check("rumble with even timing", even, 10, 60);
	fixed("rumble of a pad that reports in pairs", n >= 10);
	close(fd);
	unplug(CLONE, pid);
}

/* gamepads come and go while others read their files and the descriptors */
static void stress(void)
{
	int pid[4], i, k;
	char f[64], b[512];

	sh[PADS].stop = 0;
	for (i = 0; i < 2; i++) {
		pid[i] = fork();
		if (!pid[i]) {
			while (!sh[PADS].stop) {
				for (k = 1; k < 60; k++) {
					snprintf(f, sizeof(f), "/sys/class/hidraw/hidraw%d/device/report_descriptor", k % 8);
					get(f, b, sizeof(b));
					snprintf(f, sizeof(f), "/sys/class/input/event%d/device/uevent", k % 16);
					get(f, b, sizeof(b));
				}
			}
			_exit(0);
		}
	}
	for (i = 0; i < 25; i++) {
		int a = plug(EDGE), c = plug(CLONE);

		sh[EDGE].buttons = 255;
		msleep(i * 13);
		unplug(EDGE, a);
		unplug(CLONE, c);
	}
	sh[PADS].stop = 1;
	for (i = 0; i < 2; i++)
		waitpid(pid[i], NULL, 0);
	msleep(300);
	check("pads left over", find(pad[EDGE].name, 1) + find(pad[CLONE].name, 1), -2, -2);
}

int main(void)
{
	static const char *usb[] = { "QEMU QEMU USB Keyboard", "QEMU QEMU USB Mouse", "QEMU QEMU USB Tablet" };
	char b[32];
	int i, fd;

	mkdir("/proc", 0755);
	mkdir("/sys", 0755);
	mount("p", "/proc", "proc", 0, 0);
	mount("s", "/sys", "sysfs", 0, 0);
	sh = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	get("/sys/class/misc/uhid/dev", b, sizeof(b));
	mknod("/dev/uhid", S_IFCHR | 0600, makedev(atoi(b), atoi(strchr(b, ':') + 1)));

	for (i = 0; i < 3; i++) {
		fd = find(usb[i], 50);
		check(usb[i], fd, 0, 99);
		close(fd);
	}
	edge();
	letters(HORI);
	letters(PDP);
	rumble();
	stress();
	printf("HT END bad=%d fixes=%d/5\n", errors, fixes);
	reboot(LINUX_REBOOT_CMD_POWER_OFF);
	for (;;)
		msleep(1000);
}
