/* Second program for periph-test, dcvs-test (-DDCVS) and batt-test (-DBATT) ("run.sh ... fuzz"): several processes write random values to every control file of our
 * drivers and call their device nodes with random arguments, all at once. For a kernel built with debug.config: what
 * counts is that it reports nothing. Prints "ST END bad=<n>", n = processes that got stuck or were killed. */
#include "nolibc.h"
#include <dirent.h>
#include <linux/input.h>
#include <linux/ioctl.h>
#define NPROC 6
#if defined(DCVS) || defined(BATT)
#define PERIPH 0
#else
#define PERIPH 1
#endif
#ifndef SECS
#define SECS 45
#endif

static char paths[900][160];
static int npath, k;
static unsigned int seed;
static unsigned int rnd(unsigned int n) { seed = seed * 1103515245 + 12345; return n ? (seed >> 8) % n : 0; }
static void say(const char *f, ...) { char b[300]; va_list a; int n; va_start(a, f); n = vsnprintf(b, sizeof(b), f, a); va_end(a); write(k, b, n); }
static int get(const char *p, char *b, int n) { int f = open(p, O_RDONLY | O_NONBLOCK), r; memset(b, 0, n); if (f < 0) return -1; r = read(f, b, n - 1); close(f); return r; }
/* nolibc's makedev() has no room for a minor above 255 */
static int node(const char *sys, const char *dev)
{
	char b[32] = "", *c;
	int m;

	if (get(sys, b, 32) <= 0 || !(c = strchr(b, ':'))) return -1;
	m = atoi(c + 1);
	return syscall(__NR_mknodat, AT_FDCWD, dev, S_IFCHR | 0600, atoi(b) << 8 | (m & 255) | (m & ~255) << 12);
}

struct dent { uint64_t ino, off; unsigned short len; unsigned char type; char name[]; };
static void walk(const char *dir, int depth)
{
	char b[4096], p[160];
	int f = open(dir, O_RDONLY | O_DIRECTORY), n, o;
	struct dent *d;

	if (f < 0) return;
	while ((n = syscall(__NR_getdents64, f, b, sizeof(b))) > 0)
		for (o = 0; o < n; o += d->len) {
			d = (struct dent *)(b + o);
			if (d->name[0] == '.' || strlen(dir) + strlen(d->name) > 150) continue;
			if (!strcmp(d->name, "power") || !strcmp(d->name, "uevent") || !strcmp(d->name, "remove") || !strcmp(d->name, "driver_override")) continue;
			snprintf(p, sizeof(p), "%s/%s", dir, d->name);
			if (d->type == DT_DIR && depth) walk(p, depth - 1);
			if (d->type == DT_REG && npath < 900) strlcpy(paths[npath++], p, 160);
		}
	close(f);
}

static int value(char *b)
{
	static const char *w[] = { "0", "1", "-1", "2147483647", "-2147483648", "4294967295", "18446744073709551615", "0xffffffff", "", "\n", " ", "%s%n", "enabled", "none", "0 0", "1 2 3 4 5 6 7 8 9", "0x5a 0xffff", "ffff ffff ffff", ":", "switch0_trigger", "timer", "7fffffff", "100", "255", "256", "65536" };
	int i, n;

	switch (rnd(6)) {
	case 0: n = snprintf(b, 64, "%d", (int)(rnd(1 << 20) - (1 << 19))); break;
	case 1: n = snprintf(b, 64, "%d %d", rnd(300), rnd(70000)); break;
	case 2: n = 1 + rnd(rnd(4) ? 40 : 4095); for (i = 0; i < n; i++) b[i] = rnd(256); break;
	case 3: n = 1 + rnd(4095); for (i = 0; i < n; i++) b[i] = "0123456789 xabcdef,\n"[rnd(20)]; break;
	default: strcpy(b, w[rnd(sizeof(w) / sizeof(*w))]); n = strlen(b);
	}
	return n;
}

static void files(void)
{
	static char b[4200];
	const char *p = paths[rnd(npath)];
	int f, n;

	if (rnd(3)) { get(p, b, 4096); return; }
	f = open(p, O_WRONLY | O_NONBLOCK); if (f < 0) return;
	n = value(b); write(f, b, n); close(f);
}

static void words(uint32_t *w, int n) { while (n--) *w++ = rnd(3) ? rnd(16) : rnd(2) ? rnd(0) : (uint32_t)-1 >> rnd(32); }

