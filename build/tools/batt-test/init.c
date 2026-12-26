/* Check for QEMU: the Xiaomi battery and fast charge driver (qcom_battmgr) with the fake charger firmware in mod/.
 * Prints "ST BAD ..." for each wrong result and "ST END bad=<n>". */
#include "nolibc.h"
#define C "/sys/class/qcom-battery/"
#define P "/sys/module/qcom_battmgr/parameters/"
#define BAT "/sys/class/power_supply/battery/"

static int k, nbad;
static char st[600];
static void say(const char *f, ...) { char b[700]; va_list a; int n; va_start(a, f); n = vsnprintf(b, sizeof(b), f, a); va_end(a); write(k, b, n); }
static int get(const char *p, char *b, int n) { int f = open(p, O_RDONLY), r; memset(b, 0, n); if (f < 0) return -errno; r = read(f, b, n - 1); if (r < 0) r = -errno; close(f); return r; }
static int put(const char *p, const char *v) { int f = open(p, O_WRONLY), r; if (f < 0) return -errno; r = write(f, v, strlen(v)) < 0 ? -errno : 0; close(f); return r; }
static int num(const char *p) { char b[64]; int r = get(p, b, 64); return r < 0 ? r : atoi(b); }
static void why(void) { char b[200]; get("/proc/battfw", st, sizeof(st)); get(C "redwood_fastchg", b, 200); say("ST   %sST   %s", st, b); }
static void want(const char *w, int is, int should) { if (is != should) { nbad++; say("ST BAD %s is %d, should be %d\n", w, is, should); why(); } }
static void text(const char *w, const char *p, const char *should) { char b[200]; get(p, b, 200); if (strcmp(b, should)) { nbad++; say("ST BAD %s is \"%s\", should be \"%s\"\n", w, b, should); } }

static void fw(const char *f, int v) { char b[40]; snprintf(b, 40, "%s %d", f, v); want(f, put("/proc/battfw", b), 0); }
static int val(const char *n) { char b[24], *p; get("/proc/battfw", st, sizeof(st)); snprintf(b, 24, "%s=", n); p = st; while ((p = strstr(p, b)) && p != st && p[-1] != ' ') p++; return p ? atoi(p + strlen(b)) : -9999; }
/* wait up to @ms for a value of the firmware */
static void until(const char *w, const char *n, int should, int ms) { while (val(n) != should && ms > 0) { msleep(20); ms -= 20; } want(w, val(n), should); }
static int tripped(void) { char b[200]; get(C "redwood_fastchg", b, 200); return !!strstr(b, "tripped=1"); }
static int active(void) { char b[200]; get(C "redwood_fastchg", b, 200); return !!strstr(b, " active=1"); }
/* lines of the kernel log with this text */
static int log_count(const char *t)
{
	static char b[1 << 20];
	int n = syscall(__NR_syslog, 3, b, sizeof(b) - 1), c = 0;
	char *p = b;

	b[n > 0 ? n : 0] = 0;
	while ((p = strstr(p, t))) { c++; p++; }
	return c;
}

/* 1 = the driver keeps the system from suspending */
static int awake(void)
{
	char p[80], b[64];
	int i;

	for (i = 0; i < 64; i++) {
		snprintf(p, 80, "/sys/class/wakeup/wakeup%d/name", i);
		if (get(p, b, 64) > 0 && !strncmp(b, "pmic_glink.power-supply", 23)) { snprintf(p, 80, "/sys/class/wakeup/wakeup%d/active_time_ms", i); return num(p) > 0; }
	}
	return -1;
}
static int load(const char *p, const char *arg) { int f = open(p, O_RDONLY | O_CLOEXEC), r = syscall(__NR_finit_module, f, arg, 0); close(f); return r < 0 ? -errno : 0; }

