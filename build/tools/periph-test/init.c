/* Check for QEMU: the vibration (haptic_hv), NFC (nfc_i2c), flash LED (leds-qti-flash) and battery limiter (qti_bcl_pmic5)
 * drivers, the clock (rtc-pm8xxx) and the temperature alarm of the PMIC with the fake chips in mod/. Prints "ST BAD ..." for each wrong result and "ST END bad=<n>". */
#include "nolibc.h"
#include <linux/input.h>
#include <linux/ioctl.h>
#define NFC_SET_PWR _IOW(0xE9, 1, unsigned int)
#define ESE_SET_PWR _IOW(0xE9, 2, unsigned int)
#define ESE_GET_PWR _IOR(0xE9, 3, unsigned int)
enum { NFC_OFF, NFC_ON, NFC_ENABLE = 7, NFC_DISABLE };
enum { ESE_ON, ESE_OFF, ESE_COLD_RESET };
struct stream { uint32_t id, len, hz; uint64_t data; };
struct hap { int state, starts, stops, ms, seq, gain, rtp, sum, fifo; };

static int k, nbad;
static char st[600];
static void say(const char *f, ...) { char b[300]; va_list a; int n; va_start(a, f); n = vsnprintf(b, sizeof(b), f, a); va_end(a); write(k, b, n); }
static void bad(const char *w, int is, int lo, int hi) { nbad++; say("ST BAD %s is %d, should be %d to %d\n", w, is, lo, hi); }
static void range(const char *w, int is, int lo, int hi) { if (is < lo || is > hi) bad(w, is, lo, hi); }
static void want(const char *w, int is, int should) { range(w, is, should, should); }
static int get(const char *p, char *b, int n) { int f = open(p, O_RDONLY), r; memset(b, 0, n); if (f < 0) return -errno; r = read(f, b, n - 1); if (r < 0) r = -errno; close(f); return r; }
static int put(const char *p, const char *v) { int f = open(p, O_WRONLY), r; if (f < 0) return -errno; r = write(f, v, strlen(v)) < 0 ? -errno : 0; close(f); return r; }
static int ctl(int fd, unsigned long c, unsigned long a) { int r = ioctl(fd, c, a); return r < 0 ? -errno : r; }
static int ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static void node(const char *sys, const char *dev) { char b[32], *c; if (get(sys, b, 32) <= 0) return; c = strchr(b, ':'); unlink(dev); mknod(dev, S_IFCHR | 0600, makedev(atoi(b), atoi(c + 1))); }

/* "name=value" of /proc/periph */
static int val(const char *n) { char *p = strstr(st, n); return p ? atoi(p + strlen(n)) : -9999; }
static int hex(const char *n) { char *p = strstr(st, n); return p ? strtol(p + strlen(n), 0, 16) : -9999; }
static void look(void) { get("/proc/periph", st, sizeof(st)); }
static struct hap hap(void) { look(); return (struct hap){ val("state="), val("starts="), val("stops="), val("last_ms="), val("seq="), val("gain="), val("rtp="), val("sum="), val("fifo_max=") }; }
static struct hap hap_end(int n) { struct hap h = hap(); while (n-- > 0 && (h.state || !h.starts)) { msleep(10); h = hap(); } return h; }
/* the chip runs dry 21 ms after it asks for data; a busy machine can keep the emulator from answering in time */
static int late(void) { msleep(300); look(); return val("late=") >= 20; }
static void clear(void) { want("clear", put("/proc/periph", "nfc mute=0"), 0); }

static int ev, slot, slots[2] = { -1, -1 };	/* an effect keeps its type, so one slot each */

static int upload(int type, int len, void *custom, int custom_len)
{
	struct ff_effect e = { .type = type, .id = slots[type == FF_PERIODIC], .replay.length = len };
	int r;

	if (type == FF_PERIODIC) { e.u.periodic.waveform = FF_CUSTOM; e.u.periodic.magnitude = 0x7fff; e.u.periodic.custom_data = custom; e.u.periodic.custom_len = custom_len; }
	r = ctl(ev, EVIOCSFF, (unsigned long)&e);
	if (!r) slot = slots[type == FF_PERIODIC] = e.id;
	return r;
}

