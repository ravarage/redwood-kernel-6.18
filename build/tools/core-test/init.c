/* Checks for QEMU: TCP over IPv4/IPv6, userfaultfd (Android's garbage collector uses it), /proc and scheduler load.
 * Every transferred byte is compared. "CT FIX <name> 1" is a fix that shows from user space, 0 is the old behaviour.
 * Prints "CT END bad=<n> died=<n> fixes=<n>/4". */
#include "nolibc.h"
#include <linux/userfaultfd.h>
#include <linux/in6.h>
struct ifreq { char ifr_name[16]; short ifr_flags; char pad[22]; };
#define IFF_UP 1
#define IFF_RUNNING 64
#include <linux/tcp.h>
#define PG 4096UL
#define AF_INET 2
#define AF_INET6 10
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_RAW 3
#define socket(a,b,c) syscall(__NR_socket,a,b,c)
#define bind(a,b,c) syscall(__NR_bind,a,b,c)
#define listen(a,b) syscall(__NR_listen,a,b)
#define connect(a,b,c) syscall(__NR_connect,a,b,c)
typedef unsigned long u; typedef unsigned char c8;
static int k, fixes; static volatile u *sh;	/* 0 errors, 1 stop, 2.. work done */
static void say(const char *f, ...){ char b[400]; va_list a; int n; va_start(a,f); n=vsnprintf(b,sizeof b,f,a); va_end(a); write(k,b,n); }
static void bad(const char*w,long a,long b){ if(__sync_fetch_and_add(&sh[0],1)<20) say("CT BAD %s %ld %ld\n",w,a,b); }
static void fix(const char*w,int ok){ say("CT FIX %s %d\n",w,ok); fixes+=ok; }
static void *map(u n){ return mmap(0,n*PG,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); }
static int thread(void(*f)(u),u a){	/* shares memory and files, SIGCHLD at exit */
	u*sp=(u*)((char*)map(16)+16*PG)-2; sp[0]=(u)f; sp[1]=a;
	register long x0 asm("x0")=0x100|0x200|0x400|17, x1 asm("x1")=(long)sp, x2 asm("x2")=0, x3 asm("x3")=0, x4 asm("x4")=0, x8 asm("x8")=220;
	asm volatile("svc 0\n cbnz x0,1f\n ldp x1,x0,[sp]\n blr x1\n mov x0,#0\n mov x8,#93\n svc 0\n1:":"+r"(x0),"+r"(x1),"+r"(x2),"+r"(x3),"+r"(x4),"+r"(x8)::"memory","cc","x30","x5","x6","x7","x9","x10","x11","x12","x13","x14","x15","x16","x17","x18");
	if(x0<0) bad("clone",x0,0); return x0; }

/* ---- TCP ---- */
static struct sockaddr_in6 ad(int mapped,int port){ struct sockaddr_in6 s={.sin6_family=AF_INET6,.sin6_port=__builtin_bswap16(port)}; c8*a=(c8*)&s.sin6_addr; a[15]=1; if(mapped){ a[10]=a[11]=255; a[12]=127; } return s; }
static int rd(int f,c8*b,int n){ int g=0,r; while(g<n&&(r=read(f,b+g,n-g))>0) g+=r; return g; }
static void echo(int port){ static c8 b[65536]; int l=socket(AF_INET6,SOCK_STREAM,0),z=0,c,r; syscall(__NR_setsockopt,l,41,26,&z,4); z=1; syscall(__NR_setsockopt,l,1,2,&z,4);
	struct sockaddr_in6 s=ad(0,port); memset(&s.sin6_addr,0,16); if(bind(l,(void*)&s,sizeof s)||listen(l,64)) bad("listen",errno,0); sh[7]=1;
	while((c=syscall(__NR_accept4,l,0,0,0))>=0){ if(!fork()){ while((r=read(c,b,sizeof b))>0) for(int o=0,w;o<r;o+=w) if((w=write(c,b+o,r-o))<=0) _exit(0); _exit(0); } close(c); while(waitpid(-1,0,WNOHANG)>0); } }
static void talk(int f,u seed,const char*w){ static c8 a[32768],b[32768]; for(int t=0;t<3;t++){ int n=1+(seed*7919+t*12345)%sizeof a; for(int i=0;i<n;i++) a[i]=seed*31+t+i*7+(i>>8);
		if(write(f,a,n)!=n){ bad(w,-1,errno); return; } if(rd(f,b,n)!=n||memcmp(a,b,n)){ bad(w,n,errno); return; } sh[2]+=n; } }
static void client(u id){ struct sockaddr_in6 v4=ad(1,5000),v6=ad(0,5000); struct { unsigned short f; char p[126]; } un={0}; for(u i=id;!sh[1];i+=4){ int f=socket(AF_INET6,SOCK_STREAM,0);
		for(int r=0;r<4;r++){ int m=(i+r)&1; if(connect(f,(void*)(m?&v4:&v6),sizeof v4)){ if(errno!=99) bad("connect",m,errno); break; } talk(f,i+r,m?"tcp4":"tcp6"); if(connect(f,&un,sizeof un)) bad("disconnect",m,errno); }
		close(f); } _exit(0); }
