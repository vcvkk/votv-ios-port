"""Generate a stand-in module for a third-party /Script package that cooked VotV content calls but
that is not built for iOS (plugin missing or Windows-only). Only the symbols the game's own content
imports are declared, with the exact names, types and flags from the reflection dump. Bodies are
empty stubs that zero their outputs and log once; replace them by hand where behaviour matters.

Usage: python3 -I gen_stub_module.py <reflection.json> <script_imports.json> <Package> <out_module_dir>
  reflection.json   from dump_votv_reflection.py <exe> <out> /Script/<Package>
  out_module_dir    e.g. src/Plugins/VotVPluginStubs/Source/<Package>
"""
import json, os, sys

CPF_ConstParm, CPF_Parm, CPF_OutParm, CPF_ReturnParm, CPF_ReferenceParm = 0x2, 0x80, 0x100, 0x400, 0x8000000
CPF_UObjectWrapper = 0x4000000000000
FUNC_Static, FUNC_BlueprintCallable, FUNC_BlueprintPure = 0x2000, 0x4000000, 0x10000000
FUNC_BlueprintEvent, FUNC_Native = 0x8000000, 0x400
A_CLASSES = {'Actor', 'Pawn', 'Character', 'PlayerController'}
ENGINE_STRUCT_HEADERS = {'ProcMeshTangent': 'ProceduralMeshComponent.h'}


def short(path):
    return path.split('.', 1)[1] if path and '.' in path else path


def ucls(path):
    s = short(path)
    return ('A' if s in A_CLASSES else 'U') + s


