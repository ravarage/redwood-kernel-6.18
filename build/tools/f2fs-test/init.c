#include "nolibc.h"
#define FN 300
static int k; static void say(const char*f,...){ char b[400]; va_list a; int n; va_start(a,f); n=vsnprintf(b,sizeof b,f,a); va_end(a); write(k,b,n); }
#define IOC(d,n,s) (((unsigned)(d)<<30)|((s)<<16)|(0xf5<<8)|(n))
#define ATOMIC_START IOC(0,1,0)
#define ATOMIC_COMMIT IOC(0,2,0)
#define ATOMIC_ABORT IOC(0,5,0)
#define GC IOC(1,6,4)
static unsigned rs=1; static unsigned r(void){ rs=rs*1103515245+12345; return (rs>>8)&0xffffff; }
static unsigned char buf[262144],b2[262144];
static void fill(unsigned id,unsigned gen,long off,unsigned char*b,long n){ for(long i=0;i<n;i++){ unsigned long x=(off+i)/8; b[i]=(unsigned char)((x*2654435761u+id*97+gen*131)>>((((off+i)&7))*3)); } }
static int fsy(int fd){ return syscall(__NR_fsync,fd); }
static long pw(int f,void*b,long n,long o){ return syscall(__NR_pwrite64,f,b,n,o);} static long pr(int f,void*b,long n,long o){ return syscall(__NR_pread64,f,b,n,o);}
/* header of a file: magic,id,gen,size ; body = pattern. a file named fNNN is only replaced by an fsynced temp file (rename), so after a crash it must be one whole generation */
struct h{ unsigned magic,id,gen,size; };
static void name(char*p,const char*t,unsigned id){ snprintf(p,64,"/d/dir%u/%s%u",id%7,t,id);} 
static int mk(unsigned id,unsigned gen,unsigned size,int sync){ char t[64],p[64]; name(t,"t",id); name(p,"f",id); int fd=open(t,O_RDWR|O_CREAT|O_TRUNC,0600); if(fd<0) return -1;
 struct h h={0x52574653,id,gen,size}; pw(fd,&h,sizeof h,0); for(long o=0;o<size;){ long n=size-o; if(n>(long)sizeof buf) n=sizeof buf; if(r()%3==0&&n>5000) n=5000; fill(id,gen,o,buf,n); if(pw(fd,buf,n,sizeof h+o)!=n){ close(fd); return -2;} o+=n; }
 if(sync) fsy(fd); close(fd); syscall(__NR_renameat2,-100,t,-100,p,0); return 0; }
static int ck(unsigned id,unsigned*gen){ char p[64]; name(p,"f",id); int fd=open(p,O_RDONLY); if(fd<0) return 1; struct h h; if(pr(fd,&h,sizeof h,0)!=sizeof h||h.magic!=0x52574653||h.id!=id){ close(fd); return -1; } *gen=h.gen;
 for(long o=0;o<h.size;){ long n=h.size-o; if(n>(long)sizeof buf) n=sizeof buf; fill(id,h.gen,o,buf,n); if(pr(fd,b2,n,sizeof h+o)!=n){ close(fd); return -2;} if(memcmp(buf,b2,n)){ close(fd); return -3;} o+=n; } close(fd); return 0; }
static void atom(unsigned round){ /* like SQLite: a 64 KiB db whose blocks all carry the same number after every commit */
 int fd=open("/d/db",O_RDWR|O_CREAT,0600); static unsigned pg[1024]; if(syscall(__NR_ioctl,fd,ATOMIC_START,0)) { say("F2T atomic start errno %d\n",errno); close(fd); return; }
 for(int i=0;i<16;i++){ for(int j=0;j<1024;j++) pg[j]=round; pw(fd,pg,4096,i*4096L); } int c=r()%5==0? syscall(__NR_ioctl,fd,ATOMIC_ABORT,0):syscall(__NR_ioctl,fd,ATOMIC_COMMIT,0); if(c) say("F2T atomic end errno %d\n",errno); close(fd); }
