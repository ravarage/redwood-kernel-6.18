#!/usr/bin/env python3
"""Generate redwood hardware docs from the booted device tree + a live read-only dump.

usage: gen_hw.py <live-dump-dir> <out-dir>
  live-dump-dir: fdt.dts (dtc of /sys/firmware/fdt), gpio.txt (debugfs gpio), pinmux-*.txt,
                 regulator_summary.txt, devices.txt (from dump.sh)
"""
import os, re, sys, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dtparse import parse, index

L, OUT = sys.argv[1], sys.argv[2]
os.makedirs(OUT, exist_ok=True)
root = parse(f'{L}/fdt.dts'); PH = index(root); ALL = list(root.walk())

def short(n):
    """readable name of a DT node: label-ish path tail"""
    p = n.path.split('/')
    return '/'.join(p[-2:]) if len(p) > 2 else n.path

# ---------- gpio controllers ----------
tlmm = next(n for n in ALL if n.name == 'pinctrl@f100000')
lpi = next((n for n in ALL if n.name.startswith('lpi_pinctrl@')), None)
pmic_gpio = [n for n in ALL if re.match(r'gpio(s)?@', n.name) and 'gpio-controller' in n.props and 'spmi' in n.path]
ctrl_ph = {tlmm.cells('phandle')[0]: tlmm}
for n in pmic_gpio + ([lpi] if lpi else []):
    if n.cells('phandle'): ctrl_ph[n.cells('phandle')[0]] = n
def pmic_of(n):
    p = n.parent
    return p

# ---------- live state ----------
live = collections.defaultdict(dict)   # ctrl path tail -> gpio -> state
chip = None
for line in open(f'{L}/gpio.txt'):
    m = re.match(r'gpiochip\d+: (\d+) GPIOs, parent: platform/(\S+?),', line)
    if m: chip = m.group(2); continue
    m = re.match(r'\s*gpio(\d+)\s*:\s*(.*)', line)
    if m and chip: live[chip][int(m.group(1))] = ' '.join(m.group(2).split())
    m = re.match(r'\s*ufs_reset\s*:\s*(.*)', line)
    if m and chip: live[chip][175] = ' '.join(m.group(1).split()) + ' (UFS_RESET pad)'
mux = collections.defaultdict(dict)
for f in os.listdir(L):
    if not f.startswith('pinmux-'): continue
    dev = f[7:-4]
    for line in open(f'{L}/{f}'):
        m = re.match(r'pin (\d+) \(([^)]*)\): (.*)', line)
        if m: mux[dev][int(m.group(1))] = m.group(3).strip()

# ---------- DT users of every pin ----------
users = collections.defaultdict(lambda: collections.defaultdict(list))  # ctrl node path -> pin -> [str]
def add(ctrl, pin, s):
    if s not in users[ctrl.path][pin]: users[ctrl.path][pin].append(s)

def gpio_cells(ctrl):
    c = ctrl.cells('#gpio-cells')
    return c[0] if c else 2

# a) foo-gpio(s) properties
for n in ALL:
    if not n.enabled(): continue
    for k in n.props:
        if k in ('gpio-controller', 'phandle', 'interrupt-parent', 'interrupts-extended') or k.endswith('-controller') \
           or k.startswith('pinctrl-') or k.endswith('-supply'): continue
        cs = n.cells(k)
        named = re.search(r'(^|[-,])gpios?$', k)
        # unnamed: e.g. qcom,sn-irq = <&tlmm 41 0>: exactly one controller reference
        if not named and not (cs and cs[0] in ctrl_ph and len(cs) == 1 + gpio_cells(ctrl_ph[cs[0]])): continue
        i = 0
        while i < len(cs):
            c = ctrl_ph.get(cs[i])
            if not c: i += 1; continue
            nc = gpio_cells(c); pin = cs[i + 1] if i + 1 < len(cs) else None
            flags = cs[i + 2] if nc >= 2 and i + 2 < len(cs) else 0
            if pin is not None:
                add(c, pin, f'`{k}` of **{short(n)}**' + (' (active low)' if flags & 1 else ''))
            i += 1 + nc

# b) interrupts routed through a gpio controller
for n in ALL:
    if not n.enabled(): continue
    ie = n.cells('interrupts-extended')
    i = 0
    while i < len(ie):
        c = ctrl_ph.get(ie[i]); tgt = PH.get(ie[i])
        nc = (tgt.cells('#interrupt-cells') or [2])[0] if tgt else 2
        if c is tlmm and i + 1 < len(ie): add(tlmm, ie[i + 1], f'interrupt of **{short(n)}**')
        i += 1 + nc
    ip = n.cells('interrupt-parent')
    if ip and ctrl_ph.get(ip[0]) is tlmm:
        cs = n.cells('interrupts')
        for j in range(0, len(cs), 2): add(tlmm, cs[j], f'interrupt of **{short(n)}**')

# c) pinctrl states: config node -> pins + settings, consumer -> state name
def pins_of(cfg):
    out = []
    for p in cfg.strs('pins'):
        m = re.match(r'gpio(\d+)$', p)
        if m: out.append(int(m.group(1)))
    return out