class Gen:
    def __init__(self, refl, imports, pkg):
        self.pkg = pkg
        self.api = pkg.upper() + '_API'
        self.types = {t['name']: t for t in refl['types'] if '::' not in t['name']}
        own = {k: v for k, v in imports.get('/Script/' + pkg, {}).items()
               if any(u.startswith('VotV/') for u in v['users'])}
        self.used_fns = {}
        for k, v in own.items():
            if v['class'] == 'Function' and ':' in k:
                c, f = k.split(':', 1)
                self.used_fns.setdefault(c, set()).add(f)
        self.classes = [c for c in refl['classes'] if c['name'] in self.used_fns]
        self.need_enums, self.need_structs, self.delegates = [], [], {}
        self.engine_includes = set()
        self.missing = []

    # ---- types
    def ctype(self, p):
        g, t = p['gen'], p.get('type')
        if g == 'Bool': return 'bool'
        if g == 'Int': return 'int32'
        if g == 'Int64': return 'int64'
        if g == 'Float': return 'float'
        if g == 'Double': return 'double'
        if g == 'Str': return 'FString'
        if g == 'Name': return 'FName'
        if g == 'Text': return 'FText'
        if g == 'Byte':
            if t and t != '?':
                self.need_type(t); return f'TEnumAsByte<{t}>'
            return 'uint8'
        if g == 'Enum':
            self.need_type(t); return t
        if g == 'Struct':
            self.need_type(t); return 'F' + t
        if g == 'Object': return ucls(t) + '*'
        if g == 'Class':
            return f'TSubclassOf<{ucls(p["meta"])}>' if p['flags'] & CPF_UObjectWrapper else 'UClass*'
        if g == 'SoftObject': return f'TSoftObjectPtr<{ucls(t)}>'
        if g == 'SoftClass': return f'TSoftClassPtr<{ucls(t)}>'
        if g == 'Array': return f'TArray<{self.ctype(p["inner"])}>'
        if g == 'Set': return f'TSet<{self.ctype(p["inner"])}>'
        if g == 'Map': return f'TMap<{self.ctype(p["key"])}, {self.ctype(p["value"])}>'
        if g == 'Delegate':
            name = t.replace('__DelegateSignature', '')
            self.delegates[name] = p.get('signature')
            return 'F' + name
        raise ValueError(f'unsupported property {p}')

    def need_type(self, name):
        if name in self.types:
            t = self.types[name]
            lst = self.need_enums if t['kind'] == 'enum' else self.need_structs
            if t not in lst:
                if t['kind'] == 'struct':
                    for pr in self.clean(t['properties']):
                        self.ctype(pr)  # dependencies first
                if t not in lst:
                    lst.append(t)
        elif name in ENGINE_STRUCT_HEADERS:
            self.engine_includes.add(ENGINE_STRUCT_HEADERS[name])

    @staticmethod
    def clean(props):
        # UHT emits an EnumProperty's underlying numeric property right before it; drop it.
        out = []
        for i, p in enumerate(props):
            nxt = props[i + 1] if i + 1 < len(props) else None
            if p['name'] == 'UnderlyingType' and nxt and nxt['gen'] == 'Enum':
                continue
            out.append(p)
        return out

    def param(self, p):
        f, t, n = p['flags'], self.ctype(p), p['name']
        if f & CPF_OutParm:
            if f & CPF_ConstParm: return f'const {t}& {n}'
            if f & CPF_ReferenceParm: return f'UPARAM(ref) {t}& {n}'
            return f'{t}& {n}'
        if f & CPF_ConstParm: return f'const {t} {n}'
        return f'{t} {n}'

    def split(self, fn):
        ps = self.clean(fn['params'])
        ret = [p for p in ps if p['flags'] & CPF_ReturnParm]
        return [p for p in ps if not p['flags'] & CPF_ReturnParm], (ret[0] if ret else None)

    # ---- output
    def header(self):
        body = []
        for c in self.classes:
            fns = [f for f in c['functions'] if f['name'] in self.used_fns[c['name']]]
            sup = short(c['super'])
            lines = ['UCLASS()', f'class {self.api} {ucls(c["package"] + "." + c["name"])} : public {ucls(c["super"])}',
                     '{', '\tGENERATED_BODY()', '', 'public:']
            for f in sorted(fns, key=lambda f: f['name'].lower()):
                params, ret = self.split(f)
                ff = f['flags']
                spec = ['BlueprintPure' if ff & FUNC_BlueprintPure else 'BlueprintCallable', f'Category="{self.pkg}"']
                if any(p['name'] == 'WorldContextObject' for p in params):
                    spec.append('meta=(WorldContext="WorldContextObject")')
                static = 'static ' if ff & FUNC_Static else ''
                lines.append(f'\tUFUNCTION({", ".join(spec)})')
                lines.append(f'\t{static}{self.ctype(ret) if ret else "void"} {f["name"]}({", ".join(self.param(p) for p in params)});')
            lines.append('};\n')
            body.append('\n'.join(lines))
        types = []
        for e in self.need_enums:
            vals = [v for v in e['values'] if v[0] and not v[0].endswith('_MAX')]
            types.append(f'UENUM(BlueprintType)\nenum class {e["name"]} : uint8\n{{\n' +
                         '\n'.join(f'\t{v[0].split("::")[-1]} = {v[1]},' for v in vals) + '\n};\n')
        for s in self.need_structs:
            lines = ['USTRUCT(BlueprintType)', f'struct {self.api} F{s["name"]}', '{', '\tGENERATED_BODY()', '']
            for p in self.clean(s['properties']):
                init = {'Int': ' = 0', 'Int64': ' = 0', 'Float': ' = 0.f', 'Bool': ' = false', 'Byte': ' = 0'}.get(p['gen'], '')
                if p['gen'] == 'Struct' and p.get('type') in ('Vector', 'Vector2D', 'LinearColor', 'Rotator', 'Vector4'):
                    init = '{ForceInit}'
                if p['gen'] == 'Enum':
                    e = self.types.get(p['type'])
                    first = e['values'][0][0].split('::')[-1] if e and e['values'] else None
                    init = f' = {p["type"]}::{first}' if first else ''
                lines.append(f'\tUPROPERTY(EditAnywhere, BlueprintReadWrite, Category="{self.pkg}")')
                lines.append(f'\t{self.ctype(p)} {p["name"]}{init};\n')
            lines.append(f'}};  // PC layout: {s["size"]} bytes\n')
            types.append('\n'.join(lines))
        dels = []
        for name, sig in self.delegates.items():
            ps = self.clean(sig['params']) if sig else []
            n = len(ps)
            word = ['', '_OneParam', '_TwoParams', '_ThreeParams', '_FourParams', '_FiveParams'][n]
            args = ''.join(f', {self.param_type_for_delegate(p)}, {p["name"]}' for p in ps)
            dels.append(f'DECLARE_DYNAMIC_DELEGATE{word}(F{name}{args});')
        inc = ['#include "CoreMinimal.h"', '#include "Kismet/BlueprintFunctionLibrary.h"', '#include "Engine/EngineTypes.h"']
        inc += [f'#include "{h}"' for h in sorted(self.engine_includes)]
        fwd = sorted({ucls(p['type']) for c in self.classes for f in c['functions'] if f['name'] in self.used_fns[c['name']]
                      for p in f['params'] if p['gen'] == 'Object' and p.get('type')} - {'UObject'})
        return ('\n'.join([
            f'// Stand-in for /Script/{self.pkg}: only what VotV 0.10.0_2 content imports.',
            '// Generated by tools/reverse/gen_stub_module.py from the reflection tables of the player\'s own exe.',
            '// Names, types and flags must match: cooked Blueprints bind to them by name.',
            '#pragma once', ''] + inc + [f'#include "{self.pkg}Stubs.generated.h"', '']
            + [f'class {t};' for t in fwd] + [''] + types + dels + [''] + body))

    def param_type_for_delegate(self, p):
        t = self.ctype(p)
        if p['flags'] & CPF_OutParm:
            return f'const {t}&' if p['flags'] & CPF_ConstParm else f'{t}&'
        return t

    def source(self):
        out = [f'// Stub bodies for /Script/{self.pkg}. Generated; replace bodies by hand where behaviour matters.',
               f'#include "{self.pkg}Stubs.h"', '#include "Modules/ModuleManager.h"', '',
               f'IMPLEMENT_MODULE(FDefaultModuleImpl, {self.pkg})', f'DEFINE_LOG_CATEGORY_STATIC(Log{self.pkg}Stub, Log, All);', '']
        for c in self.classes:
            cname = ucls(c['package'] + '.' + c['name'])
            for f in sorted([f for f in c['functions'] if f['name'] in self.used_fns[c['name']]], key=lambda f: f['name'].lower()):
                params, ret = self.split(f)
                sig = ', '.join(self.param(p).replace('UPARAM(ref) ', '') for p in params)
                rt = self.ctype(ret) if ret else 'void'
                out.append(f'{rt} {cname}::{f["name"]}({sig})\n{{')
                out.append(f'\tstatic bool bLogged = false;')
                out.append(f'\tif (!bLogged) {{ bLogged = true; UE_LOG(Log{self.pkg}Stub, Warning, TEXT("TODO(stub) {c["name"]}::{f["name"]}")); }}')
                for p in params:
                    if p['flags'] & CPF_OutParm and not p['flags'] & (CPF_ConstParm | CPF_ReferenceParm):
                        out.append(f'\t{p["name"]} = {self.ctype(p)}();')
                if ret:
                    out.append(f'\treturn {self.ctype(ret)}();')
                out.append('}\n')
        return '\n'.join(out)


def main(refl, imports, pkg, outdir):
    g = Gen(json.load(open(refl)), json.load(open(imports)), pkg)
    hdr = g.header()
    src = g.source()
    os.makedirs(os.path.join(outdir, 'Public'), exist_ok=True)
    os.makedirs(os.path.join(outdir, 'Private'), exist_ok=True)
    open(os.path.join(outdir, 'Public', f'{pkg}Stubs.h'), 'w').write(hdr)
    open(os.path.join(outdir, 'Private', f'{pkg}Stubs.cpp'), 'w').write(src)
    print(pkg, 'classes', [c['name'] for c in g.classes], 'enums', [e['name'] for e in g.need_enums],
          'structs', [s['name'] for s in g.need_structs], 'delegates', list(g.delegates))


if __name__ == '__main__':
    main(*sys.argv[1:5])
