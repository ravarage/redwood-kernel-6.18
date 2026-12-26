#!/usr/bin/env python3
"""pack-boot.py <template boot.img> <Image> <out.img>: the template (header v2) with another kernel. Everything else
(cmdline, ramdisk, recovery DTBO, DTB, OS patch level) stays byte for byte the same; checked after writing."""
import hashlib, struct, sys

PARTS = 'kernel', 'ramdisk', 'second', 'recovery_dtbo', 'dtb'

def load(b):
    assert b[:8] == b'ANDROID!' and struct.unpack_from('<I', b, 40)[0] == 2, 'not a boot image with header v2'
    page = struct.unpack_from('<I', b, 36)[0]
    size = [struct.unpack_from('<I', b, o)[0] for o in (8, 16, 24, 1632, 1648)]
    at, p = page, {}
    for name, n in zip(PARTS, size):
        p[name] = b[at:at + n]
        assert len(p[name]) == n, f'{name}: image too short'
        at += -(-n // page) * page
    return bytearray(b[:page]), page, p

def main():
    template, image, out = sys.argv[1:]
    h, page, p = load(open(template, 'rb').read())
    old = {k: v for k, v in p.items() if k != 'kernel'}
    p['kernel'] = open(image, 'rb').read()
    assert p['kernel'][56:60] == b'ARMd', 'not an arm64 Image'
    pad = lambda n: -(-n // page) * page
    struct.pack_into('<I', h, 8, len(p['kernel']))
    if p['recovery_dtbo']:
        struct.pack_into('<Q', h, 1636, page + sum(pad(len(p[k])) for k in PARTS[:3]))
    sha = hashlib.sha1()
    for k in PARTS:
        sha.update(p[k] + struct.pack('<I', len(p[k])))
    h[576:608] = sha.digest().ljust(32, b'\0')
    b = bytes(h) + b''.join(p[k].ljust(pad(len(p[k])), b'\0') for k in PARTS)
    assert len(b) <= 201326592, 'larger than the boot partition'
    h2, _, q = load(b)
    assert q == p and all(q[k] == old[k] for k in old) and h2[44:576] == h[44:576]
    open(out, 'wb').write(b)
    print(f'{out}: {len(b)} bytes, sha256 {hashlib.sha256(b).hexdigest()}')

if __name__ == '__main__':
    main()
