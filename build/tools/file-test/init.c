/* Checks for QEMU: holes punched in huge tmpfs files, direct I/O page pins, short writes of a loop device, inotify, guard pages with userfaultfd,
 * open/close races on one file descriptor, close_range(). "FT FIX <name> 1" is a fix that shows from user space, 0 is the old behaviour.
 * Prints "FT END bad=<n> died=<n> fixes=<n>/12". */
#include "nolibc.h"
#include <linux/userfaultfd.h>
#include <linux/loop.h>
#include <linux/resource.h>
#define PG 4096UL
#define HP (512*PG)
#define ftruncate(f,n) syscall(__NR_ftruncate,f,n)
typedef unsigned long u; typedef unsigned char c8;
static int k, fixes; static volatile u *sh;	/* 0 errors, 1 stop, 2.. work done */
static void say(const char *f, ...){ char b[400]; va_list a; int n; va_start(a,f); n=vsnprintf(b,sizeof b,f,a); va_end(a); write(k,b,n); }
static void bad(const char*w,long a,long b){ if(__sync_fetch_and_add(&sh[0],1)<20) say("FT BAD %s %ld %ld\n",w,a,b); }
static void fix(const char*w,int ok){ say("FT FIX %s %d\n",w,ok); fixes+=ok; }
static long pr(int f,void*b,u n,u o){ return syscall(__NR_pread64,f,b,n,o); }
static long pw(int f,const void*b,u n,u o){ return syscall(__NR_pwrite64,f,b,n,o); }
static int thread(void(*f)(u),u a){	/* shares memory and files, SIGCHLD at exit */
	u*sp=(u*)((char*)mmap(0,16*PG,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0)+16*PG)-2; sp[0]=(u)f; sp[1]=a;
	register long x0 asm("x0")=0x100|0x200|0x400|17, x1 asm("x1")=(long)sp, x2 asm("x2")=0, x3 asm("x3")=0, x4 asm("x4")=0, x8 asm("x8")=220;
	asm volatile("svc 0\n cbnz x0,1f\n ldp x1,x0,[sp]\n blr x1\n mov x0,#0\n mov x8,#93\n svc 0\n1:":"+r"(x0),"+r"(x1),"+r"(x2),"+r"(x3),"+r"(x4),"+r"(x8)::"memory","cc","x30","x5","x6","x7","x9","x10","x11","x12","x13","x14","x15","x16","x17","x18");
	if(x0<0) bad("clone",x0,0); return x0; }
/* the counters are kept per CPU, stat_refresh adds them up */
static long vmstat(const char*w){ static char b[16384]; int f=open("/proc/sys/vm/stat_refresh",O_RDONLY),n=0,r; if(f<0||read(f,b,1)<0) bad("stat_refresh",errno,0); close(f); f=open("/proc/vmstat",O_RDONLY); while((r=read(f,b+n,sizeof b-1-n))>0) n+=r; close(f); b[n]=0; char*p=strstr(b,w); return p?atol(p+strlen(w)):-1; }

/* A direct read whose last segment gets cut across a page boundary must not leave a page pinned. */
static void pins(void){ static u q[2*HP/8]; for(u i=0;i<2*HP/8;i++) q[i]=i*0x9e3779b97f4a7c15UL; int e=open("/t/disk",O_CREAT|O_RDWR,0600); write(e,q,sizeof q); mknod("/dev/loop0",S_IFBLK|0600,makedev(7,0));
	int lf=open("/dev/loop0",O_RDWR); struct loop_config lc={.fd=e,.block_size=4096}; if(ioctl(lf,LOOP_CONFIGURE,&lc)){ bad("loop",errno,0); return; }
	int f=open("/dev/loop0",O_RDONLY|O_DIRECT),g=open("/dev/loop0",O_RDONLY); if(f<0){ bad("open vda",errno,0); return; }
	c8*m=mmap(0,2*HP,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0),*h=(c8*)(((u)m+HP-1)&~(HP-1)),*a=mmap(0,600*PG,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); syscall(__NR_madvise,h,HP,14); memset(h,1,HP); memset(a,1,600*PG);
	static struct { void*b; u n; } v[300]; int n=0; u t=0; for(;n<256;n++){ v[n].b=n==252?h:a+2*n*PG; v[n].n=n==252?2*PG+512:n?512:3584; t+=v[n].n; }	/* a bio takes 256 pieces: 3072 bytes too many, 3 small ones and 1536 of the big one */
	v[n].b=h+64*PG; v[n].n=PG-t%PG+8*PG; t+=v[n++].n;
	long l0=vmstat("nr_foll_pin_acquired ")-vmstat("nr_foll_pin_released "); static c8 want[1<<18]; if(pr(g,want,t,0)!=(long)t) bad("read",errno,0);
	for(int i=0;i<200;i++){ long r=syscall(__NR_preadv,f,v,n,0,0); if(r!=(long)t){ bad("preadv",r,errno); break; } u o=0; for(int j=0;j<n;j++){ if(memcmp(v[j].b,want+o,v[j].n)){ bad("direct read content",j,o); i=200; break; } o+=v[j].n; } }
	msleep(200); long l1=vmstat("nr_foll_pin_acquired ")-vmstat("nr_foll_pin_released "); say("FT pages still pinned after 200 direct reads: %ld\n",l1-l0); fix("direct_io_unpins",l1==l0); }