def settings(cfg):
    s = []
    if cfg.str('function'): s.append('func=' + cfg.str('function'))
    for k in ('bias-pull-up', 'bias-pull-down', 'bias-disable', 'bias-bus-hold', 'output-high', 'output-low', 'input-enable', 'output-enable', 'qcom,drive-strength'):
        if k in cfg.props: s.append(k.replace('bias-', '').replace('qcom,', ''))
    if cfg.cells('drive-strength'): s.append(f'{cfg.cells("drive-strength")[0]}mA')
    if cfg.str('power-source'): s.append('power-source=' + cfg.props['power-source'].strip('<> '))
    return ' '.join(s)
def ctrl_of(cfg):
    n = cfg
    while n is not None and n not in ctrl_ph.values(): n = n.parent
    return n
for n in ALL:
    if not n.enabled(): continue
    names = n.strs('pinctrl-names')
    for k in n.props:
        m = re.match(r'pinctrl-(\d+)$', k)
        if not m: continue
        idx = int(m.group(1)); st = names[idx] if idx < len(names) else k
        for phd in n.cells(k):
            cfg = PH.get(phd)
            if not cfg: continue
            c = ctrl_of(cfg)
            if not c: continue
            for sub in [cfg] + list(cfg.walk())[1:]:
                for pin in pins_of(sub):
                    if c is not tlmm and c is not lpi: pass
                    add(c, pin, f'pinctrl "{st}" of **{short(n)}**: {settings(sub) or "-"}')

# ---------- tables ----------
def tlmm_table():
    rr = tlmm.cells('gpio-reserved-ranges'); reserved = set()
    for a, b in zip(rr[::2], rr[1::2]): reserved |= set(range(a, a + b))
    lv = live['f100000.pinctrl']; mx = mux.get('f100000.pinctrl', {})
    rows, free = [], []
    for g in range(176):
        u = users[tlmm.path].get(g, [])
        m = mx.get(g, '')
        if g in reserved:
            rows.append(f'| {g} | **TZ-reserved** | - | - | owned by TrustZone (secure world); Linux must not touch |'); continue
        st = lv.get(g, '')
        own = '' if (not m or 'UNCLAIMED' in m) else m.replace('|', '/')
        if st == 'egpio':
            rows.append(f'| {g} | **eGPIO** | handed to the low-power island | {"<br>".join(u) or "-"} | controlled by the ADSP/SSC (sensors, audio island), not by Linux |'); continue
        if not u and not own:
            free.append((g, st))
        rows.append(f'| {g} | {own or "-"} | {st or "-"} | {"<br>".join(u) or "-"} | {"" if (u or own) else "**unused**"} |')
    hdr = ['| GPIO | Live owner (pinmux) | Live state (dir level func drive pull) | Device-tree users | Note |', '|---|---|---|---|---|']
    return hdr + rows, free, reserved

def generic_table(ctrl, livekey, muxkey, base=1):
    lv = live.get(livekey, {}); mx = mux.get(muxkey, {}) if muxkey else {}
    rows = ['| Pin | Live owner | Live state | Device-tree users |', '|---|---|---|---|']
    for g in sorted(set(lv) | set(users[ctrl.path])):
        m = mx.get(g - base if muxkey and base else g, '')
        own = '' if (not m or 'UNCLAIMED' in m) else m.replace('|', '/')
        rows.append(f'| {g} | {own or "-"} | {lv.get(g, "-")} | {"<br>".join(users[ctrl.path].get(g, [])) or "-"} |')
    return rows

out = ['# Pin map (generated)', '',
       'Generated by `tools/gen_hw.py` from the device tree the 6.18 kernel booted (`/sys/firmware/fdt`) and a read-only',
       'live dump (debugfs `gpio`, `pinctrl/*/pinmux-pins`) on a running phone. "Live state" is the pin as the kernel left',
       'it at dump time (screen on, USB in): direction, level, mux function (func0 = plain GPIO), drive strength, pull.',
       'TLMM pins run at the 1.8 V I/O level of the SoC unless a pad says otherwise.', '']
rows, free, reserved = tlmm_table()
out += ['## SoC pins (TLMM, `pinctrl@f100000`, GPIO 0-174 + 175 = UFS_RESET)', ''] + rows + ['']
out += ['## Free SoC pins', '', 'No device-tree user and no pinmux owner. Many are still wired on the board (test points,',
        'unpopulated parts, pins the bootloader/modem set up); "free" means only that Linux does not use them.', '',
        '| GPIO | Live state |', '|---|---|'] + [f'| {g} | {s or "-"} |' for g, s in free] + ['']
for c in pmic_gpio:
    p = pmic_of(c); comp = p.str('compatible', p.name)
    key = next((k for k in live if c.name in k and p.name in k), None)
    mk = next((k for k in mux if c.name in k and p.name in k), None)
    out += [f'## PMIC GPIOs: {p.name} ({comp}), `{c.name}`', '', 'PMIC GPIO pads are numbered from 1; `vin-N` selects the pad supply.', ''] + generic_table(c, key, mk) + ['']
