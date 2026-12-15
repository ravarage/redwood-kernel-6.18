"""Minimal parser for `dtc -O dts` output: nodes, properties, phandles, cell lists."""
import re

class Node:
    def __init__(s, name, parent=None):
        s.name, s.parent, s.props, s.children = name, parent, {}, []
    @property
    def path(s):
        if s.parent is None: return '/'
        p = s.parent.path
        return (p if p != '/' else '') + '/' + s.name
    def walk(s):
        yield s
        for c in s.children: yield from c.walk()
    def str(s, k, d=None):
        v = s.props.get(k)
        if v is None: return d
        m = re.findall(r'"((?:[^"\\]|\\.)*)"', v)
        return m[0] if m else v
    def strs(s, k):
        v = s.props.get(k)
        return re.findall(r'"((?:[^"\\]|\\.)*)"', v) if v else []
    def cells(s, k):
        v = s.props.get(k)
        if not v: return []
        out = []
        for grp in re.findall(r'<([^>]*)>', v):
            out += [int(x, 0) for x in grp.split()]
        return out
    @property
    def ok(s):
        return s.str('status', 'okay') in ('okay', 'ok')
    def enabled(s):
        n = s
        while n is not None:
            if not n.ok: return False
            n = n.parent
        return True

_tok = re.compile(r'(/dts-v1/;)|([^\s{};=][^{};=]*?)\s*\{|(\};)|([^\s{};=][^{};=]*?)\s*=\s*((?:"(?:[^"\\]|\\.)*"|<[^>]*>|\[[^\]]*\]|[^;"<\[])*?)\s*;|([^\s{};=][^{};=]*?)\s*;', re.S)

def parse(path):
    text = re.sub(r'/\*.*?\*/', '', open(path).read(), flags=re.S)
    root = cur = None
    for m in _tok.finditer(text):
        if m.group(2) is not None:
            n = Node(m.group(2).strip() if cur else '/', cur)
            if cur is None: root = n
            else: cur.children.append(n)
            cur = n
        elif m.group(3):
            cur = cur.parent
        elif m.group(4) is not None:
            cur.props[m.group(4).strip()] = m.group(5)
        elif m.group(6) is not None and cur is not None:
            cur.props[m.group(6).strip()] = ''
    return root

def index(root):
    return {n.cells('phandle')[0]: n for n in root.walk() if n.cells('phandle')}

if __name__ == '__main__':
    import sys
    r = parse(sys.argv[1]); ph = index(r)
    nodes = list(r.walk())
    print(len(nodes), 'nodes', len(ph), 'phandles')
    t = [n for n in nodes if n.name == 'pinctrl@f100000'][0]
    assert t.cells('gpio-reserved-ranges') == [32, 2, 48, 4, 56, 4], t.cells('gpio-reserved-ranges')
    print('ok')