/* The file below the loop device has room for all but the last page of a write: that write has to fail. */
static void loop_short(void){ mkdir("/s",0755); if(mount("s","/s","tmpfs",0,"size=1532k,huge=never")){ bad("small tmpfs",errno,0); return; } int e=open("/s/disk",O_CREAT|O_RDWR,0600); ftruncate(e,4<<20); mknod("/dev/loop1",S_IFBLK|0600,makedev(7,1));
	int lf=open("/dev/loop1",O_RDWR|O_DIRECT); struct loop_config lc={.fd=e,.block_size=4096}; if(ioctl(lf,LOOP_CONFIGURE,&lc)){ bad("loop1",errno,0); return; } c8*b=mmap(0,1<<19,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); memset(b,5,1<<19); long r=0;
	for(int i=0;i<3;i++){ r=pw(lf,b,1<<19,(u)i<<19); if(i<2&&r!=1<<19) bad("loop write",r,errno); } say("FT write that does not fit: %ld\n",r); fix("loop_reports_short_write",r!=1<<19); ioctl(lf,LOOP_CLR_FD,0); close(lf); close(e); }

/* Watching a file again with the same mask must not lose an event in between. */
static volatile u istop; static int ifd;
static void again(u x){ (void)x; while(!istop) syscall(__NR_inotify_add_watch,ifd,"/t/i",8|16); istop=2; }
static void inot(void){ close(open("/t/i",O_CREAT|O_RDWR,0600)); ifd=syscall(__NR_inotify_init1,O_NONBLOCK); syscall(__NR_inotify_add_watch,ifd,"/t/i",8|16); thread(again,0); static char b[4096]; long lost=0; int i;
	for(i=0;i<30000;i++){ int f=open("/t/i",(i&1)?O_RDONLY:O_WRONLY); while(read(ifd,b,sizeof b)>0); close(f); if(read(ifd,b,sizeof b)<=0) lost++; } istop=1; while(istop!=2) msleep(1); say("FT inotify: %ld of %d events lost\n",lost,i); fix("inotify_no_lost_event",!lost); }

/* Guard pages over a write-protected userfaultfd range: the old kernel never returns. */
static void guard(void){ int f=open("/t/g",O_CREAT|O_RDWR,0600); ftruncate(f,64*PG); char*p=mmap(0,64*PG,PROT_READ|PROT_WRITE,MAP_SHARED,f,0); memset(p,1,64*PG);
	int uf=syscall(__NR_userfaultfd,O_CLOEXEC); struct uffdio_api a={.api=UFFD_API,.features=UFFD_FEATURE_WP_HUGETLBFS_SHMEM}; if(ioctl(uf,UFFDIO_API,&a)) bad("uffd api",errno,0);
	struct uffdio_register r={.range={(u)p,64*PG},.mode=UFFDIO_REGISTER_MODE_WP}; if(ioctl(uf,UFFDIO_REGISTER,&r)) bad("uffd reg",errno,0); struct uffdio_writeprotect w={.range={(u)p,64*PG},.mode=UFFDIO_WRITEPROTECT_MODE_WP}; if(ioctl(uf,UFFDIO_WRITEPROTECT,&w)) bad("uffd wp",errno,0);
	long x=syscall(__NR_madvise,p,64*PG,102); _exit(x?1:0); }
