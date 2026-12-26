#!/usr/bin/env python3
"""swap-embedded-ko.py <boot-6.18.img> <old.ko> <new.ko> <old build no> <new build no> <out.img>
Replace one embedded module inside a finished 6.18 boot image. Everything else in the Image stays as released; the new
module must have the size of the old one (pad with zeros). Updates the build number and the boot header id."""
import hashlib, struct, sys

src, oldf, newf, n0, n1, out = sys.argv[1:7]
b = bytearray(open(src, 'rb').read()); old = open(oldf, 'rb').read(); new = open(newf, 'rb').read()
assert b[:8] == b'ANDROID!' and len(old) == len(new) and len(n0) == len(n1)
ks, _, rs, _, ss, _, _, ps, hv = struct.unpack_from('<9I', b, 8); assert hv == 2
rds, _, _, ds = struct.unpack_from('<IQII', b, 1632)
off, part = ps, {}
for name, size in (('kernel', ks), ('ramdisk', rs), ('second', ss), ('recovery_dtbo', rds), ('dtb', ds)):
    part[name] = (off, size); off += (size + ps - 1) // ps * ps

def ident():
    h = hashlib.sha1()
    for a, s in part.values():
        h.update(b[a:a + s]); h.update(struct.pack('<I', s))
    return h.digest().ljust(32, b'\0')

assert ident() == bytes(b[576:608]), 'header id of the source image is wrong'
a, s = part['kernel']; k = bytes(b[a:a + s])
assert k.count(old) == 1, 'old module is not in this image exactly once'
k = k.replace(old, new)
v0, v1 = f'#{n0} SMP PREEMPT'.encode(), f'#{n1} SMP PREEMPT'.encode()
assert v0 in k
b[a:a + s] = k.replace(v0, v1); b[576:608] = ident()
open(out, 'wb').write(b); print(out, len(b), hashlib.sha256(b).hexdigest())