static void play(int code, int v) { struct input_event e = { .type = EV_FF, .code = code, .value = v }; want("event", write(ev, &e, sizeof(e)), sizeof(e)); }
static int open_input(void)
{
	char p[64], b[64];
	int i;

	for (i = 0; i < 16; i++) {
		snprintf(p, 64, "/sys/class/input/event%d/device/name", i);
		if (get(p, b, 64) > 0 && !strncmp(b, "awinic", 6)) {
			snprintf(p, 64, "/sys/class/input/event%d/dev", i); node(p, "/dev/haptic");
			return open("/dev/haptic", O_RDWR);
		}
	}
	return -1;
}

static char wave[2][60000];
static int send(int w, int n) { struct stream s = { 1, n, 24000, (uint64_t)(unsigned long)wave[w] }; return upload(FF_PERIODIC, 0, &s, sizeof(s)); }

static int ram_num(void) { char b[64], *p; get("/sys/bus/i2c/drivers/haptic_hv/0-005a/ram_num", b, 64); p = b; while (*p && (*p < '0' || *p > '9')) p++; return atoi(p); }

static void haptics(void)
{
	int16_t c[3] = { 3 };
	int i, p, q, sum = 0, slow = 0;
	struct hap h;

	ev = open_input(); slots[0] = slots[1] = -1; want("haptic device", ev >= 0, 1);
	for (i = 0; i < 60 && ram_num() != 12; i++) msleep(200);
	want("waves in the chip", ram_num(), 12);

	clear(); want("effect 3", upload(FF_PERIODIC, 0, c, 6), 0); want("length of effect 3", c[2], 19); play(slot, 1);
	h = hap_end(200); want("effect starts", h.starts, 1); want("wave", h.seq, 4); range("effect ms", h.ms, 19, 60); want("gain", h.gain, 128);
	c[0] = 10; want("effect that does not exist", upload(FF_PERIODIC, 0, c, 6), -ERANGE);

	clear(); want("constant", upload(FF_CONSTANT, 100, 0, 0), 0); play(slot, 1);
	h = hap_end(200); want("constant starts", h.starts, 1); range("constant ms", h.ms, 90, 160);
	clear(); want("long", upload(FF_CONSTANT, 5000, 0, 0), 0); play(slot, 1); msleep(100); want("runs", hap().state, 7); play(slot, 0);
	h = hap_end(100); want("stopped", h.state, 0); range("stop ms", h.ms, 40, 400);
	play(FF_GAIN, 0x4000); msleep(30); want("half gain", hap().gain, 64);

	for (i = 0; i < 60000; i++) { wave[0][i] = i * 7 & 127; wave[1][i] = 1; }
	for (i = 0; i < 12000; i++) sum += wave[0][i];
	do { clear(); want("stream", send(0, 12000), 0); play(slot, 1); h = hap_end(300); } while (h.rtp != 12000 && late() && slow++ < 20);
	want("stream bytes", h.rtp, 12000); want("stream sum", h.sum, sum); range("stream ms", h.ms, 450, 800); range("fifo", h.fifo, 1, 2048);
	/* short streams, each after another kind of effect: every byte must arrive */
	for (i = 0; i < 40; i++) {
		c[0] = i % 10;
		if (i % 4 == 0) { want("before", upload(FF_PERIODIC, 0, c, 6), 0); play(slot, 1); msleep(i); }
		if (i % 4 == 1) { want("before", upload(FF_CONSTANT, 10, 0, 0), 0); play(slot, 1); msleep(i); }
		if (i % 4 == 2) { want("before", send(1, 5000), 0); play(slot, 1); msleep(i * 4); play(slot, 0); msleep(20); }
		want("short", send(0, 3000), 0); msleep(20); clear(); play(slot, 1);
		msleep(60); h = hap_end(100); if (h.rtp == 3000) continue;
		if (late() && slow++ < 40) { i--; continue; }
		bad("bytes of short stream", h.rtp, 3000, 3000); say("ST short %d: %s\n", i, st);
	}
	do {
		clear(); want("first stream", send(0, 60000), 0); play(slot, 1); msleep(200); want("second stream", send(1, 6000), 0); play(slot, 1);
		msleep(100); h = hap_end(300);
	} while ((h.starts != 2 || h.rtp < 8000) && late() && slow++ < 60);
	want("second starts", h.starts, 2); want("second ends", h.state, 0); range("bytes of both", h.rtp, 8000, 20000);
	say("ST streams again because of a late answer: %d\n", slow);
	clear(); want("stream to stop", send(0, 60000), 0); play(slot, 1); msleep(200); play(slot, 0);
	h = hap_end(100); want("stream stopped", h.state, 0); range("bytes when stopped", h.rtp, 2000, 12000);

	/* two users and the interrupt at once */
	p = fork();
	if (!p) { for (i = 0; i < 150; i++) { get("/sys/bus/i2c/drivers/haptic_hv/0-005a/f0", st, 64); put("/sys/bus/i2c/drivers/haptic_hv/0-005a/gain", "0x60"); } _exit(0); }
	for (i = 0; i < 150; i++) {
		c[0] = i % 10;
		if (i % 3 == 0) want("loop constant", upload(FF_CONSTANT, 10 + i % 40, 0, 0), 0);
		else if (i % 3 == 1) want("loop stream", send(0, 3000 + i * 10), 0);
		else want("loop effect", upload(FF_PERIODIC, 0, c, 6), 0);
		play(slot, 1); msleep(i % 25); if (i % 4 == 0) play(slot, 0);
	}
	waitpid(p, &q, 0); play(slot, 0); msleep(300); want("quiet at the end", hap().state, 0);
}