static void plug(void) { fw("online", 1); msleep(50); want("fast charge", put(C "pd_verifed", "1"), 0); want("on", val("pd"), 1); want("supervised", active(), 1); msleep(5); want("awake", awake(), 1); }
static void unplug(void) { fw("tbat", 250); fw("tconn", 300); fw("vbus", 0); fw("ibus", 0); fw("stubborn", 0); fw("online", 0); msleep(1500); want("trip ends with the plug", tripped(), 0); want("not active", active(), 0); want("input free", val("suspend"), 0); want("off", val("pd"), 0); want("may sleep", awake(), 0); }

static void files(void)
{
	char b[200];

	want("capacity", num(BAT "capacity"), 50); want("temp", num(BAT "temp"), 250);
	text("model", BAT "model_name", "BM5J\n");
	fw("rm", 5000000); want("capacity, gauge full, firmware not", num(BAT "capacity"), 99); fw("soc", 10000); want("capacity full", num(BAT "capacity"), 100);
	fw("rm", 0); want("gauge empty, firmware not", num(BAT "capacity"), 1); fw("soc", 0); want("capacity empty", num(BAT "capacity"), 0); fw("soc", 5000); fw("rm", 2425000);

	want("auth is off", put(C "authentic", "1"), -EPERM); want("fast charge is off", put(C "pd_verifed", "1"), -EPERM); want("digest is off", put(C "verify_digest", "00"), -EPERM);
	want("input off is allowed", put(C "input_suspend", "1"), 0); want("input on is not", put(C "input_suspend", "0"), -EPERM); want("suspended", val("suspend"), 1);
	want("auth on", put(P "xm_auth_enable", "1"), 0); want("input on", put(C "input_suspend", "0"), 0); want("not suspended", val("suspend"), 0);
	want("still no fast charge", put(C "pd_verifed", "1"), -EPERM); want("still no vdm verified", put(C "request_vdm_cmd", "6,01000000"), -EPERM);

	want("digest", put(C "verify_digest", "00112233445566778899aAbBcCdDeEfF0123456789abcdef0123456789abcdef"), 0);
	text("digest", C "verify_digest", "00112233445566778899aabbccddeeff0123456789abcdef0123456789abcdef");
	want("vdm", put(C "request_vdm_cmd", "5,0011223344556677"), 0); get("/proc/battfw", b, 200); want("vdm words", !!strstr(b, "words=0011223344556677"), 1);
	want("vdm without data", put(C "request_vdm_cmd", "5"), -EINVAL); want("vdm unknown", put(C "request_vdm_cmd", "99,00"), -EINVAL);
	want("real type", get(C "real_type", b, 200) > 0, 1); text("no charger", C "power_max", "0");
}

static void setup(void)
{
	want("auth on", put(P "xm_auth_enable", "1"), 0); want("poll", put(P "xm_poll_ms", "500"), 0); want("fast on", put(P "xm_fastchg_enable", "1"), 0);
}

