#!/usr/bin/env python3
"""pack.py <Image> <out.img> [--adbkeys] [--dtb=file]: #57 boot (ramdisk/dtb/recovery_dtbo/cmdline) + new kernel + OS patch level
2026-12 (must match the ROM or vold fails init_user0). --adbkeys appends /adb_keys (host key) as an extra cpio."""
import struct, hashlib, sys
BASE='/home/rava/kernal/out/dsi-noirq-20261209/boot-dsi-57.img'
KEYS='/tmp/claude-1000/s/084825388599/scratchpad/adbkeys.cpio.gz'
b=open(BASE,'rb').read(); assert b[:8]==b'ANDROID!'
ks,ka,rs,ra,ss,sa,ta,ps,hv=struct.unpack_from('<9I',b,8); assert hv==2
rds,rdo,hs,ds=struct.unpack_from('<IQII',b,1632)
al=lambda x:(x+ps-1)//ps*ps; o=ps; p={}
for n,sz in (('kernel',ks),('ramdisk',rs),('second',ss),('recovery_dtbo',rds),('dtb',ds)): p[n]=b[o:o+sz]; o+=al(sz)
p['kernel']=open(sys.argv[1],'rb').read()
if '--adbkeys' in sys.argv: p['ramdisk']+=open(KEYS,'rb').read()
for a in sys.argv[3:]:
    if a.startswith('--dtb='): p['dtb']=open(a[6:],'rb').read()
hdr=bytearray(b[:ps])
struct.pack_into('<I',hdr,8,len(p['kernel'])); struct.pack_into('<I',hdr,16,len(p['ramdisk'])); struct.pack_into('<I',hdr,1648,len(p['dtb']))
struct.pack_into('<Q',hdr,1636,ps+al(len(p['kernel']))+al(len(p['ramdisk']))+al(ss))
v=struct.unpack_from('<I',hdr,44)[0]; struct.pack_into('<I',hdr,44,((v>>11)<<11)|((26<<4)|12))
h=hashlib.sha1()
for n in ('kernel','ramdisk','second','recovery_dtbo','dtb'): h.update(p[n]); h.update(struct.pack('<I',len(p[n])))
hdr[576:608]=h.digest().ljust(32,b'\0'); out=bytearray(hdr)
for n in ('kernel','ramdisk','second','recovery_dtbo','dtb'): out+=p[n]+b'\0'*(al(len(p[n]))-len(p[n]))
assert len(out)<=201326592
open(sys.argv[2],'wb').write(out); print(sys.argv[2], len(out), hashlib.sha256(out).hexdigest()[:16])
