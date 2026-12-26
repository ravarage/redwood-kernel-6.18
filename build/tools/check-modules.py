#!/usr/bin/env python3
"""check-modules.py [--partial] <Module.symvers of the new kernel> <module.ko>...
Would the new kernel load these modules? Compares the symbol CRCs each one wants with the kernel's (and with the
exports of the other modules given). Pass the whole set the phone uses: ROM modules, with the embedded ones instead of
the ROM's file of the same name. --partial: only some of the set is given, so look at the symbols of the kernel itself
and ignore those that come from other modules. Exit code 1 if any would be refused."""
import os, runpy, sys

def main():
    sys.argv, args = ['symvers-from-ko.py'], sys.argv[1:]
    lib = runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'symvers-from-ko.py'), run_name='lib')
    partial = args[0] == '--partial'
    args = args[partial:]
    kernel, given, bad = {}, {}, {}
    for line in open(args[0]):
        crc, name, owner = line.rstrip('\n').split('\t')[:3]
        kernel[name] = int(crc, 16), owner
    mods = {os.path.basename(m): m for m in args[1:]}
    for m, p in mods.items():
        for n, c in lib['exports'](p).items():
            given[n] = c, m
    total = 0
    for m, p in mods.items():
        for n, c in lib['imports'](p).items():
            total += 1
            have = given.get(n) or kernel.get(n)       # a module in the set wins over an in-tree one with the same export
            if partial and n not in given and (not have or have[1] != 'vmlinux'):
                continue
            if not have:
                bad.setdefault(m, []).append(f'{n} (missing)')
            elif have[0] != c:
                bad.setdefault(m, []).append(f'{n} ({have[1]})')
    print(f'{len(mods)} modules, {total} symbols, {len(bad)} would be refused')
    for m, b in sorted(bad.items()):
        print(f'  {m}: {len(b)}: ' + ', '.join(b[:12]))
    return bool(bad)

if __name__ == '__main__':
    sys.exit(main())
