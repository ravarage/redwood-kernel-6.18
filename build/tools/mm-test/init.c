/* Memory stress for QEMU: swap to zram, compaction, huge pages, lazy free, mremap, fork and shmem holes at once.
 * Every page holds a value derived from its place and generation and is checked. Prints "MMT END bad=<n>". */
#include "nolibc.h"
#include <linux/falloc.h>
#ifndef MADV_FREE
#define MADV_FREE 8
#endif
#define MADV_HUGEPAGE_ 14
#define MADV_COLD_ 20
#define MADV_PAGEOUT_ 21
#define MADV_COLLAPSE_ 25
#define PG 4096UL
typedef unsigned long u;
#define madvise(a,l,m) syscall(__NR_madvise,a,l,m)
#define mprotect(a,l,m) syscall(__NR_mprotect,a,l,m)
#define ftruncate(f,l) syscall(__NR_ftruncate,f,l)
static int k; static volatile u *sh;	/* shared: 0 errors, 1 stop, 2.. work done per kind */
static void say(const char *f, ...){ char b[600]; va_list a; int n; va_start(a,f); n=vsnprintf(b,sizeof b,f,a); va_end(a); write(k,b,n); }
static void put(const char *f,const char *s){ int d=open(f,O_WRONLY); if(d>=0){ write(d,s,strlen(s)); close(d);} }
static u rs; static u rnd(void){ rs^=rs<<13; rs^=rs>>7; rs^=rs<<17; return rs; }
static void bad(const char*w,u i,u got,u want){ if(__sync_fetch_and_add(&sh[0],1)<20) say("MMT BAD %s page %lu got %lx want %lx\n",w,i,got,want); }
static u val(u id,u i,u g){ return (id<<56)|(g<<32)|(i*2+1); }
static void fill(char*p,u id,u i,u g){ u*q=(u*)(p+i*PG),v=val(id,i,g); q[0]=v; q[100+i%300]=~v; q[511]=v; }
static int same(char*p,u i,u v){ u*q=(u*)(p+i*PG); return q[0]==v&&q[100+i%300]==~v&&q[511]==v; }
static char*map(u n){ char*p=mmap(0,n*PG,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0); if(p==MAP_FAILED){ say("MMT nomem\n"); _exit(0);} return p; }
#define MAPN 256UL
#define N 24576UL	/* 96 MiB a worker */
static unsigned char gen[N];
static void anon(u id,int thp){ char*p=map(N); if(thp) madvise(p,N*PG,MADV_HUGEPAGE_); for(u i=0;i<N;i++) fill(p,id,i,0);
	while(!sh[1]){ u s=rnd()%N,l=1+rnd()%2048,i; if(s+l>N) l=N-s;
		for(i=s;i<s+l;i++) if(!same(p,i,val(id,i,gen[i]))) bad(thp?"thp":"anon",i,*(u*)(p+i*PG),val(id,i,gen[i]));
		switch(rnd()%7){
		case 0: case 1: for(i=s;i<s+l;i++) fill(p,id,i,++gen[i]); break;
		case 2: madvise(p+s*PG,l*PG,MADV_PAGEOUT_); break;
		case 3: madvise(p+s*PG,l*PG,MADV_COLD_); break;
		case 4: { char*q=map(N); if(mremap(p,N*PG,N*PG,MREMAP_MAYMOVE|MREMAP_FIXED,q)==q) p=q; else bad("mremap",0,errno,0); if(thp) madvise(p,N*PG,MADV_HUGEPAGE_); break; }
		case 5: { int c=fork(); if(!c){ for(i=s;i<s+l;i++){ if(!same(p,i,val(id,i,gen[i]))) bad("child",i,*(u*)(p+i*PG),val(id,i,gen[i])); if(i&1) fill(p,id,i,99);} _exit(0);} if(c>0){ for(i=s;i<s+l;i+=3) fill(p,id,i,++gen[i]); waitpid(c,0,0);} break; }
		case 6: if(thp) madvise(p+s*PG,l*PG,MADV_COLLAPSE_); else { mprotect(p+s*PG,l*PG,PROT_READ); mprotect(p+s*PG,l*PG,PROT_READ|PROT_WRITE); } break; }
		__sync_fetch_and_add(&sh[2+thp],l); } }