static void guard_test(void){ int c=fork(),st=1,t=0; if(!c) guard(); while(waitpid(c,&st,WNOHANG)<=0&&t++<30) msleep(100); if(t>=30){ say("FT guard install still looping after 3 s\n"); kill(c,9); waitpid(c,0,0); } fix("guard_install_ends",t<30&&!st); }

/* Random holes in huge tmpfs files while others read, fault and compact: outside a hole nothing may change. */
static u val(u id,u o){ return (o*0x9e3779b97f4a7c15UL)^(id<<56)^1; }
static void punch(u id){ char n[16]; snprintf(n,sizeof n,"/t/p%lu",id); int f=open(n,O_CREAT|O_RDWR,0600); static u b[HP/8]; static c8 z[2*HP]; u s=id*7919+1;
	while(!sh[1]){ for(int i=0;i<2;i++){ for(u j=0;j<HP/8;j++) b[j]=val(id,i*HP+j*8); if(pw(f,b,HP,i*HP)!=(long)HP){ bad("write",errno,0); return; } } memset(z,0,sizeof z);
		for(int r=0;r<6;r++){ s=s*6364136223846793005UL+1442695040888963407UL; u o=(s>>33)%(2*HP-8),l=1+(s>>13)%((r&1)?64*PG:HP); if(o+l>2*HP) l=2*HP-o; if(syscall(__NR_fallocate,f,3,o,l)) bad("punch",errno,0); memset(z+o,1,l);
			for(int i=0;i<2;i++){ if(pr(f,b,HP,i*HP)!=(long)HP) bad("read back",errno,0); c8*q=(c8*)b; for(u j=0;j<HP;j+=8){ if(b[j/8]==val(id,i*HP+j)&&!z[i*HP+j]&&!z[i*HP+j+7]) continue; u w=val(id,i*HP+j); for(int y=0;y<8;y++) if(q[j+y]!=(z[i*HP+j+y]?0:((c8*)&w)[y])){ bad(z[i*HP+j+y]?"hole not empty":"data lost next to a hole",id,i*HP+j+y); i=2; r=6; j=HP; break; } } } sh[2]++; }
		ftruncate(f,0); ftruncate(f,2*HP); } _exit(0); }
static void noise(u id){ static c8 b[HP]; while(!sh[1]) for(u i=0;i<3&&!sh[1];i++){ char n[16]; snprintf(n,sizeof n,"/t/p%lu",i); int f=open(n,O_RDONLY); if(f<0) continue; if(id){ volatile c8*p=mmap(0,2*HP,PROT_READ,MAP_SHARED,f,0); for(u j=0;j<2*HP;j+=PG){ static c8 v[64]; int q=open("/proc/self/mem",O_RDONLY); (void)v; pr(q,v,1,(u)p+j); close(q); } munmap((void*)p,2*HP); } else for(int j=0;j<2;j++) pr(f,b,HP,j*HP); close(f); sh[3]++; } _exit(0); }
static void compact(u x){ (void)x; while(!sh[1]){ int f=open("/proc/sys/vm/compact_memory",O_WRONLY); write(f,"1",1); close(f); msleep(100); } _exit(0); }

/* One descriptor number closed and reopened as different files while others use it. */
static volatile u rstop; static int rf;
static void user(u x){ static c8 b[4][64]; while(!rstop){ long r=pr(rf,b[x],64,0); if(r==64){ for(int i=1;i<64;i++) if(b[x][i]!=b[x][0]){ bad("mixed file content",b[x][0],b[x][i]); break; } } else if(r>=0||(errno!=9&&errno!=29)) bad("racing read",r,errno); __sync_fetch_and_add(&sh[4],1); } __sync_fetch_and_add(&rstop,1); }
static void reopen(void){ c8 b[64]; memset(b,7,64); int f=open("/t/a",O_CREAT|O_RDWR,0600); write(f,b,64); close(f); rf=open("/t/a",O_RDONLY); for(u i=0;i<3;i++) thread(user,i);
	for(u i=0;!sh[1];i++){ close(rf); int n=i&1?open("/t/a",O_RDONLY):open("/dev/zero",O_RDONLY); if(n!=rf) bad("descriptor number",n,rf); } rstop=1; while(rstop<4) msleep(1); _exit(0); }

