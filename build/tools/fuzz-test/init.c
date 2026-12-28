#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/reboot.h>
#include <net/if.h>
#include <sys/sysmacros.h>
#include <dirent.h>

static void wr(const char *p, const char *v)
{
	int fd = open(p, O_WRONLY);

	if (fd >= 0) {
		if (write(fd, v, strlen(v)) < 0)
			perror(p);
		close(fd);
	}
}

/* No devtmpfs in this kernel: make the nodes that ueventd would make */
static void nodes(const char *dir, mode_t type)
{
	char path[512], buf[1024], *p, *q;
	struct dirent *e;
	DIR *d = opendir(dir);
	unsigned int ma, mi;
	int fd, n;

	while (d && (e = readdir(d))) {
		if (sscanf(e->d_name, "%u:%u", &ma, &mi) != 2)
			continue;
		snprintf(path, sizeof(path), "%s/%s/uevent", dir, e->d_name);
		fd = open(path, O_RDONLY);
		n = read(fd, buf, sizeof(buf) - 1);
		close(fd);
		buf[n > 0 ? n : 0] = 0;
		p = strstr(buf, "DEVNAME=");
		if (!p)
			continue;
		p += 8;
		p[strcspn(p, "\n")] = 0;
		snprintf(path, sizeof(path), "/dev/%s", p);
		for (q = path + 5; (q = strchr(q, '/')); q++) {
			*q = 0; mkdir(path, 0755); *q = '/';
		}
		mknod(path, type | 0666, makedev(ma, mi));
	}
}

/* The programs work in /tmp: on the disk, if there is one */
static void mount_disk(void)
{
	int i;

	for (i = 0; i < 50 && access("/sys/block/nvme0n1", F_OK); i++)
		usleep(100000);
	nodes("/sys/dev/block", S_IFBLK);
	if (mount("/dev/nvme0n1", "/tmp", "f2fs", 0, 0) && mount("/dev/nvme0n1", "/tmp", "ext4", 0, 0))
		perror("disk");
	chmod("/tmp", 0777);
}

int main(void)
{
	char *argv[32], line[2048], *p;
	struct ifreq ifr = { .ifr_name = "lo", .ifr_flags = IFF_UP };
	int fd, n = 0, st;
	pid_t pid;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/tmp", 0777);
	mount("proc", "/proc", "proc", 0, 0);
	mount("sysfs", "/sys", "sysfs", 0, 0);
	nodes("/sys/dev/char", S_IFCHR);
	nodes("/sys/dev/block", S_IFBLK);
	mkdir("/dev/pts", 0755); mkdir("/dev/shm", 0777);
	mount("devpts", "/dev/pts", "devpts", 0, 0);
	mount("tmp", "/tmp", "tmpfs", 0, 0);
	if (getenv("disk"))
		mount_disk();
	mount("debugfs", "/sys/kernel/debug", "debugfs", 0, 0);
	mount("tracefs", "/sys/kernel/tracing", "tracefs", 0, 0);
	mount("cgroup", "/sys/fs/cgroup", "cgroup2", 0, 0);
	wr("/proc/sys/kernel/printk_ratelimit", "0");
	wr("/proc/sys/vm/panic_on_oom", "0");
	fd = socket(AF_INET, SOCK_DGRAM, 0);
	ioctl(fd, SIOCSIFFLAGS, &ifr);
	close(fd);
	setenv("PATH", "/", 1); setenv("HOME", "/tmp", 1); setenv("TMPDIR", "/tmp", 1); setenv("GOGC", "50", 1);
	if (chdir("/tmp"))
		perror("/tmp");
	/* One argument per line */
	fd = open("/args", O_RDONLY);
	n = read(fd, line, sizeof(line) - 1);
	line[n > 0 ? n : 0] = 0;
	n = 0;
	for (p = strtok(line, "\n"); p && n < 31; p = strtok(0, "\n"))
		argv[n++] = p;
	argv[n] = 0;
	pid = fork();
	if (!pid) {
		execv(argv[0], argv);
		perror("exec");
		_exit(1);
	}
	while (waitpid(pid, &st, 0) != pid)
		;
	printf("FZ END status=%x\n", st);
	reboot(RB_POWER_OFF);
	return 0;
}