static long snmp6(const char*w){ static char b[16384]; int f=open("/proc/net/snmp6",O_RDONLY),n=0,r; while((r=read(f,b+n,sizeof b-1-n))>0) n+=r; close(f); b[n]=0; char*p=strstr(b,w); if(!p) return -1; p+=strlen(w); while(*p==' '||*p=='\t') p++; return atol(p); }
/* an IPv6 TCP packet that claims an IPv4-mapped sender has to be dropped as a bad header */
static void mapped_source(void){ int f=socket(AF_INET6,SOCK_RAW,255); c8 p[60]={0}; p[0]=0x60; p[5]=20; p[6]=6; p[7]=64; struct sockaddr_in6 s=ad(1,0),d=ad(0,0); memcpy(p+8,&s.sin6_addr,16); memcpy(p+24,&d.sin6_addr,16);
	p[40]=9; p[42]=0x13; p[43]=0x88; p[52]=0x50; p[53]=0x10; p[54]=1; unsigned c=26; for(int i=8;i<60;i+=2) c+=p[i]<<8|p[i+1]; c=(c&0xffff)+(c>>16); c=(c&0xffff)+(c>>16); c=~c; p[56]=c>>8; p[57]=c;
	long a=snmp6("Ip6InHdrErrors"); int r=syscall(__NR_sendto,f,p,60,0,&d,sizeof d); msleep(200); long b=snmp6("Ip6InHdrErrors"); if(r!=60) bad("raw send",r,errno); fix("tcp6_mapped_source_dropped",b>a); }

/* ---- userfaultfd ---- */
#define UN 256UL
static int uf; static char*ur; static volatile u ustop;
static int uffd(u feat){ int f=syscall(__NR_userfaultfd,O_CLOEXEC); struct uffdio_api a={.api=UFFD_API,.features=feat}; if(f<0||ioctl(f,UFFDIO_API,&a)) bad("uffd api",f,errno); return f; }
static int reg(int f,char*p,u n){ struct uffdio_register r={.range={(u)p,n*PG},.mode=UFFDIO_REGISTER_MODE_MISSING|UFFDIO_REGISTER_MODE_WP}; return ioctl(f,UFFDIO_REGISTER,&r); }
static void unreg(int f,char*p,u n){ struct uffdio_range r={(u)p,n*PG}; if(ioctl(f,UFFDIO_UNREGISTER,&r)) bad("unregister",errno,0); }
static void wp(int f,u a,u n,int on){ struct uffdio_writeprotect w={.range={a,n*PG},.mode=on?UFFDIO_WRITEPROTECT_MODE_WP:0}; ioctl(f,UFFDIO_WRITEPROTECT,&w); }
static void server(u x){ (void)x; u*src=map(1); struct uffd_msg m; while(!ustop){ struct pollfd p={uf,POLLIN,0}; if(poll(&p,1,50)<=0) continue; if(read(uf,&m,sizeof m)!=sizeof m) continue;
		if(m.event==UFFD_EVENT_FORK){ close(m.arg.fork.ufd); sh[4]++; continue; } if(m.event!=UFFD_EVENT_PAGEFAULT) continue;
		u a=m.arg.pagefault.address&~(PG-1); if(m.arg.pagefault.flags&UFFD_PAGEFAULT_FLAG_WP){ wp(uf,a,1,0); continue; }
		for(int i=0;i<512;i++) src[i]=a+i; struct uffdio_copy c={a,(u)src,PG,(a>>12)&1?UFFDIO_COPY_MODE_WP:0,0}; ioctl(uf,UFFDIO_COPY,&c); } ustop=2; }
static void flip(u x){ (void)x; for(u i=0;!ustop;i++) wp(uf,(u)ur+(i*37%(UN-32))*PG,32,i&1); __sync_fetch_and_add(&ustop,8); }	/* races with unregister */
static void user(u x){ for(u i=x;!ustop;i+=2){ u*q=(u*)(ur+(i*61%UN)*PG); u v=q[100]; if(v&&v!=(u)q+100) bad("uffd content",v,(long)(q+100)); q[200+x]=i; if(q[200+x]!=i) bad("uffd lost write",i,0); __sync_fetch_and_add(&sh[3],1); } }
static void uffd_test(void){ uf=uffd(UFFD_FEATURE_PAGEFAULT_FLAG_WP); ur=map(UN); reg(uf,ur,UN); thread(server,0); thread(flip,0); thread(user,0); thread(user,1);
	for(int i=0;!sh[1];i++){ msleep(3); u s=(i%4)*32,n=i%3?64:UN-s; unreg(uf,ur+s*PG,n); if(i%2) syscall(__NR_madvise,ur+s*PG,n*PG,MADV_DONTNEED); if(reg(uf,ur+s*PG,n)) bad("register",errno,0); }
	ustop=1; unreg(uf,ur,UN); _exit(0); }
static void uffd_fork(void){ uf=uffd(UFFD_FEATURE_EVENT_FORK); ur=map(64); reg(uf,ur,64); thread(server,0); while(!sh[1]){ int c=fork(); if(!c) _exit(0); if(c<0) bad("fork",errno,0); waitpid(c,0,0); } ustop=1; _exit(0); }