/* close_range() closes what is in the range and nothing else, also with large gaps and at the ends of the table */
static void ranges(void){ enum { N=1000 }; static c8 is[N]; u x=88172645463325252UL; int z=open("/dev/zero",O_RDONLY); struct rlimit l={N,N}; if(syscall(__NR_prlimit64,0,7,&l,0)) bad("rlimit",errno,0);
	for(int i=0;i<300;i++){ int many=i%3?20:400; for(int j=0;j<many;j++){ x^=x<<13; x^=x>>7; x^=x<<17; int d=100+x%(N-100); if(syscall(__NR_dup3,z,d,0)!=d) bad("dup3",errno,d); is[d]=1; }
		x^=x<<13; x^=x>>7; x^=x<<17; u a=100+x%(N-100),e=x>>60?a+(x>>32)%200:~0U; if(!(i%5)) a=100; if(syscall(__NR_close_range,a,e,0)) bad("close_range",errno,a); for(u j=a;j<N&&j<=e;j++) is[j]=0;
		for(int j=100;j<N;j++) if((syscall(__NR_fcntl,j,F_GETFD,0)>=0)!=is[j]) bad("close_range left the wrong one",j,is[j]); }
	syscall(__NR_close_range,100,~0U,0); close(z); }

/* Lists a folder of tmpfs one entry at a time while others are renamed, exchanged and deleted: a file nobody touches is there once. */
static void listing(void)
{
	char f[32], g[32], d[24];
	int wrong = 0, round, i, fd, n;
	u x = 88172645463325252UL;

	mkdir("/t/l", 0755);
	for (round = 0; round < 400; round++) {
		int seen[16] = { 0 };

		/* k0 to k15 stay, m0 to m15 are changed, made in a random order */
		for (i = 0; i < 64; i++) {
			x ^= x << 13; x ^= x >> 7; x ^= x << 17;
			snprintf(f, sizeof(f), "/t/l/%c%d", x & 16 ? 'k' : 'm', (int)(x & 15));
			close(open(f, O_CREAT | O_RDWR, 0600));
		}
		for (i = 0; i < 16; i++) {
			snprintf(f, sizeof(f), "/t/l/k%d", i);
			close(open(f, O_CREAT | O_RDWR, 0600));
		}
		fd = open("/t/l", O_RDONLY | O_DIRECTORY);
		/* a buffer of 24 bytes has room for one short name */
		for (n = 0; n < 500 && syscall(__NR_getdents64, fd, d, sizeof(d)) > 0; n++) {
			if (d[19] == 'k')
				seen[atoi(d + 20) & 15]++;
			x ^= x << 13; x ^= x >> 7; x ^= x << 17;
			snprintf(f, sizeof(f), "/t/l/m%d", (int)(x & 15));
			snprintf(g, sizeof(g), "/t/l/m%d", (int)(x >> 4 & 15));
			if (d[19] == 'm' && x & 256)
				snprintf(f, sizeof(f), "/t/l/%s", d + 19);
			if (x >> 9 & 1)
				unlink(f);
			else
				syscall(__NR_renameat2, AT_FDCWD, f, AT_FDCWD, g, x >> 10 & 1 ? 2 : 0);
		}
		for (i = 0; i < 16; i++)
			wrong += seen[i] != 1;
		if (n >= 500)
			bad("listing without an end", round, n);
		lseek(fd, 0x80000000UL, SEEK_SET);
		if (syscall(__NR_getdents64, fd, d, sizeof(d)) > 0)
			bad("entry behind the end", round, 0);
		close(fd);
		for (i = 0; i < 32; i++) {
			snprintf(f, sizeof(f), "/t/l/%c%d", i & 16 ? 'k' : 'm', i & 15);
			unlink(f);
		}
	}
	say("FT files missing or twice in a listing: %d of %d\n", wrong, 400 * 16);
	fix("listing of tmpfs", !wrong);
}

static int tun(const char *name)
{
	struct { char name[16]; short flags; char pad[22]; } r = { .flags = 0x1001 };	/* IFF_TUN | IFF_NO_PI */
	int fd = open("/dev/tun", O_RDWR);

	memcpy(r.name, name, strlen(name) + 1);
	if (fd < 0 || ioctl(fd, 0x400454ca, &r))	/* TUNSETIFF */
		bad("tun", errno, fd);
	return fd;
}

