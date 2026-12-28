/*
 * Control groups the way Android uses them, in QEMU: tasks are frozen, moved,
 * limited, pinned and killed at random while they work.
 *
 * Checked: a frozen task stands still and a thawed one goes on, a killed one
 * ends in any state, memory keeps its content, CPU quotas hold, and a pressure
 * trigger fires. Prints "CG END bad=<n>".
 */
#include "nolibc.h"
#include <linux/poll.h>

#define PG 4096UL
#define GROUPS 4
#define TASKS 12
#define PAGES 1024		/* of a task with memory */

#define PAGEOUT 21

struct sched_param {
	int prio;
};

static struct shared {
	unsigned long work[TASKS];	/* grows while the task runs */
	int errors;
} *sh;

static int kmsg, longest, freezes, kills, moves;
static unsigned long seed = 88172645463325252UL;

static unsigned int rnd(unsigned int n)
{
	seed ^= seed << 13;
	seed ^= seed >> 7;
	seed ^= seed << 17;
	return (seed >> 8) % n;
}

static void say(const char *fmt, ...)
{
	char text[200];
	va_list args;

	va_start(args, fmt);
	vsnprintf(text, sizeof(text), fmt, args);
	va_end(args);
	write(kmsg, text, strlen(text));
}

static void bad(const char *what, long a, long b)
{
	if (__sync_fetch_and_add(&sh->errors, 1) < 20)
		say("CG BAD %s %ld %ld\n", what, a, b);
}

static int put(const char *file, const char *text)
{
	int fd = open(file, O_WRONLY), err = 0;

	if (fd < 0 || write(fd, text, strlen(text)) < 0)
		err = errno;
	close(fd);
	return err;
}

/* Writes a file of group g. */
static void set(int g, const char *name, const char *text)
{
	char file[48];
	int err;

	snprintf(file, sizeof(file), "/cg/g%d/%s", g, name);
	err = put(file, text);
	if (err)
		bad(name, err, g);
}

static long get(int g, const char *name, const char *key)
{
	char file[48], text[512] = "", *p;
	int fd;

	snprintf(file, sizeof(file), "/cg/g%d/%s", g, name);
	fd = open(file, O_RDONLY);
	read(fd, text, sizeof(text) - 1);
	close(fd);
	p = strstr(text, key);
	if (!p) {
		bad(name, errno, g);
		return -1;
	}
	return atol(p + strlen(key));
}

static void move(int pid, int g)
{
	char text[16];

	snprintf(text, sizeof(text), "%d", pid);
	set(g, "cgroup.procs", text);
	moves++;
}

static void policy(int pid, int fifo)
{
	struct sched_param p = { fifo };

	/* SCHED_FIFO with SCHED_RESET_ON_FORK, or SCHED_NORMAL */
	if (syscall(__NR_sched_setscheduler, pid, fifo ? 0x40000001 : 0, &p))
		bad("policy", errno, fifo);
}

static void cpus(int pid, unsigned long mask)
{
	if (syscall(__NR_sched_setaffinity, pid, sizeof(mask), &mask))
		bad("affinity", errno, mask);
}

static void spin(void)
{
	volatile int i;

	for (i = 0; i < 100000; i++)
		;
}