static void heat(void)
{
	int n, i;

	want("no charger, no fast charge", put(C "pd_verifed", "1"), -ENODEV);

	say("ST heat\n"); plug(); msleep(1500); want("stays on", val("pd"), 1);
	fw("tbat", 420); until("off at 42 C", "pd", 0, 1500); want("input stays", val("suspend"), 0);
	fw("tbat", 395); msleep(1500); want("still off at 39.5 C", val("pd"), 0); fw("tbat", 390); until("on at 39 C", "pd", 1, 1500);
	fw("tbat", 455); until("input off at 45 C", "suspend", 1, 1500); want("and pd", val("pd"), 0); msleep(50); want("awake in the pause", awake(), 1);
	fw("tbat", 380); until("on again", "pd", 1, 1500); want("input on again", val("suspend"), 0);
	fw("tconn", 500); until("connector 50 C", "pd", 0, 1500); fw("tconn", 460); until("connector cool", "pd", 1, 1500);

	say("ST cold\n"); fw("tbat", -5); until("off below 0 C", "pd", 0, 1500); fw("tbat", 10); msleep(1200); want("off at 1 C", val("pd"), 0); fw("tbat", 20); until("on at 2 C", "pd", 1, 1500);
	unplug();

	say("ST other charger in a heat pause\n"); plug(); fw("tbat", 455); until("hot", "suspend", 1, 1500);
	fw("online", 0); msleep(300); fw("online", 1); msleep(700); want("hot: input stays off", val("suspend"), 1);
	want("batterysecret withdraws", put(C "pd_verifed", "0"), 0); n = log_count("back in range"); fw("tbat", 300); until("input free", "suspend", 0, 1500);
	msleep(3000); want("not verified, no fast charge", val("pd"), 0); want("normal charging: may sleep", awake(), 0); i = log_count("back in range") - n; if (i > 1) { nbad++; say("ST BAD %d times \"back in range\" in the log\n", i); }
	unplug();

	say("ST quick swap\n"); plug(); msleep(700); put(P "xm_poll_ms", "5000"); msleep(1000); n = val("pd1");
	fw("online", 0); msleep(300); fw("online", 1); msleep(5500); want("new charger is not verified", active(), 0);
	put(P "xm_poll_ms", "500"); fw("tbat", 430); msleep(6000); fw("tbat", 300); msleep(1500); want("no fast charge for the new one", val("pd1"), n);
	put(C "pd_verifed", "0"); unplug();

}

static void limits(void)
{
	say("ST limits\n");
	plug(); fw("vbus", 12100); until("vbus", "pd", 0, 1500); fw("vbus", 0); msleep(1500); want("stays off", val("pd"), 0); unplug();
	plug(); fw("ibus", 6300); until("ibus", "pd", 0, 1500); unplug();
	plug(); fw("vbus", 11900); fw("ibus", 6100); until("power", "pd", 0, 1500); unplug();
	put(P "xm_fastchg_max_s", "2"); plug(); msleep(1000); want("in time", val("pd"), 1); until("time is over", "pd", 0, 2500); unplug(); put(P "xm_fastchg_max_s", "600");
	fw("stubborn", 1); plug(); fw("tbat", 425); until("off", "pd", 0, 1500); msleep(4000); want("waits", val("suspend"), 0); until("power still flows: input off", "suspend", 1, 4000); unplug();
	plug(); put(P "xm_fastchg_enable", "0"); until("switched off", "pd", 0, 1500); unplug(); put(P "xm_fastchg_enable", "1");

}

static void trouble(void)
{
	say("ST switched off while the input is suspended\n"); plug(); fw("tbat", 455); until("hot", "suspend", 1, 1500);
	put(P "xm_fastchg_enable", "0"); fw("tbat", 300); until("charges at normal speed once cool", "suspend", 0, 2500); want("no fast charge", val("pd"), 0); put(P "xm_fastchg_enable", "1"); unplug();
	say("ST hot, then cold\n"); plug(); fw("tbat", 455); until("hot", "suspend", 1, 1500);
	fw("tbat", 10); until("charges at normal speed at 1 C", "suspend", 0, 2500); want("no fast charge", val("pd"), 0); unplug();

	say("ST lost answers\n"); fw("online", 1); fw("lose", 59); want("start not answered", put(C "pd_verifed", "1"), -ETIMEDOUT); want("so it is stopped", val("pd"), 0);
	fw("lose", 0); until("started again", "pd", 1, 6000); want("supervised", active(), 1); fw("err", 1); put(C "pd_verifed", "0"); fw("err", 0); msleep(1500); want("a failed stop leaves no fast charge without the monitor", val("pd") && !active(), 0);
	want("stop", put(C "pd_verifed", "0"), 0); unplug();
	say("ST firmware trouble\n"); plug(); fw("mute", 1); msleep(5000); want("tripped", tripped(), 1); fw("mute", 0); until("fast charge again", "pd", 1, 8000); want("input", val("suspend"), 0);
	fw("err", 1); msleep(2000); want("tripped", tripped(), 1); fw("err", 0); until("fast charge after errors", "pd", 1, 3000); want("input", val("suspend"), 0);
	fw("mute", 1); msleep(5000); put(P "xm_fastchg_enable", "0"); fw("mute", 0); until("no fast charge without the monitor", "pd", 0, 5000); until("input back", "suspend", 0, 3000);
	put(P "xm_fastchg_enable", "1"); until("switched on again", "pd", 1, 2000); fw("mute", 1); msleep(5000); fw("tbat", 440); fw("mute", 0); until("hot: the stop is sent again", "pd", 0, 5000); until("and the input goes off", "suspend", 1, 1000); fw("tbat", 250); until("cool", "pd", 1, 3000); want("input", val("suspend"), 0);
	fw("restart", 1500); until("fast charge after a restart", "pd", 1, 5000); want("notifications", val("notif"), 1); want("input", val("suspend"), 0);
	fw("delay", 1050); msleep(4000); fw("delay", 0); until("fast charge after late answers", "pd", 1, 9000); want("input", val("suspend"), 0); msleep(1500); want("temp", num(BAT "temp"), 250); unplug();
}