static void nodes(int i)
{
	static char b[8192];
	static const char *dev[] = { "/dev/ion", "/dev/nq-nci", "/dev/haptic" };
	static int fd[3] = { -1, -1, -1 };
	int c;
	uint32_t *w = (uint32_t *)b;

	if (fd[i] < 0 || !rnd(20)) { if (fd[i] >= 0) close(fd[i]); fd[i] = open(dev[i], O_RDWR | O_NONBLOCK); }
	if (fd[i] < 0) return;
	words(w, 64);
	if (i == 0) {
		c = rnd(3);
		if (c == 0) { uint64_t len = (uint64_t)rnd(1 << 16) << rnd(40); memcpy(b, &len, 8); w[2] = 1u << rnd(32); w[3] = rnd(2) ? 1 : rnd(0) ^ 0x80000000u; if (ioctl(fd[0], _IOWR('I', 0, char[24]), b) == 0) { memcpy(&c, b + 16, 4); close(c); } }
		else if (c == 1) { void *u = b + 512; memcpy(b + 8, &u, 8); ioctl(fd[0], _IOWR('I', 8, char[24]), b); }
		else ioctl(fd[0], rnd(2) ? _IOR('I', 9, int) : rnd(0), b);
	} else if (i == 1) {
		c = rnd(4);
		if (c == 0) ioctl(fd[1], _IOW(0xE9, 1 + rnd(12), unsigned int), (unsigned long)rnd(10));
		else if (c == 1) read(fd[1], b, rnd(600));
		else if (c == 2) { b[0] = 0x20; b[1] = rnd(3); write(fd[1], b, rnd(rnd(3) ? 8 : 600)); }
		else ioctl(fd[1], rnd(0), b);
	} else {
		struct ff_effect e;
		struct input_event v = { .type = rnd(5) ? EV_FF : rnd(32), .code = rnd(4) ? rnd(16) : rnd(0x80), .value = rnd(4) ? rnd(2) : rnd(0) };
		words((uint32_t *)&e, sizeof(e) / 4);
		e.type = rnd(8) ? rnd(2) ? FF_PERIODIC : FF_CONSTANT : rnd(0x60);
		e.id = rnd(3) ? -1 : rnd(20);
		if (e.type == FF_PERIODIC && rnd(6)) {
			struct { uint32_t id, len, hz; uint64_t data; } s = { rnd(3), rnd(4) ? rnd(9000) : rnd(0), rnd(3) ? 24000 : rnd(0), (unsigned long)b };
			int16_t cu[3] = { rnd(5) ? rnd(12) : rnd(0), rnd(0), rnd(0) };
			e.u.periodic.waveform = FF_CUSTOM;
			e.u.periodic.custom_data = rnd(8) ? rnd(2) ? (void *)&s : (void *)cu : (void *)8;
			e.u.periodic.custom_len = rnd(4) ? sizeof(cu) << rnd(3) : rnd(0);
			if (ioctl(fd[2], EVIOCSFF, &e) >= 0) v.code = e.id;
		} else if (ioctl(fd[2], EVIOCSFF, &e) >= 0) v.code = e.id;
		write(fd[2], &v, sizeof(v));
		if (!rnd(6)) ioctl(fd[2], EVIOCRMFF, (unsigned long)rnd(16));
	}
}

static void put(const char *p, const char *v) { int f = open(p, O_WRONLY); if (f >= 0) { write(f, v, strlen(v)); close(f); } }
static void load(const char *p, const char *arg) { int f = open(p, O_RDONLY | O_CLOEXEC); if (syscall(__NR_finit_module, f, arg, 0) < 0) say("ST BAD module %s\n", p); close(f); }

/* what the hardware does meanwhile; 1 = nothing now */
static int other(int i)
{
	char c[64];

#ifdef DCVS
	if (i || rnd(200)) return 1;
	snprintf(c, 64, "/sys/devices/system/cpu/cpu%d/online", 1 + rnd(3)); put(c, rnd(2) ? "1" : "0");
#elif defined(BATT)
	static const char *w[] = { "online", "tbat", "tconn", "vbus", "ibus", "stubborn", "lose", "err", "delay", "state", "soc", "rm", "fcc", "notify", "notify", "restart", "mute" };
	int n = rnd(17);

	if (!i && !rnd(300)) {	/* driver out and in again */
		syscall(__NR_delete_module, "qcom_battmgr", 0); load("/qcom_battmgr.ko", BATT);
		put("/sys/module/qcom_battmgr/parameters/xm_auth_enable", "1"); put("/sys/module/qcom_battmgr/parameters/xm_fastchg_enable", "1");
		return 0;
	}
	if (n > 14 && rnd(20)) return 1;
	snprintf(c, 64, "%s %d", w[n], n == 0 || n == 5 || n == 7 ? (int)rnd(2) : n == 6 ? (int)rnd(200) : n == 8 ? (int)rnd(20) : n > 12 && n < 15 ? (int)(0x30 + rnd(0x55)) : n > 14 ? (int)rnd(30) : rnd(4) ? (int)rnd(600) : (int)rnd(0));
	put("/proc/battfw", c); if (n == 16 || n == 6 || n == 7) { msleep(30); snprintf(c, 64, "%s 0", w[n]); put("/proc/battfw", c); }
#else
	snprintf(c, 64, rnd(2) ? "bcl %d" : "flash %d %d %d", rnd(8), rnd(50), rnd(50)); put("/proc/periph", c); (void)i;
#endif
	return 0;
}