static void work_memory(int id)
{
	unsigned long *p = mmap(NULL, PAGES * PG, PROT_READ | PROT_WRITE,
				MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	unsigned long round, i;

	for (round = 0; ; round++) {
		for (i = 0; i < PAGES; i++) {
			unsigned long *q = p + i * PG / sizeof(*p);

			if (round && q[i % 512] != ((unsigned long)id << 48 | (round - 1) << 16 | i))
				bad("memory", id, i);
			q[i % 512] = (unsigned long)id << 48 | round << 16 | i;
		}
		if (round % 4 == 0)
			syscall(__NR_madvise, p, PAGES * PG, PAGEOUT);
		sh->work[id]++;
		msleep(1);
	}
}

/* Two processes that wake each other. */
static void work_pipe(int id)
{
	int a[2], b[2];
	char c = 0;

	if (pipe(a) || pipe(b)) {
		bad("pipe", errno, id);
		exit(1);
	}
	if (!fork()) {
		close(a[1]);
		close(b[0]);
		while (read(a[0], &c, 1) == 1 && write(b[1], &c, 1) == 1)
			;
		exit(0);
	}
	close(a[0]);
	close(b[1]);
	while (write(a[1], &c, 1) == 1 && read(b[0], &c, 1) == 1)
		sh->work[id]++;
	exit(0);
}

static int start(int id)
{
	int pid = fork();

	if (pid) {
		/* it runs on this CPU, so not before this task sleeps */
		cpus(pid, 14);
		return pid;
	}
	switch (id % 4) {
	case 0:
		for (;;) {
			spin();
			sh->work[id]++;
		}
	case 1:
		for (;;) {
			msleep(1);
			sh->work[id]++;
		}
	case 2:
		work_memory(id);
	default:
		work_pipe(id);
	}
	exit(1);
}

/* A task without quota ends when its group has paid back its overrun, that can take seconds. */
static void end(int pid)
{
	int status, t;

	kill(pid, SIGKILL);
	for (t = 0; t < 6000 && waitpid(pid, &status, WNOHANG) <= 0; t++)
		msleep(10);
	if (t == 6000)
		bad("task does not end", pid, 0);
	if (t > longest)
		longest = t;
}

/* Out of quota, to FIFO, quota off, back, quota on, to FIFO again, exit. */
static void class_change(void)
{
	int pid = start(0);

	cpus(pid, 2);
	set(0, "cpu.max", "1000 100000");
	move(pid, 0);
	msleep(60);
	policy(pid, 1);
	msleep(5);
	set(0, "cpu.max", "max");
	policy(pid, 0);
	msleep(5);
	set(0, "cpu.max", "50000 100000");
	policy(pid, 1);
	msleep(5);
	end(pid);
	set(0, "cpu.max", "max");
}

/* A task limited to a tenth of a CPU gets that, and all of it without the limit. */
static void limit(void)
{
	int pid = start(0);
	long slow, fast;

	set(1, "cpu.max", "2000 20000");
	move(pid, 1);
	msleep(200);
	slow = get(1, "cpu.stat", "usage_usec ");
	msleep(2000);
	slow = get(1, "cpu.stat", "usage_usec ") - slow;
	set(1, "cpu.max", "max");
	fast = get(1, "cpu.stat", "usage_usec ");
	msleep(1000);
	fast = get(1, "cpu.stat", "usage_usec ") - fast;
	say("CG a tenth of a CPU: %ld ms in 2 s, no limit: %ld ms in 1 s\n", slow / 1000, fast / 1000);
	if (slow < 100000 || slow > 300000)
		bad("limit", slow, 0);
	if (fast < 500000)
		bad("no limit", fast, 0);
	end(pid);
}

static int wait_frozen(int g, int frozen)
{
	int t;

	for (t = 0; t < 3000; t++) {
		if (get(g, "cgroup.events", "frozen ") == frozen)
			return 1;
		msleep(10);
	}
	bad(frozen ? "does not freeze" : "does not thaw", g, 0);
	return 0;
}

/* Everything in one group: stands still while frozen, goes on afterwards. */
static void freeze(void)
{
	unsigned long before[TASKS];
	int pid[TASKS], i, t, round;

	for (i = 0; i < TASKS; i++) {
		pid[i] = start(i);
		move(pid[i], 0);
	}
	msleep(300);
	for (round = 0; round < 10; round++) {
		set(0, "cgroup.freeze", "1");
		wait_frozen(0, 1);
		memcpy(before, sh->work, sizeof(before));
		msleep(50);
		for (i = 0; i < TASKS; i++)
			if (sh->work[i] != before[i])
				bad("runs while frozen", i, sh->work[i] - before[i]);
		set(0, "cgroup.freeze", "0");
		wait_frozen(0, 0);
		for (i = 0; i < TASKS; i++) {
			for (t = 0; t < 30000 && sh->work[i] == before[i]; t++)
				msleep(1);
			if (t == 30000)
				bad("stands still after the thaw", i, round);
		}
	}
	/* killed while frozen, like an app from the cache */
	set(0, "cgroup.freeze", "1");
	wait_frozen(0, 1);
	for (i = 0; i < TASKS / 2; i++)
		end(pid[i]);
	set(0, "cgroup.kill", "1");
	for (; i < TASKS; i++)
		end(pid[i]);
	set(0, "cgroup.freeze", "0");
}

/* A trigger on pressure, waited for with poll() like Android's memory killer does. */
static void pressure(void)
{
	struct pollfd p = { .events = POLLPRI };
	int pid[2], r;

	p.fd = open("/proc/pressure/cpu", O_RDWR | O_NONBLOCK);
	if (p.fd < 0 || write(p.fd, "some 100000 1000000", 20) < 0) {
		bad("trigger", errno, 0);
		return;
	}
	pid[0] = start(0);
	pid[1] = start(4);
	cpus(pid[0], 2);
	cpus(pid[1], 2);
	r = poll(&p, 1, 20000);
	if (r != 1 || !(p.revents & POLLPRI))
		bad("trigger does not fire", r, p.revents);
	close(p.fd);
	end(pid[0]);
	end(pid[1]);
}

static void mix(int seconds)
{
	static const char * const quota[] = { "max", "1000 20000", "5000 20000", "3000 50000" };
	static const char * const cpu[] = { "0-3", "1-2", "2-3", "1", "3" };
	static const char * const clamp[] = { "0", "30", "80" };
	int pid[TASKS], frozen[GROUPS] = { 0 }, i, g;
	long left;

	for (i = 0; i < TASKS; i++)
		pid[i] = start(i);
	for (left = seconds * 1000; left > 0; left -= 3) {
		i = rnd(TASKS);
		g = rnd(GROUPS);
		switch (rnd(9)) {
		case 0:
			set(g, "cpu.max", quota[rnd(4)]);
			break;
		case 1:
		case 2:
			move(pid[i], g);
			break;
		case 3:
			set(g, "cpuset.cpus", cpu[rnd(5)]);
			break;
		case 4:
			/* not for long, a FIFO task keeps the kernel threads out */
			policy(pid[i], 1);
			msleep(1);
			set(g, "cpu.max", quota[rnd(4)]);
			policy(pid[i], 0);
			break;
		case 5:
		case 6:
			frozen[g] = !frozen[g];
			set(g, "cgroup.freeze", frozen[g] ? "1" : "0");
			freezes++;
			break;
		case 7:
			set(g, "cpu.uclamp.min", clamp[rnd(3)]);
			break;
		default:
			if (rnd(3))
				break;
			end(pid[i]);
			pid[i] = start(i);
			kills++;
		}
		msleep(3);
	}
	for (i = 0; i < TASKS; i++)
		end(pid[i]);
	for (g = 0; g < GROUPS; g++) {
		set(g, "cgroup.freeze", "0");
		set(g, "cpu.max", "max");
		set(g, "cpuset.cpus", "0-3");
	}
}

/* Compressed memory as swap, like on the phone. */
static void swap_on(void)
{
	static unsigned int page[1024];
	char dev[16] = "";
	int fd;

	put("/sys/block/zram0/disksize", "256M");
	fd = open("/sys/block/zram0/dev", O_RDONLY);
	read(fd, dev, sizeof(dev) - 1);
	close(fd);
	mknod("/zram0", S_IFBLK | 0600, makedev(atoi(dev), 0));
	page[256] = 1;				/* version, pages */
	page[257] = (256UL << 20) / PG - 1;
	memcpy((char *)page + PG - 10, "SWAPSPACE2", 10);
	fd = open("/zram0", O_RDWR);
	if (write(fd, page, PG) != PG)
		bad("mkswap", errno, 0);
	close(fd);
	if (syscall(__NR_swapon, "/zram0", 0))
		bad("swapon", errno, 0);
}

int main(void)
{
	int i;

	sh = mmap(NULL, PG, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	mknod("/dev/kmsg", S_IFCHR | 0600, makedev(1, 11));
	kmsg = open("/dev/kmsg", O_WRONLY);
	mkdir("/proc", 0755);
	mkdir("/sys", 0755);
	mkdir("/cg", 0755);
	mount("proc", "/proc", "proc", 0, 0);
	mount("sysfs", "/sys", "sysfs", 0, 0);
	swap_on();
	if (mount("cgroup", "/cg", "cgroup2", 0, 0))
		bad("mount", errno, 0);
	i = put("/cg/cgroup.subtree_control", "+cpu +cpuset");
	if (i)
		bad("controllers", i, 0);
	for (i = 0; i < GROUPS; i++) {
		char dir[8];

		snprintf(dir, sizeof(dir), "/cg/g%d", i);
		mkdir(dir, 0755);
	}
	/* this task has to run while the others spin with FIFO */
	policy(0, 2);
	cpus(0, 1);

	for (i = 0; i < 20; i++)
		class_change();
	say("CG class changes done\n");
	limit();
	freeze();
	say("CG freezing done\n");
	pressure();
	say("CG pressure done\n");
	mix(SECS);
	say("CG mix: %d moves, %d freezes, %d kills, longest wait for an end %d ms\n",
	       moves, freezes, kills, longest * 10);
	say("CG END bad=%d\n", sh->errors);
	msleep(300);
	reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return 0;
}
