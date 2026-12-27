// SPDX-License-Identifier: GPL-2.0
/*
 * The two iptables extensions that only Android uses: quota2 (data limits and alerts) and IDLETIMER with its messages
 * (which app wakes the radio, when it goes idle), plus the per-app counters in /proc/uid_*. IPv4 and IPv6 rules share
 * one counter and one timer by name and are replaced at the same time. Prints "ST END bad=<n>".
 */
#include "nolibc.h"
#define _LINUX_IF_H	/* it wants the headers of a C library */
#define IFNAMSIZ 16
#include <linux/in.h>
#include <linux/in6.h>
#include <linux/netlink.h>
#include <linux/netfilter_ipv4/ip_tables.h>
#include <linux/netfilter_ipv6/ip6_tables.h>
#include <linux/netfilter/xt_IDLETIMER.h>

struct quota2 { char name[15]; __u8 flags; __aligned_u64 quota; __u64 master; };	/* struct xt_quota_mtinfo2 */
enum { SOCK_DGRAM = 2, SOCK_RAW, AF_INET = 2, AF_INET6 = 10, AF_NETLINK = 16 };
enum { INVERT = 1, GROW = 2, PACKET = 4 };
struct sockaddr_nl_ { unsigned short f, pad; unsigned int pid, groups; };
struct ifreq_ { char name[16]; short flags; char pad[22]; };

static int log = 1;
static volatile long *n;	/* shared: failures, replaced tables */
static void say(const char *f, ...)
{
	char b[300]; va_list a; int l;

	va_start(a, f); l = vsnprintf(b, sizeof b, f, a); va_end(a); write(log, b, l);
}
#define FAIL(...) do { if (__sync_fetch_and_add(&n[0], 1) < 20) say(__VA_ARGS__); } while (0)
static int setuid(int u) { return syscall(__NR_setuid, u); }
static int sock(int d, int t, int p) { return syscall(__NR_socket, d, t, p); }

/* the raw table: nothing before routing; what goes out passes quota2 and IDLETIMER if there is a name */
#define TABLE(fn, FAM, repl, entry, INET, PROTO)								\
static int fn(int s, const char *name, unsigned long long quota, int flags, int timeout)			\
{														\
	static union { struct repl r; char raw[4096]; } u; static struct xt_counters c[16];			\
	char *p = (char *)u.r.entries, *start = p; struct xt_entry_match *m; struct xt_entry_target *t; int k = 0;	\
														\
	memset(&u, 0, sizeof u); strcpy(u.r.name, "raw"); u.r.valid_hooks = 1 << NF_INET_PRE_ROUTING | 1 << NF_INET_LOCAL_OUT;	\
	for (int i = 0; i < 4; i++) {										\
		struct entry *e = (void *)p; int off = sizeof(*e);						\
														\
		if (i == 1) {											\
			u.r.hook_entry[NF_INET_LOCAL_OUT] = p - start;						\
			if (!name) continue;									\
			m = (void *)(p + off); m->u.user.match_size = sizeof(*m) + sizeof(struct quota2);		\
			strcpy(m->u.user.name, "quota2"); m->u.user.revision = 3;					\
			struct quota2 *q = (void *)m->data; strlcpy(q->name, name, 15); q->quota = quota; q->flags = flags;	\
			off += m->u.user.match_size; e->target_offset = off; t = (void *)(p + off);			\
			t->u.user.target_size = XT_ALIGN(sizeof(*t) + sizeof(struct idletimer_tg_info_v1));		\
			strcpy(t->u.user.name, "IDLETIMER"); t->u.user.revision = 1;				\
			struct idletimer_tg_info_v1 *d = (void *)t->data; d->timeout = timeout; strcpy(d->label, name); d->send_nl_msg = 1;	\
		} else {											\
			e->target_offset = off; t = (void *)(p + off);						\
			if (i == 2) u.r.underflow[NF_INET_LOCAL_OUT] = p - start;				\
			if (i == 3) { t->u.user.target_size = XT_ALIGN(sizeof(struct xt_error_target)); strcpy(t->u.user.name, "ERROR"); strcpy((char *)t->data, "ERROR"); }	\
			else { t->u.user.target_size = XT_ALIGN(sizeof(struct xt_standard_target)); *(int *)t->data = -NF_ACCEPT - 1; }	\
		}												\
		off += t->u.user.target_size; e->next_offset = off; p += off; k++;				\
	}													\
	u.r.num_entries = k; u.r.size = p - start; u.r.num_counters = n[FAM]; u.r.counters = c;			\
	if (syscall(__NR_setsockopt, s, PROTO, IPT_SO_SET_REPLACE, &u, (long)(sizeof(u.r) + u.r.size))) return -errno;	\
	n[FAM] = k; return 0;											\
}
TABLE(table4, 4, ipt_replace, ipt_entry, AF_INET, IPPROTO_IP)
TABLE(table6, 6, ip6t_replace, ip6t_entry, AF_INET6, IPPROTO_IPV6)

