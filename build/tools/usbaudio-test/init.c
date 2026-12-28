/* Plays numbered frames on a USB sound card in QEMU. run.sh records the USB bus and check.py looks for every frame in it.
 * Also volume control, pause, drain, and unplugging the card while it plays. Prints "UA END bad=<n> late=<n>". */
#include "nolibc.h"
#include <sound/asound.h>
#define RATE 48000
typedef unsigned int u32;
static int errors, late, round_no;
static void bad(const char *w, long a, long b) { errors++; printf("UA BAD %s %ld %ld\n", w, a, b); }

static void put(const char *f, const char *v)
{
	int fd = open(f, O_WRONLY);

	if (fd < 0 || write(fd, v, strlen(v)) < 0)
		bad(f, fd, errno);
	close(fd);
}

/* opens a sound device by its sysfs name, there is no devtmpfs on Android */
static int wait_open(const char *name)
{
	char f[64], b[16] = "", node[64];
	int fd, i;

	snprintf(f, sizeof(f), "/sys/class/sound/%s/dev", name);
	snprintf(node, sizeof(node), "/dev/%s", name);
	for (i = 0; i < 100; i++) {
		fd = open(f, O_RDONLY);
		if (fd >= 0) {
			read(fd, b, sizeof(b) - 1);
			close(fd);
			unlink(node);
			mknod(node, S_IFCHR | 0600, makedev(atoi(b), atoi(strchr(b, ':') + 1)));
			fd = open(node, O_RDWR);
			if (fd >= 0)
				return fd;
		}
		msleep(100);
	}
	printf("UA BAD no %s, stopped\n", name);
	reboot(LINUX_REBOOT_CMD_POWER_OFF);
	return -1;
}

static void one(struct snd_pcm_hw_params *p, int i, u32 v)
{
	struct snd_interval *t = &p->intervals[i - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];

	t->min = t->max = v;
	t->integer = 1;
}

static void mask(struct snd_pcm_hw_params *p, int i, u32 v)
{
	struct snd_mask *m = &p->masks[i - SNDRV_PCM_HW_PARAM_FIRST_MASK];

	memset(m, 0, sizeof(*m));
	m->bits[v >> 5] = 1u << (v & 31);
}

static int setup(u32 period, u32 periods)
{
	struct snd_pcm_hw_params h;
	struct snd_pcm_sw_params s;
	int fd = wait_open("pcmC0D0p"), i;

	memset(&h, 0, sizeof(h));
	memset(h.masks, 0xff, sizeof(h.masks));
	for (i = 0; i < 12; i++)
		h.intervals[i].max = ~0u;
	h.rmask = h.info = ~0u;
	mask(&h, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
	mask(&h, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
	one(&h, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
	one(&h, SNDRV_PCM_HW_PARAM_RATE, RATE);
	one(&h, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, period);
	one(&h, SNDRV_PCM_HW_PARAM_PERIODS, periods);
	if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &h))
		bad("hw params", errno, period);
	memset(&s, 0, sizeof(s));
	s.period_step = 1;
	s.avail_min = period;
	s.start_threshold = s.stop_threshold = period * periods;
	s.boundary = period * periods * 1024UL;
	if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &s))
		bad("sw params", errno, 0);
	if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE, 0))
		bad("prepare", errno, 0);
	return fd;
}

/* frame n of round r: left n & 0xffff, right r << 4 | n >> 16, so no frame is silent */
static long play(int fd, u32 from, u32 frames, u32 chunk)
{
	static unsigned short b[9600 * 2];
	struct snd_xferi x;
	u32 n = from, i;

	while (n < from + frames) {
		u32 c = from + frames - n < chunk ? from + frames - n : chunk;

		for (i = 0; i < c; i++) {
			b[2 * i] = n + i;
			b[2 * i + 1] = round_no << 4 | (n + i) >> 16;
		}
		x.buf = b;
		x.frames = c;
		if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x))
			return -errno;
		n += x.result;
	}
	return 0;
}