static long now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

int main(void)
{
#ifdef DCVS
	static const char *dirs[] = { "/sys/devices/system/cpu/bus_dcvs", "/sys/devices/system/cpu/pmu_lib", "/sys/module/redwood_dcvs" };
#elif defined(BATT)
	static const char *dirs[] = { "/sys/class/qcom-battery", "/sys/module/qcom_battmgr/parameters", "/sys/class/power_supply/battery", "/sys/class/power_supply/usb", "/sys/class/power_supply/qcom-battmgr-wls",
		"/sys/class/thermal/cooling_device0", "/sys/class/thermal/thermal_zone0", "/sys/class/thermal/thermal_zone1", "/sys/class/thermal/thermal_zone2" };
#else
	static const char *dirs[] = { "/sys/bus/i2c/devices/0-005a", "/sys/bus/i2c/devices/0-0028", "/sys/class/leds/led:flash_0", "/sys/class/leds/led:torch_0", "/sys/class/leds/led:torch_1",
		"/sys/class/leds/led:switch_0", "/sys/class/leds/led:switch_1", "/sys/class/leds/led:switch_2", "/sys/class/thermal/thermal_zone0", "/sys/class/thermal/thermal_zone1",
		"/sys/class/thermal/cooling_device0", "/sys/kernel/debug/bcl_stats", "/sys/kernel/debug/bcl_0x4700_0", "/sys/kernel/debug/leds", "/sys/module/redwood_ion", "/sys/class/nfc/nq-nci" };
#endif
	int f, i, st, bad = 0, pid[NPROC];
	char p[96], b[64];
	long end, n;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("proc", "/proc", "proc", 0, 0); mount("sysfs", "/sys", "sysfs", 0, 0); mount("debugfs", "/sys/kernel/debug", "debugfs", 0, 0);
	k = open("/dev/kmsg", O_WRONLY); if (k < 0) k = 1;
#ifdef DCVS
	msleep(2000);
#elif defined(BATT)
	load("/batt_fake.ko", ""); load("/qcom_battmgr.ko", BATT); msleep(500);
#else
	load("/periph_fake.ko", ""); msleep(9000);
	for (i = 0; i < 16; i++) { snprintf(p, 96, "/sys/class/input/event%d/device/name", i); if (get(p, b, 64) > 0 && !strncmp(b, "awinic", 6)) { snprintf(p, 96, "/sys/class/input/event%d/dev", i); node(p, "/dev/haptic"); } }
	node("/sys/class/nfc/nq-nci/dev", "/dev/nq-nci"); node("/sys/class/misc/ion/dev", "/dev/ion");
#endif
	for (i = 0; i < (int)(sizeof(dirs) / sizeof(*dirs)); i++) { f = npath; walk(dirs[i], 2); say("ST %s: %d files\n", dirs[i], npath - f); }
#if PERIPH
	for (i = 0; i < 3; i++) { static const char *d[] = { "/dev/ion", "/dev/nq-nci", "/dev/haptic" }; f = open(d[i], O_RDWR | O_NONBLOCK); if (f < 0) { say("ST BAD %s errno %d\n", d[i], errno); bad++; } else close(f); }
#endif
	end = now() + SECS;
	for (i = 0; i < NPROC; i++) {
		pid[i] = fork();
		if (pid[i]) continue;
		seed = 77777 * (i + 1) + SEED;
		for (n = 0; now() < end; n++) if (PERIPH && (i & 1)) nodes(i / 2); else if (rnd(3) || other(i)) files();
		say("ST process %d: %ld calls\n", i, n);
		_exit(0);
	}
	end += 60;
	for (n = NPROC; n && now() < end;) { i = waitpid(-1, &st, WNOHANG); if (i > 0) { n--; if (st) { say("ST BAD process ended with %d\n", st); bad++; } } else msleep(200); }
	if (n) { say("ST BAD %ld stuck\n", n); bad += n; f = open("/proc/sysrq-trigger", O_WRONLY); write(f, "w", 1); close(f); }
	say("ST END bad=%d\n", bad); sleep(1); reboot(LINUX_REBOOT_CMD_POWER_OFF); return 0;
}
