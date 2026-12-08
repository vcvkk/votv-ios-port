"""Scan cooked .uasset/.umap headers in a UE4.27 pak and list imports from /Script/* packages.
Output: JSON {package: {object_path: {class, users:[asset,...]}}}  (asset paths only, no content)."""
import json, struct, sys
from collections import defaultdict
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pak11 import Pak, R


def parse_summary(b):
    r = R(b)
    tag = r.u32()
    assert tag == 0x9E2A83C1, hex(tag)
    legacy = r.i32()
    if legacy != -4:
        r.i32()
    ue4 = r.i32(); lic = r.i32()
    if legacy <= -2:
        n = r.i32()
        r.raw(n * 20)
    total_header = r.i32()
    folder = r.fstr()
    flags = r.u32()
    name_count = r.i32(); name_off = r.i32()
    if not (flags & 0x80000000):  # PKG_FilterEditorOnly
        r.fstr()  # LocalizationId
    r.i32(); r.i32()  # gatherable text
    exp_count = r.i32(); exp_off = r.i32()
    imp_count = r.i32(); imp_off = r.i32()
    return dict(ue4=ue4, flags=flags, name_count=name_count, name_off=name_off,
                imp_count=imp_count, imp_off=imp_off, exp_count=exp_count, exp_off=exp_off)


def names(b, s):
    r = R(b, s['name_off'])
    out = []
    for _ in range(s['name_count']):
        out.append(r.fstr())
        r.u32()  # hashes (non-case + case preserving, 2x uint16)
    return out


def imports(b, s, nm):
    r = R(b, s['imp_off'])
    out = []

    def fn():
        i = r.i32(); n = r.i32()
        base = nm[i]
        return base if n == 0 else f'{base}_{n - 1}'
    for _ in range(s['imp_count']):
        cp = fn(); cn = fn(); outer = r.i32(); on = fn()
        out.append((cp, cn, outer, on))
    return out


def full_path(imps, idx):
    parts = []
    while idx < 0:
        cp, cn, outer, on = imps[-idx - 1]
        parts.append(on)
        idx = outer
    parts.reverse()
    return parts


def main(pak_path, out_path):
    p = Pak(pak_path)
    res = defaultdict(dict)
    errs = 0
    count = 0
    for name in sorted(p.files):
        if not name.endswith(('.uasset', '.umap')):
            continue
        try:
            e = p.entry(name)
            b = p.read(name)
            s = parse_summary(b)
            nm = names(b, s)
            imps = imports(b, s, nm)
        except Exception as ex:
            errs += 1
            if errs < 5:
                print('ERR', name, ex, file=sys.stderr)
            continue
        count += 1
        for i, (cp, cn, outer, on) in enumerate(imps):
            path = full_path(imps, -(i + 1))
            if not path or not path[0].startswith('/Script/'):
                continue
            pkg = path[0]
            if len(path) == 1:
                continue
            key = '.'.join(path[1:2]) + (':' + '.'.join(path[2:]) if len(path) > 2 else '')
            ent = res[pkg].setdefault(key, {'class': cn, 'users': []})
            ent['users'].append(name)
    print('parsed', count, 'errors', errs, file=sys.stderr)
    json.dump(res, open(out_path, 'w'), indent=0, sort_keys=True)


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