static int key_fd[2];
/* events of a key since the last call: a digit each, 1 = pressed, 2 = released */
static int keys_seen(int n) { struct input_event e; int s = 0; msleep(30); while (read(key_fd[n], &e, sizeof(e)) == sizeof(e)) if (e.type == EV_KEY) s = s * 10 + (e.value ? 1 : 2); return s; }
static void hold(int v) { char b[16]; snprintf(b, 16, "keys %d", v); want("keys", put("/proc/periph", b), 0); }

static void power_key(void)
{
	static const char block[] = "/sys/module/pm8941_pwrkey/parameters/redwood_block_power";
	char p[64], b[64];
	int i, n;

	key_fd[0] = key_fd[1] = -1;
	for (i = 0; i < 16; i++) {
		snprintf(p, 64, "/sys/class/input/event%d/device/name", i); if (get(p, b, 64) <= 0) continue;
		n = !strncmp(b, "pmic_pwrkey", 11) ? 0 : !strncmp(b, "pmic_resin", 10) ? 1 : -1; if (n < 0) continue;
		snprintf(p, 64, "/sys/class/input/event%d/dev", i); node(p, n ? "/dev/k1" : "/dev/k0"); key_fd[n] = open(n ? "/dev/k1" : "/dev/k0", O_RDONLY | O_NONBLOCK);
	}
	want("keys found", key_fd[0] >= 0 && key_fd[1] >= 0, 1);
	hold(128); want("power down", keys_seen(0), 1); hold(0); want("power up", keys_seen(0), 2);
	msleep(100); hold(64); want("volume down", keys_seen(1), 1); hold(0); want("volume up", keys_seen(1), 2);
	msleep(100); want("block", put(block, "1"), 0);
	hold(128); want("blocked", keys_seen(0), 0); hold(0); want("blocked", keys_seen(0), 0);
	hold(64); want("volume works", keys_seen(1), 1); hold(0); want("volume works", keys_seen(1), 2);
	/* the call ends while the ear still presses the key: no press, and the next one counts */
	msleep(100); hold(128); want("blocked", keys_seen(0), 0); want("unblock", put(block, "0"), 0); hold(0); want("rest of a blocked press", keys_seen(0), 0);
	msleep(100); hold(128); want("power again", keys_seen(0), 1);
	/* held when the call starts: the release has to be seen */
	put(block, "1"); hold(0); want("release in a call", keys_seen(0), 2); put(block, "0");
}

