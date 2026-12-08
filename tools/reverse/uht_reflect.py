"""Recover UHT reflection data (classes, functions, properties, structs, enums) from a UE4.27
Win64 shipping exe. Only names, types, flags and sizes are read (the interface), no code."""
import json, struct, sys
import capstone
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from pe import PE

GEN = ['Byte', 'Int8', 'Int16', 'Int', 'Int64', 'UInt16', 'UInt32', 'UInt64', 'UnsizedInt', 'UnsizedUInt',
       'Float', 'Double', 'Bool', 'SoftClass', 'WeakObject', 'LazyObject', 'SoftObject', 'Class', 'Object',
       'Interface', 'Name', 'Str', 'Array', 'Map', 'Set', 'Struct', 'Delegate', 'InlineMulticastDelegate',
       'SparseMulticastDelegate', 'Text', 'Enum', 'FieldPath']
NO_OFFSET = {'Bool'}


class Reflect:
    def __init__(self, exe):
        self.p = PE(exe)
        self.p.build_ptr_index()
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        self.md.detail = True
        self.cache = {}
        self.fparams_cache = {}
        # address windows from the section table: code in .text, UHT tables in .rdata/.data
        t, r, d = (self.p.sec('.text'), self.p.sec('.rdata'), self.p.sec('.data'))
        self.code_rng = (t[1], t[1] + t[2])
        self.rdata_rng = (r[1], r[1] + r[2])
        self.tables_rng = (r[1], d[1] + d[2])

    # ---- disassembly helpers
    def leas(self, va, maxins=80, follow=2):
        """Collect (reg, target) for rip-relative lea, following unconditional jmp."""
        p = self.p
        out = []
        o = p.off(va)
        if o is None:
            return out
        for ins in self.md.disasm(p.b[o:o + 1200], va):
            if ins.mnemonic == 'int3':
                break
            if ins.mnemonic == 'jmp' and ins.operands and ins.operands[0].type == capstone.x86.X86_OP_IMM:
                t = ins.operands[0].imm
                if follow and (t < va or t > ins.address + 16):
                    out += self.leas(t, maxins, follow - 1)
                    break
            if ins.mnemonic == 'lea':
                op = ins.operands[1]
                if op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP:
                    out.append((ins.reg_name(ins.operands[0].reg), ins.address + ins.size + op.mem.disp))
            if ins.mnemonic == 'ret':
                break
            maxins -= 1
            if maxins <= 0:
                break
        return out

    def calls(self, va, maxins=80):
        p = self.p
        o = p.off(va)
        out = []
        for ins in self.md.disasm(p.b[o:o + 1200], va):
            if ins.mnemonic in ('ret', 'int3'):
                break
            if ins.mnemonic in ('call', 'jmp') and ins.operands and ins.operands[0].type == capstone.x86.X86_OP_IMM:
                out.append(ins.operands[0].imm)
            maxins -= 1
            if maxins <= 0:
                break
        return out

    # ---- type resolution from a Z_Construct / StaticClass function pointer
    def resolve(self, fn, depth=0):
        if fn in self.cache:
            return self.cache[fn]
        p = self.p
        res = None
        ls = self.leas(fn)
        regs = {}
        for r, t in ls:
            regs.setdefault(r, t)
        # class: GetPrivateStaticClassBody(rcx=L"/Script/Pkg", rdx=L"Name")
        if 'rcx' in regs and 'rdx' in regs:
            pk = p.wstr(regs['rcx'], 80) if p.secname(regs['rcx']) == '.rdata' else None
            nm = p.wstr(regs['rdx'], 120) if p.secname(regs['rdx']) == '.rdata' else None
            if pk and pk.startswith('/Script/') and nm and nm.isidentifier():
                res = ('class', pk, nm)
        if res is None:
            for r, t in ls:
                if not p.is_data(t):
                    continue
                # struct params: NameUTF8 at +24, enum params at +16, function params at +16
                for kind, off in (('struct', 24), ('enum', 16), ('function', 16)):
                    q = p.q(t + off)
                    if q and p.secname(q) == '.rdata':
                        s = p.cstr(q, 200)
                        if s and s.replace('_', 'a').isalnum():
                            if kind == 'struct' and self._looks_struct(t):
                                res = ('struct', s, t); break
                            if kind == 'enum' and self._looks_enum(t):
                                res = ('enum', s, t); break
                            if kind == 'function' and self._looks_func(t):
                                res = ('function', s, t); break
                if res:
                    break
        if res is None and depth < 2:
            for c in self.calls(fn, 12):
                if p.is_text(c):
                    r2 = self.resolve(c, depth + 1)
                    if r2 and r2[0] == 'class':
                        res = r2; break
        self.cache[fn] = res
        return res

    def _looks_struct(self, t):
        p = self.p
        size = p.q(t + 32); align = p.i32(t + 40)
        return size is not None and 0 < size < 1 << 20 and align in (1, 2, 4, 8, 16, 32)

    def _looks_enum(self, t):
        p = self.p
        arr = p.q(t + 32); n = p.i32(t + 40)
        return arr is not None and 0 < n < 5000 and p.is_data(arr)

    def _looks_func(self, t):
        p = self.p
        outer = p.q(t)
        sz = p.q(t + 40); n = p.i32(t + 56)
        return outer and p.is_text(outer) and sz is not None and sz < 1 << 16 and 0 <= n < 200

    def typename(self, fn):
        if not fn:
            return None
        r = self.resolve(fn)
        if not r:
            return '?'
        if r[0] == 'class':
            return f'{r[1]}.{r[2]}'
        return r[1]

    # ---- properties
    def prop(self, va):
        p = self.p
        name = p.cstr(p.q(va))
        flags = p.q(va + 16)
        gen = p.u8(va + 24)
        g = GEN[gen & 0x1f] if (gen & 0x1f) < len(GEN) else f'gen{gen}'
        d = dict(name=name, gen=g, genraw=gen, flags=flags, arraydim=p.i32(va + 32))
        rn = p.q(va + 8)
        if rn:
            d['repnotify'] = p.cstr(rn)
        if g == 'Bool':
            d['elemsize'] = p.u32(va + 36); d['outer_size'] = p.q(va + 40)
            d['native_bool'] = bool(gen & 0x40)
        else:
            d['offset'] = p.i32(va + 36)
            x = p.q(va + 40)
            if g in ('Object', 'WeakObject', 'LazyObject', 'SoftObject', 'Interface', 'Struct', 'Byte', 'Enum',
                     'Delegate', 'InlineMulticastDelegate', 'SparseMulticastDelegate', 'SoftClass'):
                d['type'] = self.typename(x)
                if g in ('Delegate', 'InlineMulticastDelegate', 'SparseMulticastDelegate') and x:
                    r = self.resolve(x)
                    if r and r[0] == 'function':
                        d['signature'] = self.function_params(r[2])
            elif g == 'Class':
                d['meta'] = self.typename(x); d['type'] = self.typename(p.q(va + 48))
            elif g == 'Array':
                d['arrayflags'] = p.u8(va + 40)
        return d

    def prop_list(self, arr, n):
        p = self.p
        props = [self.prop(p.q(arr + 8 * i)) for i in range(n)]
        # fold inner properties (UHT emits inner before Array/Set, key+value before Map)
        out = []
        i = 0
        pending = []
        for pr in props:
            if pr['gen'] in ('Array', 'Set'):
                pr['inner'] = pending.pop() if pending else None
                out += pending; pending = []
                out.append(pr)
            elif pr['gen'] == 'Map':
                k = pending.pop() if pending else None
                v = pending.pop() if pending else None
                pr['key'], pr['value'] = k, v
                out += pending; pending = []
                out.append(pr)
            else:
                pending.append(pr)
        out += pending
        # inner/enum underlying of EnumProperty: UHT emits underlying (Byte etc) before Enum
        fixed = []
        for pr in out:
            fixed.append(pr)
        return fixed

    def function_params(self, t):
        if t in self.fparams_cache:
            return self.fparams_cache[t]
        p = self.p
        d = dict(name=p.cstr(p.q(t + 16)), size=p.q(t + 40), flags=p.u32(t + 64),
                 nprops=p.i32(t + 56))
        own = p.q(t + 24)
        if own:
            d['owning_class'] = p.cstr(own)
        arr = p.q(t + 48)
        d['params'] = self.prop_list(arr, d['nprops']) if arr and d['nprops'] else []
        sup = p.q(t + 8)
        if sup:
            d['super'] = self.typename(sup)
        self.fparams_cache[t] = d
        return d

    # ---- classes
    def find_class_params(self):
        p = self.p
        found = []
        for name, sva, vsize, roff, rsize in p.secs:
            if name not in ('.rdata', '.data'):
                continue
            mv = memoryview(p.b)[roff:roff + (rsize // 8) * 8].cast('Q')
            n = len(mv)
            for i in range(n - 10):
                f = mv[i]
                if not (self.code_rng[0] <= f < self.code_rng[1]):
                    continue
                cfg, cpp = mv[i + 1], mv[i + 2]
                if not (self.tables_rng[0] <= cpp < self.tables_rng[1]):
                    continue
                if cfg and not (self.rdata_rng[0] <= cfg < self.rdata_rng[1]):
                    continue
                va = sva + i * 8
                nd, nf, npr, ni = (p.i32(va + 56), p.i32(va + 60), p.i32(va + 64), p.i32(va + 68))
                if not (0 <= nd < 64 and 0 <= nf < 2000 and 0 <= npr < 2000 and 0 <= ni < 64):
                    continue
                ok = True
                for ptr, cnt in ((mv[i + 3], nd), (mv[i + 4], nf), (mv[i + 5], npr), (mv[i + 6], ni)):
                    if cnt and not (self.tables_rng[0] <= ptr < self.tables_rng[1]):
                        ok = False
                    if not cnt and ptr:
                        ok = False
                if not ok:
                    continue
                if nf:
                    fl = mv[i + 4]
                    nm = p.q(fl + 8)
                    if not (nm and p.cstr(nm)):
                        continue
                found.append(va)
        return found

    def class_info(self, cp):
        p = self.p
        r = self.resolve(p.q(cp))
        if not r or r[0] != 'class':
            return None
        _, pkg, name = r
        d = dict(package=pkg, name=name, params_va=hex(cp))
        # size / flags / super from GetPrivateStaticClassBody call site
        d.update(self.static_class_details(p.q(cp)))
        cfg = p.q(cp + 8)
        if cfg:
            d['config'] = p.cstr(cfg)
        d['class_flags'] = p.u32(cp + 72)
        nf, npr, ni = p.i32(cp + 60), p.i32(cp + 64), p.i32(cp + 68)
        d['functions'] = []
        fl = p.q(cp + 32)
        for k in range(nf):
            cf = p.q(fl + 16 * k); fname = p.cstr(p.q(fl + 16 * k + 8))
            fr = self.resolve(cf)
            if fr and fr[0] == 'function':
                fd = self.function_params(fr[2])
            else:
                fd = dict(name=fname, unresolved=True)
            fd['link_name'] = fname
            d['functions'].append(fd)
        pa = p.q(cp + 40)
        d['properties'] = self.prop_list(pa, npr) if npr else []
        ia = p.q(cp + 48)
        d['interfaces'] = []
        for k in range(ni):
            # FImplementedInterfaceParams { UClass*(*ClassFunc)(); int32 Offset; bool bImplementedByK2; }
            d['interfaces'].append(self.typename(p.q(ia + 16 * k)))
        return d

    def static_class_details(self, fn):
        """Read the immediate stores around GetPrivateStaticClassBody: size, align, flags, super."""
        p = self.p
        out = {}
        o = p.off(fn)
        stores = {}
        r11_lea = {}
        regs = {}
        for ins in self.md.disasm(p.b[o:o + 600], fn):
            if ins.mnemonic in ('ret', 'int3'):
                break
            if ins.mnemonic == 'jmp' and ins.operands[0].type == capstone.x86.X86_OP_IMM and ins.address == fn:
                return self.static_class_details(ins.operands[0].imm)
            if ins.mnemonic == 'lea' and ins.operands[1].type == capstone.x86.X86_OP_MEM and \
                    ins.operands[1].mem.base == capstone.x86.X86_REG_RIP:
                regs[ins.reg_name(ins.operands[0].reg)] = ins.address + ins.size + ins.operands[1].mem.disp
            if ins.mnemonic == 'mov' and ins.operands[0].type == capstone.x86.X86_OP_MEM:
                m = ins.operands[0].mem
                base = ins.reg_name(m.base)
                src = ins.operands[1]
                if base in ('rsp', 'r11'):
                    key = (base, m.disp)
                    if src.type == capstone.x86.X86_OP_IMM:
                        stores[key] = src.imm
                    elif src.type == capstone.x86.X86_OP_REG:
                        stores[key] = regs.get(ins.reg_name(src.reg))
        # normalise r11 = rsp + frame
        frame = None
        for ins in self.md.disasm(p.b[o:o + 16], fn):
            if ins.mnemonic == 'sub' and ins.reg_name(ins.operands[0].reg) == 'rsp':
                frame = ins.operands[1].imm
                break
        def at(rsp_off):
            if ('rsp', rsp_off) in stores:
                return stores[('rsp', rsp_off)]
            if frame is not None and ('r11', rsp_off - frame) in stores:
                return stores[('r11', rsp_off - frame)]
            return None
        out['size'] = at(0x20); out['align'] = at(0x28); out['static_flags'] = at(0x30)
        sup = at(0x60)
        if sup and p.is_text(sup):
            out['super'] = self.typename(sup)
        return out

    def find_structs(self, pkg_prefix_fn):
        pass


def main(exe, out):
    R = Reflect(exe)
    cps = R.find_class_params()
    print('class param candidates', len(cps), file=sys.stderr)
    classes = []
    for cp in cps:
        try:
            d = R.class_info(cp)
        except Exception as ex:
            print('ERR', hex(cp), ex, file=sys.stderr)
            continue
        if d:
            classes.append(d)
    print('classes', len(classes), file=sys.stderr)
    json.dump(classes, open(out, 'w'), indent=1, default=str)


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