/* after MADV_FREE a page is either still whole or zero, and what is written later must stay */
static void lazy(u id){ char*p=map(N); for(u g=1;!sh[1];g=(g+1)&0xffff){ u s=rnd()%(N-2048),l=512+rnd()%1536,i; for(i=s;i<s+l;i++) fill(p,id,i,g);
		madvise(p+s*PG,l*PG,MADV_FREE); if(rnd()&1) madvise(p+s*PG,l*PG,MADV_PAGEOUT_); else msleep(rnd()%30);
		for(i=s;i<s+l;i++){ u*q=(u*)(p+i*PG); if(i&1){ q[7]=i^g; if(q[7]!=(i^g)) bad("lazy lost",i,q[7],i^g); } u v=q[0]; if(v&&v!=val(id,i,g)) bad("lazy",i,v,val(id,i,g)); }
		sched_yield(); for(i=s|1;i<s+l;i+=2){ u*q=(u*)(p+i*PG); if(q[7]!=(i^g)) bad("lazy late",i,q[7],i^g); }
		madvise(p+s*PG,l*PG,MADV_DONTNEED); for(i=s;i<s+l;i+=5) if(*(u*)(p+i*PG)) bad("dontneed",i,*(u*)(p+i*PG),0); __sync_fetch_and_add(&sh[4],l); } }
static void shm(u id){ int f=syscall(__NR_memfd_create,"t",0); ftruncate(f,N*PG); char*p=mmap(0,N*PG,PROT_READ|PROT_WRITE,MAP_SHARED,f,0); for(u i=0;i<N;i++) gen[i]=0;
	while(!sh[1]){ u s=rnd()%N,l=1+rnd()%1024,i; if(s+l>N) l=N-s; for(i=s;i<s+l;i++){ u v=gen[i]?val(id,i,gen[i]):0; if(v?!same(p,i,v):*(u*)(p+i*PG)!=0) bad("shmem",i,*(u*)(p+i*PG),v); }
		switch(rnd()%4){ case 0: case 1: for(i=s;i<s+l;i++){ if(!++gen[i]) gen[i]=1; fill(p,id,i,gen[i]); } break;
		case 2: if(!syscall(__NR_fallocate,f,FALLOC_FL_PUNCH_HOLE|FALLOC_FL_KEEP_SIZE,s*PG,l*PG)) memset(gen+s,0,l); break;
		case 3: madvise(p+s*PG,l*PG,MADV_PAGEOUT_); break; } __sync_fetch_and_add(&sh[5],l); } }
/* memory cgroups that come and go like apps do, each leaving cached directory entries behind (list_lru, reused ids) */
static int walk(const char*d,int left){ static char bb[6][4096]; static int dep; int f,n; if(dep>5||left<=0||(f=open(d,O_RDONLY|O_DIRECTORY))<0) return left; char*b=bb[dep++];
	while(left>0&&(n=syscall(__NR_getdents64,f,b,4096))>0) for(int o=0;o<n&&left>0;o+=*(unsigned short*)(b+o+16)){ char*m=b+o+19,p[256]; if(*m=='.') continue; snprintf(p,sizeof p,"%s/%s",d,m); int g=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_PATH); if(g>=0) close(g); left--; if(b[o+18]==4) left=walk(p,left); }
	dep--; close(f); return left; }
static void cgroups(int id){ static const char*d[]={"/sys/devices","/sys/class","/sys/module","/sys/bus","/sys/kernel"}; for(u g=0;!sh[1];g++){ char p[40],q[60]; snprintf(p,sizeof p,"/cg/t%d_%lu",id,g%16); if(mkdir(p,0755)&&errno!=17){ bad("mkdir cgroup",g,errno,0); return; } snprintf(q,sizeof q,"%s/cgroup.procs",p);
		int c=fork(); if(!c){ put(q,"0"); walk(d[rnd()%5],200+rnd()%600); char*m=map(64); for(u i=0;i<64;i++) fill(m,id,i,g&0xff); _exit(0); } if(c>0) waitpid(c,0,0);
		for(int t=0;syscall(__NR_unlinkat,AT_FDCWD,p,AT_REMOVEDIR)&&t<100;t++) msleep(2); __sync_fetch_and_add(&sh[6],1); } }
static void poke(void){ static char b[65536]; for(u n=0;!sh[1];n++){ put("/proc/sys/vm/compact_memory","1"); if(n%8==0) put("/proc/sys/vm/drop_caches","3"); if(n%40==20) put("/sys/kernel/mm/lru_gen/enabled","0"); if(n%40==25) put("/sys/kernel/mm/lru_gen/enabled","7");
		for(int p=1;p<20;p++){ char f[32]; snprintf(f,sizeof f,"/proc/%d/maps",p); int d=open(f,O_RDONLY); if(d>=0){ while(read(d,b,sizeof b)>0); close(d);} } msleep(100); } }