static int rd(int fd, char *b, int n) { int r = read(fd, b, n); return r < 0 ? -errno : r; }

static void nfc(void)
{
	static const char reset[] = { 0x20, 0, 1, 0 };
	char b[300];
	int fd, i, t, c, s;

	node("/sys/class/nfc/nq-nci/dev", "/dev/nq-nci");
	clear(); fd = open("/dev/nq-nci", O_RDWR); want("nfc device", fd >= 0, 1);
	want("power on", ctl(fd, NFC_SET_PWR, NFC_ON), 0); look(); want("ven", val("ven="), 1); want("firm", val("firm="), 0);
	for (i = 0; i < 3; i++) {
		c = fork();
		if (!c) { msleep(100); _exit(write(fd, reset, 4) != 4); }
		want("header", rd(fd, b, 3), 3); want("reset response", b[0] == 0x40 && b[1] == 0 && b[2] == 1, 1); want("payload", rd(fd, b, 1), 1); want("status", b[0], 0);
		want("header 2", rd(fd, b, 3), 3); want("reset notification", b[0] == 0x60 && b[2] == 10, 1); want("payload 2", rd(fd, b, 10), 10);
		waitpid(c, &s, 0); want("write", s, 0); look(); want("queue empty", val("queued="), 0);
	}

	/* the secure element resets while the NFC service does not read */
	want("ese state", ctl(fd, ESE_GET_PWR, 0), 1);
	want("ese reset, nfc off", ctl(fd, ESE_SET_PWR, ESE_COLD_RESET), 0);
	put("/proc/periph", "nfc mute=1"); t = ms(); want("ese reset, no answer", ctl(fd, ESE_SET_PWR, ESE_COLD_RESET), -EIO); range("ms", ms() - t, 80, 1000);
	/* and while it does: the driver keeps the answer from the service */
	put("/proc/periph", "nfc mute=0"); want("enable", ctl(fd, NFC_SET_PWR, NFC_ENABLE), 0);
	c = fork(); if (!c) _exit(rd(fd, b, 3) != 0);
	msleep(100); want("ese reset, nfc on", ctl(fd, ESE_SET_PWR, ESE_COLD_RESET), 0); waitpid(c, &s, 0); want("reader got nothing", s, 0);
	put("/proc/periph", "nfc mute=1"); t = ms(); want("ese reset, no reader", ctl(fd, ESE_SET_PWR, ESE_COLD_RESET), -EIO); range("ms", ms() - t, 1900, 4000);
	want("disable", ctl(fd, NFC_SET_PWR, NFC_DISABLE), 0); clear();

	want("power off", ctl(fd, NFC_SET_PWR, NFC_OFF), 0); look(); want("ven off", val("ven="), 0);
	want("ese on", ctl(fd, ESE_SET_PWR, ESE_ON), 0); look(); want("ven for ese", val("ven="), 1);
	want("ese off", ctl(fd, ESE_SET_PWR, ESE_OFF), 0); look(); want("ven after ese", val("ven="), 0);
	c = fork(); if (!c) { rd(fd, b, 3); _exit(0); } msleep(100); kill(c, SIGKILL); waitpid(c, &s, 0); want("killed reader", s, 9);
	close(fd); fd = open("/dev/nq-nci", O_RDWR | O_NONBLOCK); want("empty read", rd(fd, b, 3), -EAGAIN); close(fd);
}

static int led(const char *n, const char *v) { char p[96]; snprintf(p, 96, "/sys/class/leds/led:%s/brightness", n); return put(p, v); }
static int leds(void) { look(); return hex("leds="); }

static void camera(const char *c) { want(c, put("/proc/periph", c), 0); }