static void thermal(void)
{
	char p[80], b[32];
	int i;

	for (i = 0; i < 20; i++) { snprintf(p, 80, "/sys/class/thermal/cooling_device%d/type", i); if (get(p, b, 32) > 0 && !strcmp(b, "battery\n")) break; }
	snprintf(p, 80, "/sys/class/thermal/cooling_device%d/cur_state", i);
	want("cooling level", put(p, "5"), 0); want("level", val("level"), 5); fw("restart", 200); until("level after a restart", "level", 5, 2000); want("back", put(p, "0"), 0); want("level", val("level"), 0);
}

static void many(void)
{
	static const char * const f[] = { BAT "capacity", BAT "temp", BAT "uevent", C "connector_temp", C "pd_verifed", C "redwood_fastchg", "/sys/class/power_supply/usb/uevent", C "verify_digest" };
	int i, p, s, q[4];

	plug();
	for (p = 0; p < 4; p++) if (!(q[p] = fork())) { for (i = 0; i < 400; i++) { char b[2000]; get(f[(i + p) % 8], b, 2000); if (i % 8 == p) put("/proc/battfw", p ? "notify 0x32" : "notify 0x30"); } _exit(0); }
	for (p = 0; p < 4; p++) waitpid(q[p], &s, 0);
	want("one request at a time", val("overlap") <= 12, 1);	/* late answers above */
	want("on", val("pd"), 1);
	/* unload during a session and while others read */
	if (!(p = fork())) { for (i = 0; i < 300; i++) { char b[2000]; get(f[i % 8], b, 2000); put("/proc/battfw", "notify 0x32"); } _exit(0); }
	msleep(100); s = syscall(__NR_delete_module, "qcom_battmgr", 0); want("unload", s < 0 ? -errno : 0, 0); want("fast charge ends with the driver", val("pd"), 0); waitpid(p, &s, 0);
	want("load again", load("/qcom_battmgr.ko", "xm_legacy_battery_name=1 xm_legacy_usb_name=1"), 0); msleep(300); want("temp", num(BAT "temp"), 250);
}

int main(void)
{
	int part = atoi(getenv("part") ?: "0");

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0); k = open("/dev/console", O_WRONLY);
	want("part", part >= 1 && part <= 3, 1);
	want("fake", load("/batt_fake.ko", ""), 0); want("driver", load("/qcom_battmgr.ko", "xm_legacy_battery_name=1 xm_legacy_usb_name=1"), 0); msleep(300);
	want("notifications", val("notif"), 1);
	if (part == 1) { files(); thermal(); }
	setup();
	if (part == 1) { limits(); many(); }
	if (part == 2) heat();
	if (part == 3) trouble();
	say("ST END bad=%d\n", nbad); msleep(300); reboot(RB_POWER_OFF);
	return 0;
}
