#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/irq.h>
#include <linux/interrupt.h>
#include <linux/irqdesc.h>
#include <linux/gpio/driver.h>
#include <linux/gpio/machine.h>
#include <linux/input/mt.h>
#include <linux/kthread.h>
#include <linux/delay.h>
#include <linux/unaligned.h>
#include <linux/pm.h>
#include "goodix_berlin.h"
#define TD 0x20000
#define CMD 0x21000
#define FB 0x22000
static u8 fwv[28], ici[256], boot[8], ev[90], fbuf[2048];
static int icl, resets, cfgs, bad_reads, bad_cfg, bad_boot, slow; static bool in_rst;
static int irq; static struct device *gdev; extern const struct dev_pm_ops goodix_berlin_pm_ops;
static void ck(u8 *p, int n){ u16 s=0; int i; for(i=0;i<n-2;i++) s+=p[i]; put_unaligned_le16(s,p+n-2); }
static int rd(void *c,const void *r,size_t rs,void *v,size_t n){ u32 a=*(u32*)r; u8 *src=NULL; size_t m=0;
	if(a==TD){ if(slow) msleep(slow); src=ev; m=sizeof ev; memset(v,0,n); memcpy(v,src,min(n,m)); if(bad_reads>0&&ev[0]){bad_reads--; ((u8*)v)[7]^=0x55;} return 0; }
	if(a==CMD){ u8 *o=v; memset(v,0,n); if(bad_cfg>0){bad_cfg--; o[1]=0x01; return 0;} o[0]=0x80; if(n>1)o[1]=0x80; return 0; }
	if(a==0x10000){ src=boot; m=8; memset(v,0,n); if(bad_boot>0){bad_boot--; return 0;} memcpy(v,src,min(n,m)); return 0; }
	if(a==FB){ memcpy(v,fbuf,n); return 0; }
	if(a==GOODIX_BERLIN_FW_VERSION_INFO_ADDR_D){src=fwv;m=sizeof fwv;} else if(a==GOODIX_BERLIN_IC_INFO_ADDR_D){src=ici;m=icl;}
	memset(v,0,n); if(src) memcpy(v,src,min(n,m)); return 0; }
static int wr(void *c,const void *d,size_t n){ u32 a=*(u32*)d; const u8 *p=(u8*)d+4; n-=4;
	if(a==TD&&n==1) ev[0]=p[0]; else if(a==0x10000&&n==8) memcpy(boot,p,8); else if(a==FB&&n<=2048) memcpy(fbuf,p,n); else if(a==CMD&&n>3&&p[3]==5) cfgs++; return 0; }
static const struct regmap_config rc={.reg_bits=32,.val_bits=8,.read=rd,.write=wr,.max_raw_read=4096,.max_raw_write=4096};
/* reset gpio */
static int gdir(struct gpio_chip *g,unsigned o){return 0;}
static int gset(struct gpio_chip *g,unsigned o,int v){ if(!v&&!in_rst){in_rst=1;resets++;memset(ev,0,sizeof ev);} if(v)in_rst=0; return 0; }
static int gdo(struct gpio_chip *g,unsigned o,int v){return gset(g,o,v);}
static struct gpio_chip gc={.label="rwgpio",.owner=THIS_MODULE,.base=-1,.ngpio=1,.get_direction=gdir,.direction_output=gdo,.set=gset,.can_sleep=true};
/* input listener */
static int cur, dn[10], x[10], y[10], downs, fx, fy, first;
static void iev(struct input_handle *h,unsigned t,unsigned c,int v){ if(t!=EV_ABS) return;
	if(c==ABS_MT_SLOT) cur=v; if(cur<0||cur>9) return;
	if(c==ABS_MT_TRACKING_ID){ dn[cur]=v>=0; if(v>=0){downs++; first=1;} } if(c==ABS_MT_POSITION_X){x[cur]=v; if(first&1)fx=v;} if(c==ABS_MT_POSITION_Y){y[cur]=v; if(first){fy=v;first=0;}} }
