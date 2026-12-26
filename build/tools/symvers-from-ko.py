#!/usr/bin/env python3
"""symvers-from-ko.py <Module.symvers out> <q6_dlkm.ko> <module.ko>...
Module.symvers for building a module without a full vmlinux build: the symbol CRCs are read back from modules that
already load on this kernel (their __versions), plus the exports of q6_dlkm.ko itself. Fails if two modules disagree on
a CRC that is not exported by the Goodix core (which exists in two versions)."""
import os, struct, sys

def sections(path):
    d = open(path, 'rb').read()
    shoff, = struct.unpack_from('<Q', d, 40); n, sx = struct.unpack_from('<HH', d, 60)
    H = [struct.unpack_from('<IIQQQQIIQQ', d, shoff + 64 * i) for i in range(n)]
    st = d[H[sx][4]:H[sx][4] + H[sx][5]]
    names = [st[h[0]:st.index(b'\0', h[0])].decode() for h in H]
    return d, H, names, {m: b'' if h[1] == 8 else d[h[4]:h[4] + h[5]] for m, h in zip(names, H)}

def imports(path):
    s = sections(path)[3]; b = s.get('__versions', b''); v = {}
    for i in range(0, len(b) - 63, 64):
        v[b[i + 8:i + 64].split(b'\0')[0].decode()] = struct.unpack_from('<Q', b, i)[0]
    c = s.get('__version_ext_crcs', b''); names = s.get('__version_ext_names', b'').split(b'\0')
    for i in range(len(c) // 4):
        v[names[i].decode()] = struct.unpack_from('<I', c, 4 * i)[0]
    return v

def exports(path):
    d, H, names, s = sections(path); r = {}
    if not s.get('__kcrctab'):
        return r
    ent = len(s['__ksymtab']) // (len(s['__kcrctab']) // 4)
    for h in H:
        if h[1] != 2:
            continue
        t = d[h[4]:h[4] + h[5]]; g = d[H[h[6]][4]:H[h[6]][4] + H[h[6]][5]]
        for i in range(0, len(t), 24):
            a, _, _, shn, val, _ = struct.unpack_from('<IBBHQQ', t, i)
            x = g[a:g.index(b'\0', a)].decode()
            if x.startswith('__ksymtab_') and 0 < shn < len(names) and names[shn] == '__ksymtab':
                r[x[10:]] = struct.unpack_from('<I', s['__kcrctab'], 4 * (val // ent))[0]
    return r

def main():
    out, q6, mods = sys.argv[1], sys.argv[2], sys.argv[3:]
    crc, owner = {}, {}
    for p in mods:
        for k, c in imports(p).items():
            if crc.setdefault(k, c) != c and not k.startswith('goodix_berlin_'):
                sys.exit(f'{p}: CRC of {k} differs: modules of two different kernels?')
        for k in exports(p):
            owner[k] = os.path.basename(p)[:-3].removeprefix('redwood_')
    for k, c in exports(q6).items():
        if crc.setdefault(k, c) != c:
            sys.exit(f'{q6}: exported CRC of {k} differs')
        owner[k] = 'q6_dlkm'
    with open(out, 'w') as f:
        for k in sorted(crc):
            f.write(f'0x{crc[k]:08x}\t{k}\t{owner.get(k, "vmlinux")}\tEXPORT_SYMBOL_GPL\t\n')
    print(out, len(crc), 'symbols')

if __name__ == '__main__':
    main()