static void song(int fd, u32 period, u32 periods, u32 frames, int pause)
{
	long r;

	round_no++;
	r = play(fd, 0, frames / 2, period);
	if (!r && pause) {
		if (ioctl(fd, SNDRV_PCM_IOCTL_PAUSE, 1))
			bad("pause", errno, 0);
		msleep(200);
		if (ioctl(fd, SNDRV_PCM_IOCTL_PAUSE, 0))
			bad("resume", errno, 0);
	}
	if (!r)
		r = play(fd, frames / 2, frames - frames / 2, period);
	if (!r && ioctl(fd, SNDRV_PCM_IOCTL_DRAIN, 0))
		r = -errno;
	if (r == -EPIPE) {	/* the emulator was too slow, not a fault of the driver */
		late++;
		printf("UA LATE %d\n", round_no);
	} else if (r) {
		bad("play", r, round_no);
	} else {
		printf("UA ROUND %d %u period %u x %u%s\n", round_no, frames, period, periods, pause ? " with a pause" : "");
	}
}

/* one or more songs without closing the card between them */
static void tune(u32 period, u32 periods, u32 frames, int pause, int songs)
{
	int fd = setup(period, periods);

	song(fd, period, periods, frames, pause);
	while (--songs) {
		if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE, 0))
			bad("prepare again", errno, 0);
		song(fd, period, periods, frames, pause);
	}
	close(fd);
}

static void volume(void)
{
	struct snd_ctl_elem_value v;
	struct snd_ctl_elem_info i;
	int fd = wait_open("controlC0"), n = 0, k;

	for (k = 1; k < 20; k++) {
		memset(&i, 0, sizeof(i));
		i.id.numid = k;
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &i))
			break;
		if (i.type != SNDRV_CTL_ELEM_TYPE_INTEGER || !(i.access & SNDRV_CTL_ELEM_ACCESS_WRITE))
			continue;
		memset(&v, 0, sizeof(v));
		v.id.numid = k;
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v))
			bad("volume read", errno, k);
		v.value.integer.value[0] = v.value.integer.value[1] = i.value.integer.max / 2;
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &v) < 0)
			bad("volume write", errno, k);
		memset(&v.value, 0, sizeof(v.value));
		if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v) || v.value.integer.value[0] != i.value.integer.max / 2)
			bad("volume", v.value.integer.value[0], i.value.integer.max / 2);
		printf("UA %s 0..%ld\n", (char *)i.id.name, i.value.integer.max);
		n++;
	}
	if (!n)
		bad("no volume", k, 0);
	close(fd);
}

/* the cable is pulled while music plays: an error, no hang, and the card works again when it is back */
static void unplug(void)
{
	int fd = setup(960, 4), st;
	long r;

	round_no++;
	if (!fork()) {
		msleep(300);
		put("/sys/bus/usb/devices/1-1/authorized", "0");
		_exit(0);
	}
	r = play(fd, 0, RATE * 10, 960);
	if (r != -ENODEV && r != -EBADFD)
		bad("unplugged", r, 0);
	close(fd);
	wait(&st);
	printf("UA SKIP %d\n", round_no);
	put("/sys/bus/usb/devices/1-1/authorized", "1");
	msleep(500);
}

int main(void)
{
	mkdir("/proc", 0755);
	mkdir("/sys", 0755);
	mount("p", "/proc", "proc", 0, 0);
	mount("s", "/sys", "sysfs", 0, 0);

	volume();
	tune(960, 4, RATE * 2, 0, 1);
	tune(480, 8, RATE, 0, 3);
	tune(4800, 2, RATE * 2, 1, 1);
	tune(1024, 4, RATE + 777, 0, 1);
	unplug();
	volume();
	tune(960, 4, RATE, 0, 1);
	tune(1000, 5, RATE, 1, 2);
	msleep(200);
	printf("UA END bad=%d late=%d\n", errors, late);
	reboot(LINUX_REBOOT_CMD_POWER_OFF);
	for (;;)
		msleep(1000);
}