/* The same for a folder of /proc, where network devices come and go. */
static void proc_listing(const char *path)
{
	int keep[8], other[4] = { 0 }, wrong = 0, round, i, n, fd;
	char d[40], name[8];
	u x = 88172645463325252UL;

	mknod("/dev/tun", S_IFCHR | 0600, makedev(10, 200));
	for (i = 0; i < 8; i++) {
		snprintf(name, sizeof(name), "m%d", i);
		keep[i] = tun(name);
	}
	for (round = 0; round < 40; round++) {
		int seen[8] = { 0 };

		fd = open(path, O_RDONLY | O_DIRECTORY);
		for (n = 0; n < 100 && syscall(__NR_getdents64, fd, d, 32) > 0; n++) {
			if (d[19] == 'm')
				seen[(d[20] - '0') & 7]++;
			x ^= x << 13; x ^= x >> 7; x ^= x << 17;
			i = x & 3;
			if (x & 4)
				continue;
			snprintf(name, sizeof(name), "%c%d", i & 1 ? 'a' : 'z', i);
			if (other[i])
				close(other[i]);
			other[i] = other[i] ? 0 : tun(name);
		}
		close(fd);
		if (n >= 100)
			bad("proc listing without an end", round, n);
		for (i = 0; i < 8; i++)
			wrong += seen[i] != 1;
	}
	for (i = 0; i < 8; i++)
		close(keep[i]);
	for (i = 0; i < 4; i++)
		if (other[i])
			close(other[i]);
	say("FT devices missing or twice in %s: %d of %d\n", path, wrong, 40 * 8);
	fix(path, !wrong);
}

static long faults(void)
{
	struct rusage r;

	syscall(__NR_getrusage, 0, &r);
	return r.ru_minflt;
}