static int icon(struct input_handler *H,struct input_dev *d,const struct input_device_id *id){ struct input_handle *h; if(!d->name||!strstr(d->name,"Goodix"))return -ENODEV;
	h=kzalloc(sizeof*h,GFP_KERNEL); h->dev=d;h->handler=H;h->name="rwt"; input_register_handle(h); input_open_device(h); return 0; }
static void idis(struct input_handle *h){input_close_device(h);input_unregister_handle(h);kfree(h);}
static const struct input_device_id ids[]={{.flags=INPUT_DEVICE_ID_MATCH_EVBIT,.evbit={BIT_MASK(EV_ABS)}},{}};
static struct input_handler ih={.event=iev,.connect=icon,.disconnect=idis,.name="rwt",.id_table=ids};
struct pt{int id,x,y;};
static void fire(void){ generic_handle_irq_safe(irq); }
static void frame(const struct pt *p,int n){ int i; u8 *d=ev+8; memset(ev,0,sizeof ev);
	for(i=0;i<n;i++){ d[i*8]=p[i].id<<4; put_unaligned_le16(p[i].x*10,d+i*8+2); put_unaligned_le16(p[i].y*10,d+i*8+4); put_unaligned_le16(10,d+i*8+6);} 
	if(n) ck(d,n*8+2); ev[2]=n; ck(ev,8); ev[0]=0x80; { u16 s=0; for(i=0;i<6;i++) s+=ev[i]; put_unaligned_le16(s,ev+6);} fire(); msleep(9); }
static void req_reset(void){ int i; u16 s=0; memset(ev,0,sizeof ev); ev[0]=0x40; ev[2]=3; for(i=0;i<6;i++) s+=ev[i]; put_unaligned_le16(s,ev+6); fire(); }
static int nd(void){ int i,n=0; for(i=0;i<10;i++) n+=dn[i]; return n; }
static void clean(void){ int i; for(i=0;i<3;i++) frame(NULL,0); downs=0; }
static void res(const char *n,bool ok){ pr_info("RWT %s: %s (down=%d downs=%d resets=%d cfgs=%d)\n",ok?"PASS":"FAIL",n,nd(),downs,resets,cfgs); }
static bool tap(void){ struct pt a={0,500,1200}; int i; bool r; clean(); for(i=0;i<5;i++) frame(&a,1); r=nd()==1&&x[0]==5000&&y[0]==12000; frame(NULL,0); return r&&nd()==0; }
static int run(void *u){ struct pt p[10]; int i,j,r0,c0; bool ok;
	msleep(2500); res("probe, config sent",cfgs>=1); res("tap",tap());
	clean(); p[0]=(struct pt){0,500,1200}; for(i=0;i<8;i++){ frame(p,1); p[0].y+=70; } res("fast flick 70px/frame passes",downs==1); 
	clean(); p[0]=(struct pt){0,500,1200}; frame(p,1); p[0].x+=200; for(i=0;i<6;i++) frame(p,1); res("jumping ghost dropped",downs==0);
	clean(); p[0]=(struct pt){0,447,45}; for(i=0;i<10;i++) frame(p,1); res("top edge ghost dropped",downs==0);
	clean(); p[0]=(struct pt){0,300,10}; for(i=0;i<20;i++){ frame(p,1); p[0].y+=20; } res("notification pull-dn passes, from its start",downs==1&&fy>=100&&fy<=100);
	clean(); for(i=0;i<4;i++) p[i]=(struct pt){i,200+i*200,1500}; r0=resets; for(j=0;j<20;j++){ frame(p,4); for(i=0;i<4;i++) p[i].y+=20; } res("4 finger gesture, no reset",nd()==4&&resets==r0);
	clean(); p[0]=(struct pt){0,500,1200}; for(i=0;i<5;i++) frame(p,1); bad_reads=1; frame(NULL,0); res("lift with one bad read",nd()==0); bad_reads=0;
	clean(); for(i=0;i<5;i++) frame(p,1); req_reset(); msleep(400); res("chip asks for reset: finger lifted",nd()==0); msleep(1500); res("tap after it",tap());
	clean(); for(i=0;i<5;i++) frame(p,1); goodix_berlin_pm_ops.suspend(gdev); res("suspend: finger lifted",nd()==0); goodix_berlin_pm_ops.resume(gdev); msleep(1500); res("tap after resume",tap());
	goodix_berlin_pm_ops.suspend(gdev); bad_cfg=12; c0=cfgs; goodix_berlin_pm_ops.resume(gdev); msleep(3500); res("config upload fails once, sent again",cfgs>c0); bad_cfg=0;
	goodix_berlin_pm_ops.suspend(gdev); bad_boot=3; i=goodix_berlin_pm_ops.resume(gdev); msleep(1500); res("power-on fails once at resume",!i); if(i){ goodix_berlin_pm_ops.suspend(gdev); goodix_berlin_pm_ops.resume(gdev); msleep(1500);} res("tap after it",tap()); bad_boot=0;
	clean(); r0=resets; for(j=0;j<3;j++){ for(i=0;i<6;i++) p[i]=(struct pt){i,150+i*150,900}; for(i=0;i<3;i++) frame(p,6); frame(NULL,0);} msleep(1500); res("ghost burst resets the chip",resets==r0+1&&nd()==0);
	msleep(5500); clean(); r0=resets; for(i=0;i<4;i++) p[i]=(struct pt){i,150+i*200,900}; for(j=0;j<620&&resets==r0;j++) frame(p,4); res("4 frozen contacts reset the chip",resets==r0+1&&nd()==0); msleep(1500); res("tap after it",tap());
	goodix_berlin_pm_ops.suspend(gdev); slow=200; req_reset(); goodix_berlin_pm_ops.resume(gdev); for(i=0;i<5;i++){ msleep(1); } req_reset(); msleep(3000); slow=0; res("reset during config upload: no deadlock",tap());
	pr_info("RWT END\n"); return 0; }