if lpi:
    key = next((k for k in live if 'lpi_pinctrl' in k), None); mk = next((k for k in mux if 'lpi_pinctrl' in k), None)
    out += ['## Audio LPI pins (`lpi_pinctrl@33c0000`, owned by the ADSP low-power island)', ''] + generic_table(lpi, key, mk, base=0) + ['']
open(f'{OUT}/PINOUT.md', 'w').write('\n'.join(out) + '\n')

# ---------- power ----------
regs = []
for n in ALL:
    rn = n.str('regulator-name')
    if not rn: continue
    mn = n.cells('regulator-min-microvolt'); mx_ = n.cells('regulator-max-microvolt')
    par = n.parent
    regs.append((rn, n, mn[0] if mn else None, mx_[0] if mx_ else None))
cons = collections.defaultdict(list)
for n in ALL:
    if not n.enabled(): continue
    for k in n.props:
        if k.endswith('-supply'):
            for phd in n.cells(k)[:1]:
                r = PH.get(phd)
                if r is not None: cons[r.path].append(f'{short(n)} `{k[:-7]}`')
pout = ['# Power rails (generated)', '',
        'All rails defined in the booted device tree, with their allowed voltage range and the devices that draw from',
        'them. Live voltages and the live consumer tree follow (debugfs `regulator/regulator_summary`).', '',
        '| Rail | DT node | Min V | Max V | Consumers in DT |', '|---|---|---|---|---|']
for rn, n, mn, mx_ in sorted(regs, key=lambda r: r[0]):
    f = lambda v: f'{v/1e6:.3f}' if v is not None else '-'
    pout.append(f'| {rn} | `{short(n)}` | {f(mn)} | {f(mx_)} | {"<br>".join(cons.get(n.path, [])) or "-"} |')
pout += ['', '## Live regulator tree', '', '```', open(f'{L}/regulator_summary.txt').read().rstrip(), '```']
open(f'{OUT}/POWER.md', 'w').write('\n'.join(pout) + '\n')

# ---------- buses ----------
drv = {}
for line in open(f'{L}/devices.txt'):
    f = line.rstrip('\n').split('|')
    if len(f) >= 6: drv[f[5].rsplit('/', 1)[-1]] = (f[0], f[2], f[3].strip())
def live_drv(n):
    nm = n.name
    if '@' in nm:
        base, addr = nm.split('@', 1)
        for k, v in drv.items():
            if k.startswith(addr.lstrip('0') + '.') or k == f'{addr}.{base}': return v[1]
    return ''
bout = ['# Buses and the devices on them (generated)', '',
        'Serial engines (QUP: I2C/SPI/UART), CCI camera I2C, SPMI PMICs, SLIMbus/SoundWire. Pins come from the',
        'engine\'s default pinctrl state. Addresses are 7-bit I2C addresses or SPI chip selects.', '']
for n in ALL:
    nm = n.name
    if not re.match(r'(i2c|spi|serial|i3c)@', nm) or not n.enabled(): continue
    if 'geniqup' not in n.parent.name and 'qup' not in n.parent.name: continue
    pins = []
    for phd in n.cells('pinctrl-0'):
        cfg = PH.get(phd)
        if cfg:
            for sub in [cfg] + list(cfg.walk())[1:]: pins += pins_of(sub)
    clk = n.cells('clock-frequency') or n.cells('spi-max-frequency')
    bout += [f'## {nm} ({n.str("compatible", "")})', '',
             f'- Pins: {", ".join("GPIO%d" % p for p in sorted(set(pins))) or "-"}' + (f'; bus clock {clk[0]} Hz' if clk else '')]
    kids = [c for c in n.children if c.str('compatible')]
    if kids:
        bout += ['', '| Addr/CS | Device | Compatible | Status | Max SPI Hz |', '|---|---|---|---|---|']
        for c in kids:
            reg = c.cells('reg'); sp = c.cells('spi-max-frequency')
            bout.append(f'| {hex(reg[0]) if reg else "-"} | {c.name} | {", ".join(c.strs("compatible"))} | {c.str("status", "okay")} | {sp[0] if sp else "-"} |')
    bout.append('')
open(f'{OUT}/BUSES.md', 'w').write('\n'.join(bout) + '\n')

# ---------- every live device with its driver ----------
dout = ['# Devices and drivers bound on the running 6.18 kernel (generated from sysfs)', '',
        '| Bus | Device | Driver | Compatible |', '|---|---|---|---|']
for line in open(f'{L}/devices.txt'):
    f = line.rstrip('\n').split('|')
    if len(f) < 6 or not f[2]: continue
    dout.append(f'| {f[0]} | {f[1]} | {f[2]} | {f[3].strip()} |')
open(f'{OUT}/DEVICES.md', 'w').write('\n'.join(dout) + '\n')

# self-check
assert 'goodix,reset-gpio' in open(f'{OUT}/PINOUT.md').read() or 'reset-gpio' in open(f'{OUT}/PINOUT.md').read()
print('pins used', sum(1 for g in range(176) if users[tlmm.path].get(g)), 'free', len(free), 'reserved', len(reserved), 'rails', len(regs))
