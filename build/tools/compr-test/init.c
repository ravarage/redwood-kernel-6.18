/* Check for QEMU: draining a compressed stream (sound/core/compress_offload.c) with the fake device in mod/.
 * at_once: the driver reports the end of the drain before its trigger returns; the caller must not sleep for good.
 * failed:  a partial drain that fails must not make the next full drain end in the running state.
 * Prints "ST FIX <name> <0|1>" and "ST END bad=<n> fixes=<n>/2". */
#include "nolibc.h"
#include <sound/compress_offload.h>
#define MODE "/sys/module/compr_fake/parameters/mode"
static int k, fd, nbad;
static void say(const char *f, ...) { char b[300]; va_list a; int n; va_start(a, f); n = vsnprintf(b, sizeof(b), f, a); va_end(a); write(k, b, n); }
static void put(const char *p, const char *v) { int f = open(p, O_WRONLY); if (f < 0 || write(f, v, strlen(v)) < 0) { nbad++; say("ST BAD write %s\n", p); } close(f); }
static int ctl(unsigned long c, void *a) { return ioctl(fd, c, a) < 0 ? -errno : 0; }
static int want(const char *w, int is, int should) { if (is != should) { nbad++; say("ST BAD %s is %d, should be %d\n", w, is, should); } return is == should; }

static void setup(void)
{
	struct snd_compr_params p = { .buffer = { 4096, 4 } };
	char b[4096] = "";

	p.codec.id = SND_AUDIOCODEC_MP3; p.codec.ch_in = p.codec.ch_out = 2;
	fd = open("/dev/compr", O_WRONLY); want("open", fd >= 0, 1);
	want("params", ctl(SNDRV_COMPRESS_SET_PARAMS, &p), 0); want("write", write(fd, b, 4096), 4096);
	want("start", ctl(SNDRV_COMPRESS_START, 0), 0);
}

static void next(void)
{
	struct snd_compr_metadata m = { .key = SNDRV_COMPRESS_ENCODER_PADDING };

	want("metadata", ctl(SNDRV_COMPRESS_SET_METADATA, &m), 0); want("next track", ctl(SNDRV_COMPRESS_NEXT_TRACK, 0), 0);
}

/* returns 1000 if the drain does not end within 3 s */
static int drain(unsigned long c)
{
	int st = 0, i, p = fork();

	if (!p) _exit(-ctl(c, 0));
	for (i = 0; i < 300; i++) { if (waitpid(p, &st, WNOHANG) == p) return -(st >> 8 & 255); msleep(10); }
	kill(p, SIGKILL); waitpid(p, &st, 0); return 1000;
}

int main(void)
{
	char d[32] = "", *c;
	int f, once, failed;

	mkdir("/proc", 0755); mkdir("/sys", 0755); mount("proc", "/proc", "proc", 0, 0); mount("sysfs", "/sys", "sysfs", 0, 0);
	k = open("/dev/kmsg", O_WRONLY); if (k < 0) k = 1;
	f = open("/compr_fake.ko", O_RDONLY); want("module", syscall(__NR_finit_module, f, "", 0), 0); close(f);
	f = open("/sys/class/sound/comprC0D0/dev", O_RDONLY); want("device", read(f, d, 31) > 0, 1); close(f);	/* no devtmpfs */
	c = strchr(d, ':'); mknod("/dev/compr", S_IFCHR | 0600, makedev(atoi(d), c ? atoi(c + 1) : 0));

	setup(); want("drain", drain(SNDRV_COMPRESS_DRAIN), 0); want("pause after drain", ctl(SNDRV_COMPRESS_PAUSE, 0), -EPERM); close(fd);
	setup(); next(); want("partial drain", drain(SNDRV_COMPRESS_PARTIAL_DRAIN), 0);
	want("pause after partial drain", ctl(SNDRV_COMPRESS_PAUSE, 0), 0); want("resume", ctl(SNDRV_COMPRESS_RESUME, 0), 0); close(fd);

	put(MODE, "1");
	setup(); once = drain(SNDRV_COMPRESS_DRAIN) == 0 && ctl(SNDRV_COMPRESS_PAUSE, 0) == -EPERM; close(fd);
	setup(); next(); once &= drain(SNDRV_COMPRESS_PARTIAL_DRAIN) == 0 && ctl(SNDRV_COMPRESS_PAUSE, 0) == 0; close(fd);

	put(MODE, "2");
	setup(); next(); want("failing drain", drain(SNDRV_COMPRESS_PARTIAL_DRAIN), -EIO);
	want("pause after failure", ctl(SNDRV_COMPRESS_PAUSE, 0), 0); want("resume", ctl(SNDRV_COMPRESS_RESUME, 0), 0);
	put(MODE, "0");
	failed = drain(SNDRV_COMPRESS_DRAIN) == 0 && ctl(SNDRV_COMPRESS_PAUSE, 0) == -EPERM; close(fd);

	say("ST FIX at_once %d\n", once); say("ST FIX failed %d\n", failed); say("ST END bad=%d fixes=%d/2\n", nbad, once + failed);
	sleep(1); reboot(LINUX_REBOOT_CMD_POWER_OFF); return 0;
}