static const struct goodix_berlin_ic_data icd={.fw_version_info_addr=GOODIX_BERLIN_FW_VERSION_INFO_ADDR_D,.ic_info_addr=GOODIX_BERLIN_IC_INFO_ADDR_D,.read_dummy_len=3,.read_prefix_len=8};
static struct gpiod_lookup_table lt={.table={GPIO_LOOKUP("rwgpio",0,"reset",GPIO_ACTIVE_HIGH),{}}};
static int prb(struct platform_device *pd){ struct regmap *m; struct input_id id={.bustype=BUS_SPI}; int e; u8 *q;
	gdev=&pd->dev; memcpy(fwv,"9916R",5); ck(fwv,sizeof fwv);
	q=ici+2+16+10+4+5; put_unaligned_le32(CMD,q); put_unaligned_le32(FB,q+18); put_unaligned_le16(2048,q+22); put_unaligned_le32(TD,q+44); icl=2+16+10+4+5+114+2; put_unaligned_le16(icl,ici); ici[2]=1; put_unaligned_le32(0x63806638,ici+6); ck(ici,icl);
	gc.parent=gdev; e=gpiochip_add_data(&gc,NULL); if(e) return e; lt.dev_id=dev_name(gdev); gpiod_add_lookup_table(&lt);
	irq=irq_alloc_descs(-1,1,1,0); irq_set_chip_and_handler(irq,&dummy_irq_chip,handle_simple_irq); irq_modify_status(irq,IRQ_NOREQUEST|IRQ_NOAUTOEN,0);
	m=devm_regmap_init(gdev,NULL,NULL,&rc); if(IS_ERR(m)) return PTR_ERR(m);
	e=input_register_handler(&ih); if(e) return e; e=goodix_berlin_probe(gdev,irq,&id,m,&icd); pr_info("RWT probe %d\n",e); if(!e) kthread_run(run,NULL,"rwt"); return e; }
static const struct of_device_id om[]={{.compatible="rwtest,chip"},{}};
static struct platform_driver pdv={.probe=prb,.driver={.name="rwt",.of_match_table=om}};
module_platform_driver(pdv); MODULE_LICENSE("GPL");