/* a range that is split and joined all the time must never show a gap in /proc/PID/maps */
static u hex(char**s){ u v=0; for(;;(*s)++){ char c=**s; if(c>='0'&&c<='9') v=v*16+c-'0'; else if(c>='a'&&c<='f') v=v*16+c-'a'+10; else return v; } }
static void maps(void){ static char b[65536]; char*a=mmap((void*)0x7000000000UL,MAPN*PG,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0); int c=fork(); if(c<0) return;
	if(!c){ while(!sh[1]){ u s=rnd()%(MAPN-1),l=1+rnd()%(MAPN-s); mprotect(a+s*PG,l*PG,PROT_READ); mprotect(a+s*PG,l*PG,PROT_READ|PROT_WRITE); } _exit(0); }
	char f[32]; snprintf(f,sizeof f,"/proc/%d/maps",c); while(!sh[1]){ int d=open(f,O_RDONLY),n=0,r; if(d<0) break; while(n<(int)sizeof b-200&&(r=read(d,b+n,200))>0) n+=r; close(d); b[n]=0;
		u at=(u)a,end=at+MAPN*PG; for(char*l=b;*l;){ u x=hex(&l); l++; u y=hex(&l); if(y>at&&x<end){ if(x>at) bad("maps gap",(at-(u)a)/PG,x,at); at=y; } l=strchr(l,'\n'); if(!l) break; l++; } if(at<end&&!sh[1]) /* it ends when told to */ bad("maps end",(at-(u)a)/PG,at,end); __sync_fetch_and_add(&sh[7],1);
		snprintf(b,64,"/proc/%d/smaps_rollup",c); if((d=open(b,O_RDONLY))>=0){ if((r=read(d,b,sizeof b))<=0&&!sh[1]) bad("smaps_rollup",0,r,errno); close(d); } }
	waitpid(c,0,0); }
int main(void){ mkdir("/proc",0755); mkdir("/sys",0755); mount("proc","/proc","proc",0,0); mount("sysfs","/sys","sysfs",0,0); mount("dev","/dev","devtmpfs",0,0); mknod("/dev/kmsg",S_IFCHR|0600,makedev(1,11)); k=open("/dev/kmsg",O_WRONLY);
	sh=mmap(0,PG,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
	put("/sys/block/zram0/disksize","1073741824"); static u s[512]; unsigned*h=(unsigned*)((char*)s+1024); h[0]=1; h[1]=1073741824/PG-1; memcpy((char*)s+4086,"SWAPSPACE2",10);
	char mm[16]={0}; int z=open("/sys/block/zram0/dev",O_RDONLY); read(z,mm,15); close(z); char*c=strchr(mm,':'); mknod("/zram0",S_IFBLK|0600,makedev(atoi(mm),c?atoi(c+1):0)); z=open("/zram0",O_RDWR); write(z,s,PG); close(z); int r=syscall(__NR_swapon,"/zram0",0); say("MMT swapon %d errno %d\n",r,r?errno:0);
	mkdir("/cg",0755); if(mount("cg","/cg","cgroup2",0,0)) say("MMT no cgroup2 %d\n",errno); put("/cg/cgroup.subtree_control","+memory"); for(int w=0;w<11;w++) if(!fork()){ rs=0x9e3779b97f4a7c15UL*(w+3); if(w<2) anon(w+1,0); else if(w<4) anon(w+1,1); else if(w<6) lazy(w+1); else if(w<7) shm(w+1); else if(w<9) cgroups(w+1); else if(w<10) maps(); else poke(); _exit(0); }
	for(int i=0;i<SECS;i++) sleep(1);
	sh[1]=1; int st,died=0; while(waitpid(-1,&st,0)>0) if(st) died++;
	sleep(2); /* all is quiet: nothing may stay counted as isolated */
	static char b[8192]; int f=open("/proc/vmstat",O_RDONLY),n=read(f,b,sizeof b-1); if(n>0) b[n]=0; static const char*w[]={"pswpin","pswpout","pglazyfreed","compact_isolated","thp_fault_alloc","thp_split_page","pgmigrate_success","oom_kill",0};
	for(int i=0;w[i];i++){ for(char*l=b;*l;){ char*e=strchr(l,'\n'); if(!e)break; if(!strncmp(l,w[i],strlen(w[i]))&&l[strlen(w[i])]==' ') say("MMT %s\n",strndup(l,e-l)); l=e+1; } }
	static const char*iso[]={"\nnr_isolated_anon ","\nnr_isolated_file "}; for(int i=0;i<2;i++){ char*l=strstr(b,iso[i]); u v=l?(u)atol(l+strlen(iso[i])):0; if(!l||v>1024) bad("isolated",i,v,0); }
	say("MMT pages anon=%lu thp=%lu lazy=%lu shmem=%lu, cgroups %lu, maps %lu\n",sh[2],sh[3],sh[4],sh[5],sh[6],sh[7]); say("MMT END bad=%lu died=%d\n",sh[0],died); sleep(1); reboot(RB_POWER_OFF); return 0; }