static void flash(void)
{
	/* a timed flash of the camera, then one that is switched off early, before and after it fires */
	want("torch 0", led("torch_0", "100"), 0); camera("flash 2 50 200"); camera("flash 1"); want("not yet", leds(), 0);
	msleep(120); want("fired", leds(), 1); msleep(250); want("ended", leds(), 0);
	want("torch 0", led("torch_0", "100"), 0); camera("flash 2 100 300"); camera("flash 1"); msleep(20); camera("flash 0"); msleep(200); want("fires after it was cancelled", leds(), 0);
	want("torch 0", led("torch_0", "100"), 0); camera("flash 2 0 300"); camera("flash 1"); want("on", leds(), 1); msleep(50); camera("flash 0"); want("off", leds(), 0);
	want("torch 0", led("torch_0", "100"), 0); camera("flash 1"); msleep(500); want("torch stays on after a photo", leds(), 1); camera("flash 0"); want("torch off", leds(), 0);

	want("leds off", leds(), 0);
	want("torch 0", led("torch_0", "100"), 0); want("still off", leds(), 0);
	want("switch 0", led("switch_0", "1"), 0); want("led 0 on", leds(), 1); range("current 0", hex("target="), 7, 8); want("module", hex("module="), 0x80);
	want("switch 0 off", led("switch_0", "0"), 0); want("led 0 off", leds(), 0); want("module off", hex("module="), 0);

	want("flash 0", led("flash_0", "700"), 0); want("flash 1", led("flash_1", "700"), 0); want("torch 0 held by flash", led("torch_0", "50"), 0);
	want("switch 2", led("switch_2", "1"), 0); want("both on", leds(), 3); want("current of flash", hex("target="), 55); want("lmh", hex("lmh="), 1);
	want("safety timer", hex("timer=") & 0x80, 0x80);
	want("switch 2 off", led("switch_2", "0"), 0); want("both off", leds(), 0);
	want("torch 0 again", led("torch_0", "50"), 0); want("switch 0", led("switch_0", "1"), 0); want("torch on", leds(), 1); want("no timer", hex("timer=") & 0x80, 0);
	want("off", led("switch_0", "0"), 0); want("all off", leds(), 0);
}

/* the limits start when the battery drops and end when it is back, each time */
static void battery(void)
{
	int i;

	for (i = 0; i < 3; i++) {
		want("no limit", (look(), val("cool=")), 0);
		want("dip", put("/proc/periph", "bcl 1"), 0); msleep(500); want("limit of level 0", (look(), val("cool=")), 2);
		want("deep dip", put("/proc/periph", "bcl 3"), 0); msleep(700); want("limit of level 1", (look(), val("cool=")), 4);
		want("back", put("/proc/periph", "bcl 0"), 0); msleep(700);
	}
	want("no limit at the end", (look(), val("cool=")), 0);
}

/* the clock of the phone cannot be set; its alarm wakes the phone */
static void rtc(void)
{
	char p[64], b[64], al[64], w[16];
	int i, n = -1, last, now, t, a;

	for (i = 0; i < 4; i++) { snprintf(p, 64, "/sys/class/rtc/rtc%d/name", i); if (get(p, b, 64) > 0 && strstr(b, "rtc-pm8xxx")) n = i; }
	want("clock found", n >= 0, 1); if (n < 0) return;
	snprintf(p, 64, "/sys/class/rtc/rtc%d/since_epoch", n); snprintf(al, 64, "/sys/class/rtc/rtc%d/wakealarm", n);
	get(p, b, 64); last = atoi(b); t = ms(); i = last;
	while (ms() - t < 3000) { get(p, b, 64); now = atoi(b); if (now < last || now > last + 1) { bad("clock jumps to", now, last, last + 1); break; } last = now; }
	range("seconds in 3 s", last - i, 2, 4);
	look(); a = val("alarms=");
	want("alarm", put(al, "+2"), 0); look(); want("alarm on", val("alarm_on="), 1); want("second alarm", put(al, "+5"), -EBUSY);
	msleep(3500); look(); want("alarm came", val("alarms="), a + 1); want("alarm off again", val("alarm_on="), 0); get(al, b, 64); want("no alarm left", b[0] > '0', 0);
	want("alarm to cancel", put(al, "+2"), 0); want("cancel", put(al, "0"), 0); msleep(3000); look(); want("cancelled alarm came", val("alarms="), a + 1);
	/* one after the other, as Android sets them */
	for (i = 0; i < 3; i++) { get(p, b, 64); snprintf(w, 16, "%d", atoi(b) + 1 + i % 2); want("next alarm", put(al, w), 0); msleep(2600); look(); want("alarms in a row", val("alarms="), a + 2 + i); }
}