static int ckdb(unsigned*v){ int fd=open("/d/db",O_RDONLY); if(fd<0) return 1; static unsigned pg[1024]; unsigned f=0; for(int i=0;i<16;i++){ long n=pr(fd,pg,4096,i*4096L); if(n==0&&i==0){close(fd);return 1;} if(n!=4096){close(fd);return -1;} if(!i) f=pg[0]; for(int j=0;j<1024;j++) if(pg[j]!=f){ close(fd); return -2;} } *v=f; close(fd); return 0; }
static int one(unsigned seed,int secs){ rs=seed*7919+1; long t0=time(0); int n=0; while(time(0)-t0<secs){ unsigned id=(seed%4)*(FN/4)+r()%(FN/4); unsigned op=r()%20;
  if(op<10) mk(id,r(),r()%(op<7?40000:900000),1);
  else if(op<12){ char p[64]; name(p,"f",id); unlink(p); }
  else if(op<14){ unsigned g; int c=ck(id,&g); if(c<0) say("F2T LIVE BAD file %u: %d\n",id,c); }
  else if(op==14){ char p[64]; name(p,"s",id); int fd=open(p,O_RDWR|O_CREAT,0600); syscall(__NR_fallocate,fd,r()%2?0:3,(long)(r()%64)*4096,(long)(1+r()%64)*4096); syscall(__NR_ftruncate,fd,(long)(r()%500000)); fsy(fd); close(fd);} 
  else if(op==15){ char p[64]; name(p,"m",id); int fd=open(p,O_RDWR|O_CREAT|O_TRUNC,0600); syscall(__NR_ftruncate,fd,200001L); unsigned char*m=mmap(0,204800,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0); if(m!=MAP_FAILED){ fill(id,1,0,m,200001); syscall(__NR_msync,m,204800,4); int bad=0; if(pr(fd,b2,200001,0)!=200001) bad=1; fill(id,1,0,buf,200001); if(memcmp(buf,b2,200001)) bad=2; if(bad) say("F2T LIVE BAD mmap %u %d\n",id,bad); munmap(m,204800);} close(fd);} 
  else if(op==16){ int fd=open("/d",O_RDONLY); int s=r()%2; syscall(__NR_ioctl,fd,GC,&s); close(fd);} 
  else if(op==17){ char p[64],q[64]; name(p,"f",id); name(q,"l",id); unlink(q); syscall(__NR_symlinkat,p,-100,q);} 
  else if(op==18&&seed%4==0) syscall(__NR_sync);
  else if(seed%4==0){ atom(r()); unsigned v; int c=ckdb(&v); if(c<0) say("F2T LIVE BAD db %d\n",c);} 
  n++; } return n; }
int main(void){ mkdir("/proc",0755); mkdir("/sys",0755); mkdir("/d",0755); mknod("/dev/kmsg",S_IFCHR|0600,makedev(1,11)); mount("proc","/proc","proc",0,0); mount("sysfs","/sys","sysfs",0,0); k=open("/dev/kmsg",O_WRONLY);
 const char*md[]={"virtio_ring","virtio_pci_legacy_dev","virtio_pci_modern_dev","virtio_pci","virtio_blk",0}; for(int i=0;md[i];i++){ char p[64]; snprintf(p,64,"/m/%s.ko",md[i]); int fd=open(p,O_RDONLY); if(fd<0) continue; long r=syscall(__NR_finit_module,fd,"",0); say("F2T insmod %s %ld\n",md[i],r); close(fd);} 
 char b[64]; int f=-1; for(int i=0;i<50&&f<0;i++){ f=open("/sys/block/vda/dev",O_RDONLY); if(f<0) msleep(100);} read(f,b,20); int ma=atoi(b); mknod("/dev/vda",S_IFBLK|0600,makedev(ma,atoi(strchr(b,':')+1)));
 static char op[300]; int of=open("/opt",O_RDONLY); read(of,op,299); int e=mount("/dev/vda","/d","f2fs",0,op); say("F2T mount %d errno %d\n",e,e?errno:0); if(e){ sleep(1); reboot(RB_POWER_OFF);} 
 static char v[4096]; int vf=open("/proc/version",O_RDONLY); read(vf,v,200); say("F2T %s",v);
 unsigned bad=0,good=0,none=0,g; for(unsigned i=0;i<FN;i++){ int c=ck(i,&g); if(c<0){ bad++; say("F2T CRASH BAD file %u: %d\n",i,c);} else if(c) none++; else good++; } int c=ckdb(&g); say("F2T after mount: good=%u none=%u bad=%u db=%d\n",good,none,bad,c);
 for(int i=0;i<7;i++){ snprintf(b,64,"/d/dir%d",i); mkdir(b,0700);} 
 int m=open("/seed",O_RDONLY); b[0]=0; read(m,b,20); unsigned seed=atoi(b);
 int pc0=open("/clean",O_RDONLY)>=0; for(int p=0;p<4;p++) if(!fork()){ int n=one(seed*4+p,pc0?12:60); say("F2T worker %d did %d\n",p,n); _exit(0);} 
 int pc=open("/clean",O_RDONLY); if(pc>=0){ while(waitpid(-1,0,0)>0); int u=umount2("/d",0); say("F2T umount %d errno %d\n",u,u?errno:0); say("F2T CLEAN\n"); sleep(1); reboot(RB_POWER_OFF); }
 sleep(16); say("F2T CUT\n"); msleep(300); int q=open("/proc/sysrq-trigger",O_WRONLY); write(q,"b",1); sleep(5); return 0; }