static long counter(const char *name) { char b[64]; int f, l; sprintf(b, "/proc/net/xt_quota/%s", name); if ((f = open(b, O_RDONLY)) < 0) return -errno; l = read(f, b, 40); close(f); b[l > 0 ? l : 0] = 0; return atol(b); }
static void send4(int s, int len, int num)
{
	static char b[2000]; struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = 0x0900, .sin_addr.s_addr = 0x0100007f };

	while (num--) if (syscall(__NR_sendto, s, b, len, 0, &a, sizeof a) != len) { FAIL("ST BAD send %d\n", errno); break; }
}
static void want(const char *w, long got, long should) { if (got != should) FAIL("ST BAD %s: %ld, should be %ld\n", w, got, should); else say("ST ok %s\n", w); }

/* the next message of the timer, as "state uid" */
static const char *event(int s, int ms)
{
	static char b[2048], r[80]; struct pollfd p = { .fd = s, .events = POLLIN }; long l;

	while (poll(&p, 1, ms) > 0) {
		const char *st = 0, *uid = 0, *ifc = 0;

		if ((l = read(s, b, sizeof(b) - 1)) <= 0) return "read";
		b[l] = 0;
		for (char *x = b; x < b + l; x += strlen(x) + 1) { if (!strncmp(x, "STATE=", 6)) st = x + 6; if (!strncmp(x, "UID=", 4)) uid = x + 4; if (!strncmp(x, "INTERFACE=", 10)) ifc = x + 10; }
		if (st && uid && ifc) { sprintf(r, "%s %s %s", ifc, st, uid); return r; }
	}
	return "none";
}
static void wants(const char *w, const char *got, const char *should) { if (strcmp(got, should)) FAIL("ST BAD %s: '%s', should be '%s'\n", w, got, should); else say("ST ok %s\n", w); }
static int stat_of(int uid, long *v, int num, const char *file)
{
	static char b[65536]; int f = open(file, O_RDONLY), l = 0, r; char *p, w[20];

	while ((r = read(f, b + l, sizeof(b) - 1 - l)) > 0) l += r;
	close(f); b[l] = 0; sprintf(w, "\n%d", uid); l = strlen(w);
	for (p = b; (p = strstr(p, w)); p++) if (p[l] == ' ' || p[l] == ':') break;
	if (!p) return 0;
	for (p += l + (p[l] == ':'); num--; ) { p++; *v++ = atol(p); while (*p > ' ') p++; }
	return 1;
}
int main(void)
{
	int s4, s6, u, nl, ue, on = 1, st, p[6], f; struct ifreq_ i = { "lo", 1 }; static char b[8192]; long v[10] = {0}, w[10] = {0}, l;
	struct sockaddr_nl_ a = { AF_NETLINK, 0, 0, 1 };

	umask(0); mkdir("/proc", 0755); mkdir("/sys", 0755); mount("p", "/proc", "proc", 0, 0); mount("s", "/sys", "sysfs", 0, 0);
	mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11)); log = open("/dev/kmsg", O_WRONLY);
	mknod("/dev/zero", S_IFCHR | 0666, makedev(1, 5)); mknod("/dev/null", S_IFCHR | 0666, makedev(1, 3));
	n = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	s4 = sock(AF_INET, SOCK_RAW, 255); s6 = sock(AF_INET6, SOCK_RAW, 255); u = sock(AF_INET, SOCK_DGRAM, 0); ioctl(u, 0x8914, &i);
	nl = sock(AF_NETLINK, SOCK_RAW, 5); ue = sock(AF_NETLINK, SOCK_RAW, NETLINK_KOBJECT_UEVENT);
	if (syscall(__NR_bind, nl, &a, sizeof a) || syscall(__NR_bind, ue, &a, sizeof a)) FAIL("ST BAD bind %d\n", errno);
	{ struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = 0x0900 }; f = sock(AF_INET, SOCK_DGRAM, 0); syscall(__NR_bind, f, &to, sizeof to); }	/* or ICMP answers */
	n[4] = n[6] = 3;	/* entries of the empty table */

	/* counting up, then down over the limit */
	want("rule", table4(s4, "up", 100, GROW, 1), 0); send4(u, 72, 50); want("bytes", counter("up"), 100 + 50 * 100);
	want("packets", table4(s4, "pk", 0, GROW | PACKET, 1), 0); send4(u, 72, 50); want("packets counted", counter("pk"), 50); want("old one gone", counter("up"), -ENOENT);
	table4(s4, "alert", 1000, 0, 1); send4(u, 72, 9); want("below the limit", counter("alert"), 100);
	{ struct pollfd pf = { .fd = nl, .events = POLLIN }; want("no alert yet", poll(&pf, 1, 100), 0); send4(u, 72, 3); want("alert", poll(&pf, 1, 1000), 1);
	  l = read(nl, b, sizeof b); want("one alert", poll(&pf, 1, 100), 0); f = 0; for (int k = 0; k + 5 < l; k++) f |= !memcmp(b + k, "alert", 5); want("alert has the name", f, 1); }
	want("at zero", counter("alert"), 0); table4(s4, 0, 0, 0, 0); want("counter gone", counter("alert"), -ENOENT);
	while (strcmp(event(ue, 100), "none")) ;

	/* idle after a second, awake again by an app */
	table4(s4, "wlan0", 0, GROW, 1); wants("idle", event(ue, 3000), "wlan0 inactive ");
	if (!(p[0] = fork())) { setuid(10123); u = sock(AF_INET, SOCK_DGRAM, 0); send4(u, 72, 1); _exit(0); }
	waitpid(p[0], &st, 0); wants("awake", event(ue, 500), "wlan0 active 10123");
	for (int k = 0; k < 15; k++) { usleep(100000); send4(u, 72, 1); }
	{ const char *e = event(ue, 100); if (!strcmp(e, "wlan0 active 10123")) e = event(ue, 100); wants("stays awake", e, "none"); }
	wants("idle again", event(ue, 3000), "wlan0 inactive "); table4(s4, 0, 0, 0, 0);

	/* IPv4 and IPv6 rules with the same names come and go, with traffic and readers */
	for (int k = 0; k < 5; k++) if (!(p[k] = fork())) {
		const char *name[] = { "shared", "other" };
		for (int j = 0; !n[1]; j++) {
			int r = 0;
			if (k < 2) { r = k ? table6(s6, name[j / 2 & 1], 5, GROW, 1) : table4(s4, name[j / 2 & 1], 5, GROW, 1); if (!r) r = k ? table6(s6, 0, 0, 0, 0) : table4(s4, 0, 0, 0, 0); n[2]++; }
			else if (k == 2) { counter(name[j & 1]); f = open(j & 1 ? "/sys/class/xt_idletimer/timers/shared" : "/sys/class/xt_idletimer/timers/other", O_RDONLY); if (f >= 0) { read(f, b, 50); close(f); } }
			else send4(u, 72, 1);
			if (r) FAIL("ST BAD IPv%d rule: %d\n", k ? 6 : 4, r);
		}
		_exit(0);
	}
	sleep(SECS); n[1] = 1; for (int k = 0; k < 5; k++) waitpid(p[k], &st, 0);
	say("ST rules replaced %ld times\n", n[2]);

	/* what an app has read and written stays after its processes are gone, also while others read the numbers */
	f = open("/proc/uid_procstat/set", O_WRONLY); write(f, "10200 0", 7); close(f);
	if (!stat_of(10200, v, 10, "/proc/uid_io/stats")) FAIL("ST BAD no entry in uid_io\n");
	for (int k = 0; k < 4; k++) if (!(p[k] = fork())) {
		if (k == 3) { while (n[1] < 4) { stat_of(1, w, 1, "/proc/uid_io/stats"); stat_of(1, w, 1, "/proc/uid_cputime/show_uid_stat"); } _exit(0); }
		for (int j = 0; j < 50; j++) { int c = fork(); if (!c) { setuid(10200); int z = open("/dev/zero", O_RDONLY), o = open("/dev/null", O_WRONLY); read(z, b, 1000); write(o, b, 700); _exit(0); } waitpid(c, &st, 0); }
		__sync_fetch_and_add(&n[1], 1); _exit(0);
	}
	for (int k = 0; k < 4; k++) waitpid(p[k], &st, 0);
	usleep(300000); stat_of(10200, w, 10, "/proc/uid_io/stats");
	/* a process that is read just as it exits counts twice, so a little more is normal */
	for (int k = 0; k < 2; k++) { long d = w[k] - v[k], e = 150 * (k ? 700 : 1000); if (d < e || d > e + e / 8) FAIL("ST BAD app has %s %ld, should be %ld\n", k ? "written" : "read", d, e); }
	f = open("/proc/uid_cputime/remove_uid_range", O_WRONLY); write(f, "10200-10200", 11); close(f); want("app removed", stat_of(10200, w, 10, "/proc/uid_io/stats"), 0);

	say("ST END bad=%ld\n", n[0]); usleep(300000); reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return on - 1;
}