/* PMIC too hot: cooling starts at once, and ends when it is cooler */
static void hot(void)
{
	char p[64], b[64]; int i, n = -1, t0;

	for (i = 0; i < 8; i++) { snprintf(p, 64, "/sys/class/thermal/thermal_zone%d/type", i); if (get(p, b, 64) > 0 && !strncmp(b, "pm7325", 6)) n = i; }
	want("temperature zone", n >= 0, 1); if (n < 0) return;
	snprintf(p, 64, "/sys/class/thermal/thermal_zone%d/temp", n);
	get(p, b, 64); t0 = atoi(b); range("cool temperature", t0, 20000, 60000); look(); want("no cooling", val("cool="), 0);
	for (i = 0; i < 2; i++) {
		want("temp", put("/proc/periph", "temp 1"), 0); msleep(600); get(p, b, 64); say("ST stage 1: %d\n", atoi(b)); range("hot", atoi(b), 90000, 114000); look(); range("cooling", val("cool="), 1, 3);
		want("temp", put("/proc/periph", "temp 0"), 0); msleep(600); get(p, b, 64); say("ST stage 0: %d\n", atoi(b)); range("cooler", atoi(b), 80000, 94999); look(); want("cooling ended", val("cool="), 0);
	}
}

/* detach each driver and attach it again */
static void rebind(void)
{
	static const char *d[][2] = { { "i2c/drivers/haptic_hv", "0-005a" }, { "i2c/drivers/qcom,sn-nci", "0-0028" } };
	char p[96];
	int i, n;

	for (n = 0; n < 2; n++) for (i = 0; i < 2; i++) {
		snprintf(p, 96, "/sys/bus/%s/%s", d[n][0], i ? "bind" : "unbind"); want(p, put(p, d[n][1]), 0);
	}
}

/* A slow conversion gives the right value or an error, never the value of the channel before it. */
static void adc(void)
{
	static const char *n[] = { "in_voltage_vref_input", "in_temp_quiet_input", "in_temp_skin_input", "in_temp_gpio_input" };
	static const char *speed[] = { "adc 0", "adc 9", "adc 15", "adc 100", "adc 900", "adc 0" };
	char p[80], b[64]; int i, j, r, ok[4];

	for (j = 0; j < 6; j++) {
		want("adc", put("/proc/periph", speed[j]), 0);
		for (i = 0; i < 4; i++) {
			snprintf(p, 80, "/sys/bus/iio/devices/iio:device0/%s", n[i]); r = get(p, b, 64);
			if (!j) { ok[i] = atoi(b); say("ST %s %d %s\n", n[i], r, b); range("adc read", r, 1, 64); if (i) range("adc channels differ", ok[i] != ok[i - 1], 1, 1); }
			else if (j == 4) { if (r > 0) want("adc without an answer", atoi(b), -1); msleep(1000); }
			else { range(speed[j], r, 1, 64); want(speed[j], atoi(b), ok[i]); }
		}
	}
}

int main(void)
{
	int f;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("proc", "/proc", "proc", 0, 0); mount("sysfs", "/sys", "sysfs", 0, 0);
	k = open("/dev/kmsg", O_WRONLY); if (k < 0) k = 1;
	f = open("/periph_fake.ko", O_RDONLY); want("module", syscall(__NR_finit_module, f, "", 0) < 0 ? -errno : 0, 0); close(f);
	msleep(3000);
	say("ST keys\n"); power_key(); say("ST clock\n"); rtc(); say("ST temperature\n"); hot(); say("ST voltages\n"); adc(); say("ST battery\n"); battery(); say("ST flash\n"); flash(); say("ST nfc\n"); nfc(); say("ST haptics\n"); haptics(); close(ev);
	say("ST rebind\n"); rebind(); nfc(); haptics(); look(); say("ST %s\n", st);
	say("ST END bad=%d\n", nbad); sleep(1); reboot(LINUX_REBOOT_CMD_POWER_OFF); return 0;
}