/* A hole smaller than a page must not unmap the rest of the file. */
static void small_hole(void)
{
	int fd = open("/t/small", O_CREAT | O_RDWR, 0600), i;
	volatile c8 *p;
	long n;

	ftruncate(fd, 64 * PG);
	p = mmap(0, 64 * PG, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	for (i = 0; i < 64; i++)
		p[i * PG] = 1;
	if (syscall(__NR_fallocate, fd, 3, 0UL, 1UL))
		bad("small hole", errno, 0);
	n = faults();
	for (i = 1; i < 64; i++)
		if (p[i * PG] != 1)
			bad("page next to a small hole", i, p[i * PG]);
	n = faults() - n;
	if (p[0])
		bad("small hole not empty", p[0], 0);
	munmap((void *)p, 64 * PG);
	close(fd);
	say("FT faults after a hole of one byte: %ld\n", n);
	fix("small_hole_keeps_mappings", !n);
}

/* 2^33 + 4096 must be refused, not cut to 4096. */
static void pipe_size(void)
{
	char old[24] = { 0 }, new[24] = { 0 };
	int fd = open("/proc/sys/fs/pipe-max-size", O_RDWR);
	long r;

	pr(fd, old, 23, 0);
	r = pw(fd, "8589938688", 10, 0);
	pr(fd, new, 23, 0);
	close(fd);
	fix("pipe_size_limit", r < 0 && !strcmp(old, new));
}

/* No file reaches a size limit above 2^63, so it must not stop a write. */
static void size_limit(void)
{
	struct { u soft, hard; } old, new;
	int fd = open("/t/limit", O_CREAT | O_RDWR, 0600);
	long r;

	syscall(__NR_prlimit64, 0, RLIMIT_FSIZE, 0, &old);
	new = old;
	new.soft = 1UL << 63;
	if (syscall(__NR_prlimit64, 0, RLIMIT_FSIZE, &new, 0))
		bad("prlimit", errno, 0);
	r = pw(fd, "x", 1, 0);
	syscall(__NR_prlimit64, 0, RLIMIT_FSIZE, &old, 0);
	close(fd);
	fix("huge_size_limit", r == 1);
}

/* bind() to any port gives a port of its own, also to sockets that may share one. */
static void any_port(void)
{
	struct { unsigned short family, port; unsigned int addr; char pad[8]; } a;
	int fd[8], seen[8] = { 0 }, i, len, one = 1, twice = 0;

	i = open("/proc/sys/net/ipv4/ip_local_port_range", O_WRONLY);
	if (write(i, "40000 40007", 11) != 11)
		bad("port range", errno, 0);
	close(i);
	for (i = 0; i < 8; i++) {
		fd[i] = syscall(__NR_socket, 2, 2, 0);		/* AF_INET, SOCK_DGRAM */
		syscall(__NR_setsockopt, fd[i], 1, 15, &one, 4);	/* SO_REUSEPORT */
		memset(&a, 0, sizeof(a));
		a.family = 2;
		len = sizeof(a);
		if (syscall(__NR_bind, fd[i], &a, len) || syscall(__NR_getsockname, fd[i], &a, &len)) {
			bad("bind", errno, i);
			continue;
		}
		twice += seen[(a.port >> 8) & 7]++ != 0;
	}
	for (i = 0; i < 8; i++)
		close(fd[i]);
	say("FT ports given out twice: %d of 8\n", twice);
	fix("any_port_is_free", !twice);
}

static volatile int pty_stop;

static void pty_lookup(u x)
{
	char b[8];

	(void)x;
	while (!pty_stop)
		syscall(__NR_readlinkat, AT_FDCWD, "/dev/pts/0", b, 8);
	pty_stop = 2;
}

/* A new terminal must be found, also when somebody looked for its name just before. */
static void pty(void)
{
	int m, s, n, i, zero = 0, lost = 0;

	mkdir("/dev/pts", 0755);
	if (mount("p", "/dev/pts", "devpts", 0, "ptmxmode=0666")) {
		bad("devpts", errno, 0);
		return;
	}
	thread(pty_lookup, 0);
	for (i = 0; i < 4000; i++) {
		m = open("/dev/pts/ptmx", O_RDWR | O_NOCTTY);
		if (m < 0 || ioctl(m, 0x80045430, &n) || n) {	/* TIOCGPTN */
			bad("ptmx", errno, m);
			break;
		}
		ioctl(m, 0x40045431, &zero);			/* TIOCSPTLCK */
		s = open("/dev/pts/0", O_RDWR | O_NOCTTY);
		if (s < 0)
			lost++;
		else
			close(s);
		close(m);
	}
	pty_stop = 1;
	while (pty_stop != 2)
		msleep(1);
	say("FT new terminals not found: %d of %d\n", lost, i);
	fix("terminal_found", !lost);
}

int main(void){ mkdir("/proc",0755); mkdir("/dev",0755); mkdir("/t",0755); mount("proc","/proc","proc",0,0); mount("dev","/dev","devtmpfs",0,0); mknod("/dev/kmsg",S_IFCHR|0600,makedev(1,11)); mknod("/dev/zero",S_IFCHR|0600,makedev(1,5)); k=open("/dev/kmsg",O_WRONLY);
	sh=mmap(0,PG,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0); if(mount("t","/t","tmpfs",0,"huge=always")) bad("tmpfs",errno,0);
	pins(); loop_short(); inot(); guard_test(); ranges(); listing(); proc_listing("/proc/net/dev_snmp6"); proc_listing("/proc/sys/net/ipv4/conf"); small_hole(); pipe_size(); size_limit(); any_port(); pty(); long th=vmstat("thp_file_alloc ");
	int n=0,pid[9]; for(u i=0;i<3;i++) if(!(pid[n++]=fork())) punch(i); for(u i=0;i<2;i++) if(!(pid[n++]=fork())) noise(i); if(!(pid[n++]=fork())) compact(0); if(!(pid[n++]=fork())) reopen();
	for(int i=0;i<SECS;i++) sleep(1); sh[1]=1; int died=0; for(int i=0;i<n;i++){ int st=1,t=0; while(waitpid(pid[i],&st,WNOHANG)<=0&&t++<150) msleep(100); if(t>=150){ say("FT stuck %d\n",i); died++; } else if(st){ say("FT died %d status %x\n",i,st); died++; } }
	th=vmstat("thp_file_alloc ")-th; say("FT holes checked %lu, huge pages %ld, noise rounds %lu, racing reads %lu\n",sh[2],th,sh[3],sh[4]); if(!sh[2]||!th||!sh[3]||!sh[4]) bad("no work",th,0);
	say("FT END bad=%lu died=%d fixes=%d/12\n",sh[0],died,fixes); msleep(300); reboot(LINUX_REBOOT_CMD_POWER_OFF); return 0; }