/* ---- /proc and load ---- */
static int list(const char*d,long from,int*pids){ static char b[32768]; int f=open(d,O_RDONLY),n,all=0; *pids=0; if(from) lseek(f,from,SEEK_SET); for(int g=0;(n=syscall(__NR_getdents64,f,b,sizeof b))>0;g++){ if(g>1000){ bad("readdir endless",0,0); break; }
		for(int o=0;o<n;o+=*(unsigned short*)(b+o+16)){ char c=b[o+19]; all++; if(c>='0'&&c<='9') ++*pids; } } if(n<0) bad("readdir",errno,0); close(f); return all; }
static long field(const char*b,const char*w){ char*p=strstr(b,w); if(!p||!(p=strchr(p,':'))) return -1; for(p++;*p==' ';p++); return strtol(p,0,10); }
static u now(void){ struct timespec t; syscall(__NR_clock_gettime,1,&t); return t.tv_sec*1000000UL+t.tv_nsec/1000; }
static void load(void){ int c=fork(); if(!c) for(;;){ u t=now(); while(now()-t<10000); msleep(20); }
	static char b[8192]; char n[32]; snprintf(n,sizeof n,"/proc/%d/sched",c); sleep(2); long e=0,s=0; for(int i=0;i<150;i++){ int f=open(n,O_RDONLY),r=read(f,b,sizeof b-1); close(f); if(r<=0) break; b[r]=0; e+=field(b,"se.avg.util_est")&0x7fffffff; s+=field(b,"se.avg.util_avg"); msleep(23); }
	say("CT load: util_est %ld util_avg %ld (mean of 150)\n",e/150,s/150); kill(c,9); waitpid(c,0,0); }

/* A signal handler starts a new program out of nanosleep(): restart_syscall() must not go on with that sleep there. */
static void exec_self(int sig){ char *a[]={"/init","restart",0}, *e[]={0}; execve("/init",a,e); _exit(2); }
static int exec_restart(void){ struct { void (*fn)(int); unsigned long flags; void *restorer; unsigned long mask; } sa={exec_self,0,0,0}; struct timespec t={2,0}; int st=-1,p=fork();
	if(!p){ my_syscall4(__NR_rt_sigaction,SIGUSR1,&sa,0,8); my_syscall4(__NR_clock_nanosleep,CLOCK_MONOTONIC,0,&t,0); _exit(3); }
	msleep(300); kill(p,SIGUSR1); waitpid(p,&st,0); return st; }

int main(int argc,char**argv){ if(argc>1&&!strcmp(argv[1],"restart")) _exit(my_syscall0(__NR_restart_syscall)!=-EINTR);
	mkdir("/proc",0755); mkdir("/dev",0755); mount("proc","/proc","proc",0,0); mount("dev","/dev","devtmpfs",0,0); mknod("/dev/kmsg",S_IFCHR|0600,makedev(1,11)); k=open("/dev/kmsg",O_WRONLY);
	sh=mmap(0,PG,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
	int s=socket(AF_INET,SOCK_DGRAM,0); struct ifreq q={0}; strcpy(q.ifr_name,"lo"); q.ifr_flags=IFF_UP|IFF_RUNNING; if(ioctl(s,0x8914,&q)) bad("lo up",errno,0); sleep(1);
	int p,p2; int a=list("/proc",0,&p); list("/proc",255,&p2); int ne=list("/proc/self/net",0,&s); say("CT proc entries %d pids %d, from the gap %d, net %d\n",a,p,p2,ne); if(p<10||ne<10) bad("proc",p,ne); fix("proc_pids_after_gap",p2==p);
	int f=open("/proc/sys/net/ipv4/route/redirect_load",O_WRONLY); fix("redirect_load_range",write(f,"-1",2)<0); close(f);
	int st=exec_restart(); if(st>>8>1) bad("exec_restart",st,0); fix("exec_restart_block",st==0);
	int srv=fork(); if(!srv){ echo(5000); _exit(0); } while(!sh[7]) msleep(10); mapped_source(); load();
	int n=0,pid[8]; for(int i=0;i<3;i++) if(!(pid[n++]=fork())) client(i+1); if(!(pid[n++]=fork())) uffd_test(); if(!(pid[n++]=fork())) uffd_fork();
	for(int i=0;i<SECS;i++) sleep(1); sh[1]=1; int died=0; for(int i=0;i<n;i++){ int st=1,t=0; while(waitpid(pid[i],&st,WNOHANG)<=0&&t++<100) msleep(100); if(t>=100){ say("CT stuck %d\n",i); died++; } else if(st){ say("CT died %d status %x\n",i,st); died++; } }
	say("CT tcp bytes %lu, uffd accesses %lu, fork events %lu\n",sh[2],sh[3],sh[4]); if(!sh[2]||!sh[3]||!sh[4]) bad("no work",0,0);
	say("CT END bad=%lu died=%d fixes=%d/4\n",sh[0],died,fixes); msleep(300); reboot(LINUX_REBOOT_CMD_POWER_OFF); return 0; }
