"""Generate a stand-in plugin for a third-party /Script package that cooked VotV content calls.

Unlike gen_stub_module.py (functions only), this one also emits what Blueprint async nodes and objects
need: every class the content imports (with its same-package superclasses), BlueprintAssignable
multicast delegates, Blueprint-visible properties, class-scoped delegate signatures, and CustomThunk
declarations for wildcard parameters. Names, types and flags come from the reflection tables of the
player's own exe; nothing else is taken from the original plugin.

Usage: python3 -I gen_plugin_standin.py <reflection.json> <script_imports.json> <Plugin> <Module> <plugin_dir>
  writes <plugin_dir>/<Plugin>.uplugin, Source/<Module>/<Module>.Build.cs, Public/<Module>Standin.h and,
  only if it does not exist yet, Private/<Module>Standin.cpp with logging stub bodies (hand-maintained after).
"""
import json, os, sys

CPF_Edit, CPF_ConstParm, CPF_BlueprintVisible, CPF_BlueprintReadOnly = 0x1, 0x2, 0x4, 0x10
CPF_Parm, CPF_OutParm, CPF_ReturnParm = 0x80, 0x100, 0x400
CPF_ReferenceParm, CPF_BlueprintAssignable, CPF_UObjectWrapper = 0x8000000, 0x10000000, 0x4000000000000
FUNC_Static, FUNC_BlueprintPure, FUNC_Const = 0x2000, 0x10000000, 0x40000000
FUNC_MulticastDelegate = 0x10000

ACTOR_ROOTS = {'Actor', 'Pawn', 'Character', 'PlayerController', 'Controller', 'Info', 'HUD', 'StaticMeshActor'}
ENGINE_HEADERS = {  # engine superclasses and parameter types that need a full definition
    'BlueprintFunctionLibrary': 'Kismet/BlueprintFunctionLibrary.h',
    'BlueprintAsyncActionBase': 'Kismet/BlueprintAsyncActionBase.h',
    'SoundWaveProcedural': 'Sound/SoundWaveProcedural.h',
    'ActorComponent': 'Components/ActorComponent.h',
    'Actor': 'GameFramework/Actor.h',
    'PlayerController': 'GameFramework/PlayerController.h',
    'LatentActionInfo': 'Engine/LatentActionManager.h',
    'Key': 'InputCoreTypes.h',
    'KeyEvent': 'Input/Events.h',
    'TextureCompressionSettings': 'Engine/Texture.h',
}
# Engine enums: UHT spelling of the C++ type for TEnumAsByte<>.
ENGINE_ENUMS = {'ESearchCase': 'ESearchCase::Type', 'ESearchDir': 'ESearchDir::Type',
                'EInputEvent': 'EInputEvent', 'TextureCompressionSettings': 'TextureCompressionSettings'}
WORDS = ['', '_OneParam', '_TwoParams', '_ThreeParams', '_FourParams', '_FiveParams', '_SixParams',
         '_SevenParams', '_EightParams', '_NineParams']


def short(path):
    return path.split('.', 1)[1] if path and '.' in path else path


class Gen:
    def __init__(self, refl, imports, pkg):
        self.pkg = pkg
        self.api = pkg.upper() + '_API'
        self.types = {t['name']: t for t in refl['types'] if '::' not in t['name']}
        self.cls = {c['name']: c for c in refl['classes']}
        own = {k: v for k, v in imports.get('/Script/' + pkg, {}).items()
               if any(u.startswith('VotV/') for u in v['users'])}
        self.used_fns, self.pkg_delegates, self.need_enums, self.need_structs = {}, {}, [], []
        self.engine_includes, self.fwd = set(), set()
        need = set()
        for k, v in own.items():
            if k.startswith('Default__'):
                need.add(v['class'])
            elif v['class'] in ('Function', 'DelegateFunction') and ':' in k:
                c, f = k.split(':', 1)
                need.add(c)
                if v['class'] == 'Function':
                    self.used_fns.setdefault(c, set()).add(f)
            elif v['class'] == 'Class':
                need.add(k)
            elif v['class'] in ('ScriptStruct', 'Enum'):
                self.need_type(k)
        # closure: same-package superclasses and same-package object types used by what we emit
        todo = list(need)
        while todo:
            c = todo.pop()
            if c not in self.cls:
                continue
            for dep in self.class_deps(self.cls[c]):
                if dep not in need:
                    need.add(dep); todo.append(dep)
        self.classes = self.topo([self.cls[c] for c in need if c in self.cls])
        self.missing = sorted(c for c in need if c not in self.cls)

    def own_pkg(self, path):
        return path and path.startswith('/Script/' + self.pkg + '.')

    def class_deps(self, c):
        out = []
        if self.own_pkg(c['super']):
            out.append(short(c['super']))
        def walk(p):
            if p['gen'] in ('Object', 'Class', 'SoftObject', 'SoftClass'):
                for t in (p.get('type'), p.get('meta')):
                    if self.own_pkg(t):
                        out.append(short(t))
            for k in ('inner', 'key', 'value'):
                if k in p:
                    walk(p[k])
        for f in self.fns(c):
            for p in f['params']:
                walk(p)
        for p in self.props(c):
            walk(p)
        return out

    def topo(self, classes):
        names = {c['name'] for c in classes}
        done, out = set(), []
        def visit(c):
            if c['name'] in done:
                return
            done.add(c['name'])
            s = short(c['super'])
            if self.own_pkg(c['super']) and s in names:
                visit(self.cls[s])
            out.append(c)
        for c in sorted(classes, key=lambda c: c['name']):
            visit(c)
        return out

    def fns(self, c):
        used = self.used_fns.get(c['name'], set())
        return [f for f in c['functions'] if f['name'] in used and not f['name'].endswith('__DelegateSignature')]

    def props(self, c):
        return [p for p in self.clean(c.get('properties', []))
                if p['gen'] == 'InlineMulticastDelegate' or p['flags'] & CPF_BlueprintVisible]

    def is_actor(self, path):
        s = short(path)
        if s in ACTOR_ROOTS:
            return True
        c = self.cls.get(s) if self.own_pkg(path) else None
        return bool(c and self.is_actor(c['super']))

    def ucls(self, path):
        s = short(path)
        if not self.own_pkg(path) and s not in ('Object',):
            self.fwd.add(('A' if self.is_actor(path) else 'U') + s)
        return ('A' if self.is_actor(path) else 'U') + s

    # ---- types
    def ctype(self, p):
        g, t = p['gen'], p.get('type')
        simple = {'Bool': 'bool', 'Int': 'int32', 'Int64': 'int64', 'Float': 'float', 'Double': 'double',
                  'Str': 'FString', 'Name': 'FName', 'Text': 'FText'}
        if g in simple:
            return simple[g]
        if g == 'Byte':
            if t and t != '?':
                if t in ENGINE_ENUMS:
                    self.engine_header(t)
                    return f'TEnumAsByte<{ENGINE_ENUMS[t]}>'
                self.need_type(t)
                return f'TEnumAsByte<{t}>'
            return 'uint8'
        if g == 'Enum':
            self.need_type(t)
            return t
        if g == 'Struct':
            self.need_type(t)
            return 'F' + t
        if g == 'Object':
            if t in (None, '?'):
                return 'UObject*'  # wildcard of a CustomThunk; the thunk reads the real type from the stack
            return self.ucls(t) + '*'
        if g == 'Class':
            meta = p.get('meta')
            if p['flags'] & CPF_UObjectWrapper and meta:
                return f'TSubclassOf<{self.ucls(meta)}>'
            return 'UClass*'
        if g == 'SoftObject':
            return f'TSoftObjectPtr<{self.ucls(t)}>'
        if g == 'SoftClass':
            return f'TSoftClassPtr<{self.ucls(t)}>'
        if g == 'Array':
            return f'TArray<{self.ctype(p["inner"])}>'
        if g == 'Set':
            return f'TSet<{self.ctype(p["inner"])}>'
        if g == 'Map':
            return f'TMap<{self.ctype(p["key"])}, {self.ctype(p["value"])}>'
        if g in ('Delegate', 'InlineMulticastDelegate', 'MulticastDelegate'):
            name = t.replace('__DelegateSignature', '')
            if p.get('signature') and not self.class_scoped(t):
                self.pkg_delegates[name] = p['signature']
            return 'F' + name
        raise ValueError(f'unsupported property {p}')

    def class_scoped(self, sig):
        return any(f['name'] == sig for c in self.classes_all() for f in c['functions'])

    def classes_all(self):
        return self.cls.values()

    def engine_header(self, name):
        if name in ENGINE_HEADERS:
            self.engine_includes.add(ENGINE_HEADERS[name])

    def need_type(self, name):
        if name in self.types:
            t = self.types[name]
            lst = self.need_enums if t['kind'] == 'enum' else self.need_structs
            if t not in lst:
                if t['kind'] == 'struct':
                    for pr in self.clean(t['properties']):
                        self.ctype(pr)
                if t not in lst:
                    lst.append(t)
        else:
            self.engine_header(name)

    @staticmethod
    def clean(props):
        out = []
        for i, p in enumerate(props):
            nxt = props[i + 1] if i + 1 < len(props) else None
            if p['name'] == 'UnderlyingType' and nxt and nxt['gen'] == 'Enum':
                continue
            out.append(p)
        return out

    def param(self, p, for_delegate=False):
        f, t, n = p['flags'], self.ctype(p), p['name']
        if p['gen'] in ('Object', 'Class') and f & CPF_ConstParm and f & CPF_ReferenceParm:
            # `AActor* const&` in the original; by value reads the same argument expression at runtime
            return f'const {t}' + ('' if for_delegate else f' {n}')
        if f & CPF_OutParm:
            if f & CPF_ConstParm:
                return f'const {t}&' + ('' if for_delegate else f' {n}')
            if f & CPF_ReferenceParm and not for_delegate:
                return f'UPARAM(ref) {t}& {n}'
            return f'{t}&' + ('' if for_delegate else f' {n}')
        if f & CPF_ReferenceParm:
            return f'const {t}&' + ('' if for_delegate else f' {n}')
        if f & CPF_ConstParm:
            return f'const {t}' + ('' if for_delegate else f' {n}')
        return t + ('' if for_delegate else f' {n}')

    def split(self, fn):
        ps = self.clean(fn['params'])
        ret = [p for p in ps if p['flags'] & CPF_ReturnParm]
        return [p for p in ps if not p['flags'] & CPF_ReturnParm], (ret[0] if ret else None)

    def delegate_decl(self, name, sig):
        params, ret = self.split(sig)
        n = len(params)
        multi = sig['flags'] & FUNC_MulticastDelegate
        args = ''.join(f', {self.param(p, True)}, {p["name"]}' for p in params)
        if ret:
            word = '_RetVal' + (WORDS[n] if n else '')
            return f'DECLARE_DYNAMIC_DELEGATE{word}({self.ctype(ret)}, F{name}{args});'
        kind = 'DECLARE_DYNAMIC_MULTICAST_DELEGATE' if multi else 'DECLARE_DYNAMIC_DELEGATE'
        return f'{kind}{WORDS[n]}(F{name}{args});'

    def is_wildcard(self, f):
        return any(p['gen'] == 'Object' and p.get('type') in (None, '?') for p in f['params'])

    # ---- output
    @staticmethod
    def zero(t):
        return 'nullptr' if t.endswith('*') else f'{t}()'

    def header(self):
        body = []
        for c in self.classes:
            sup = c['super']
            if not self.own_pkg(sup):
                self.engine_header(short(sup))
            name = self.ucls('/Script/' + self.pkg + '.' + c['name'])
            lines = ['UCLASS(BlueprintType)', f'class {self.api} {name} : public {self.ucls(sup)}',
                     '{', '\tGENERATED_BODY()', '', 'public:']
            sigs = {f['name']: f for f in c['functions'] if f['name'].endswith('__DelegateSignature')}
            used_sigs = set()
            for p in self.props(c):
                if p['gen'] in ('InlineMulticastDelegate', 'Delegate') and p.get('type') in sigs:
                    used_sigs.add(p['type'])
            for f in self.fns(c):
                for p in f['params']:
                    if p['gen'] == 'Delegate' and p.get('type') in sigs:
                        used_sigs.add(p['type'])
            used_sigs |= {k for k in sigs if self.sig_imported(c['name'], k)}
            for s in sorted(used_sigs):
                lines.append('\t' + self.delegate_decl(s.replace('__DelegateSignature', ''), sigs[s]))
            if used_sigs:
                lines.append('')
            for p in self.props(c):
                if p['gen'] == 'InlineMulticastDelegate':
                    lines.append('\tUPROPERTY(BlueprintAssignable)')
                else:
                    spec = (['EditAnywhere'] if p['flags'] & CPF_Edit else []) + \
                           ['BlueprintReadOnly' if p['flags'] & CPF_BlueprintReadOnly else 'BlueprintReadWrite']
                    lines.append(f'\tUPROPERTY({", ".join(spec)}, Category="{self.pkg}")')
                lines.append(f'\t{self.ctype(p)} {p["name"]};\n')
            for f in sorted(self.fns(c), key=lambda f: f['name'].lower()):
                params, ret = self.split(f)
                ff = f['flags']
                spec = ['BlueprintPure' if ff & FUNC_BlueprintPure else 'BlueprintCallable', f'Category="{self.pkg}"']
                if self.is_wildcard(f):
                    spec.append('CustomThunk')
                static = 'static ' if ff & FUNC_Static else ''
                const = ' const' if ff & FUNC_Const else ''
                lines.append(f'\tUFUNCTION({", ".join(spec)})')
                lines.append(f'\t{static}{self.ctype(ret) if ret else "void"} {f["name"]}'
                             f'({", ".join(self.param(p) for p in params)}){const};')
                if self.is_wildcard(f):
                    lines.append(f'\tDECLARE_FUNCTION(exec{f["name"]});')
            if c['name'] in self.extra_members:
                lines.append(self.extra_members[c['name']])
            lines.append('};\n')
            body.append('\n'.join(lines))
        dels, seen = [], set()
        while len(seen) < len(self.pkg_delegates):  # declaring a delegate can pull in more types
            for n, sg in list(self.pkg_delegates.items()):
                if n not in seen:
                    seen.add(n)
                    dels.append(self.delegate_decl(n, sg))
        nstruct = -1
        while nstruct != len(self.need_structs):  # struct members can pull in more structs/enums
            nstruct = len(self.need_structs)
            for st in list(self.need_structs):
                for pr in self.clean(st['properties']):
                    self.ctype(pr)
        types = []
        for e in self.need_enums:
            vals = [v for v in e['values'] if v[0] and not v[0].endswith('_MAX')]
            types.append(f'UENUM(BlueprintType)\nenum class {e["name"]} : uint8\n{{\n' +
                         '\n'.join(f'\t{v[0].split("::")[-1]} = {v[1]},' for v in vals) + '\n};\n')
        for s in self.need_structs:
            lines = ['USTRUCT(BlueprintType)', f'struct {self.api} F{s["name"]}', '{', '\tGENERATED_BODY()', '']
            for p in self.clean(s['properties']):
                init = {'Int': ' = 0', 'Int64': ' = 0', 'Float': ' = 0.f', 'Bool': ' = false', 'Byte': ' = 0',
                        'Double': ' = 0.0'}.get(p['gen'], '')
                if p['gen'] == 'Struct' and p.get('type') in ('Vector', 'Vector2D', 'LinearColor', 'Rotator', 'Vector4', 'Color'):
                    init = '{ForceInit}' if p['type'] != 'Color' else '{ForceInit}'
                if p['gen'] in ('Object',):
                    init = ' = nullptr'
                if p['gen'] == 'Enum':
                    e = self.types.get(p['type'])
                    first = e['values'][0][0].split('::')[-1] if e and e['values'] else None
                    init = f' = {p["type"]}::{first}' if first else ''
                lines.append(f'\tUPROPERTY(EditAnywhere, BlueprintReadWrite, Category="{self.pkg}")')
                lines.append(f'\t{self.ctype(p)} {p["name"]}{init};\n')
            if s['name'] in self.extra_members:
                lines.append(self.extra_members[s['name']])
            lines.append(f'}};  // PC layout: {s["size"]} bytes\n')
            types.append('\n'.join(lines))
        inc = ['#include "CoreMinimal.h"', '#include "UObject/Object.h"', '#include "Engine/EngineTypes.h"']
        inc += [f'#include "{h}"' for h in sorted(self.engine_includes)]
        inc += [f'#include "{h}"' for h in self.extra_members.get('__includes__', [])]
        fwd = sorted(self.fwd - {'UObject', 'AActor', 'APlayerController'} - {c for c in []})
        return '\n'.join([
            f'// Stand-in for /Script/{self.pkg}: only what VotV 0.10.0_2 content imports.',
            '// Generated by tools/reverse/gen_plugin_standin.py from the reflection tables of the player\'s own exe.',
            '// Names, types and flags must match: cooked Blueprints bind to them by name. Bodies are clean-room.',
            '#pragma once', ''] + inc + [f'#include "{self.pkg}Standin.generated.h"', '']
            + [f'class {t};' for t in fwd]
            + [f'class {self.ucls("/Script/" + self.pkg + "." + c["name"])};' for c in self.classes]
            + [''] + types + dels + [''] + body)

    def sig_imported(self, cname, sig):
        return sig in self.imported_sigs.get(cname, set())

    def source(self):
        out = [f'// Bodies for the /Script/{self.pkg} stand-in. Clean-room; generated as logging stubs, then edited by hand.',
               f'#include "{self.pkg}Standin.h"', '#include "Modules/ModuleManager.h"', '',
               f'IMPLEMENT_MODULE(FDefaultModuleImpl, {self.pkg})', f'DEFINE_LOG_CATEGORY_STATIC(Log{self.pkg}Standin, Log, All);', '',
               f'#define STANDIN_TODO(Name) {{ static bool bLogged = false; if (!bLogged) {{ bLogged = true; '
               f'UE_LOG(Log{self.pkg}Standin, Warning, TEXT("TODO(stub) %s"), TEXT(Name)); }} }}', '']
        for c in self.classes:
            cname = self.ucls('/Script/' + self.pkg + '.' + c['name'])
            for f in sorted(self.fns(c), key=lambda f: f['name'].lower()):
                params, ret = self.split(f)
                if self.is_wildcard(f):
                    out.append(f'DEFINE_FUNCTION({cname}::exec{f["name"]})\n{{')
                    out.append('\tStack.MostRecentProperty = nullptr;')
                    out.append(f'\t// TODO(stub): read the wildcard with Stack.StepCompiledIn<FStructProperty>(nullptr)')
                    out.append('\tP_FINISH;')
                    out.append('}\n')
                    continue
                sig = ', '.join(self.param(p).replace('UPARAM(ref) ', '') for p in params)
                rt = self.ctype(ret) if ret else 'void'
                const = ' const' if f['flags'] & FUNC_Const else ''
                out.append(f'{rt} {cname}::{f["name"]}({sig}){const}\n{{')
                out.append(f'\tSTANDIN_TODO("{c["name"]}::{f["name"]}");')
                for p in params:
                    if p['flags'] & CPF_OutParm and not p['flags'] & (CPF_ConstParm | CPF_ReferenceParm):
                        out.append(f'\t{p["name"]} = {self.zero(self.ctype(p))};')
                if ret:
                    out.append(f'\treturn {self.zero(self.ctype(ret))};')
                out.append('}\n')
        return '\n'.join(out)


def main(refl, imports, plugin, module, plugin_dir, deps=''):
    imp = json.load(open(imports))
    g = Gen(json.load(open(refl)), imp, module)
    g.imported_sigs = {}
    for k, v in imp.get('/Script/' + module, {}).items():
        if v['class'] == 'DelegateFunction' and ':' in k and any(u.startswith('VotV/') for u in v['users']):
            c, s = k.split(':', 1)
            g.imported_sigs.setdefault(c, set()).add(s)
    extra = os.path.join(plugin_dir, 'standin_extra.json')  # hand-written non-reflected members, e.g. a TSharedPtr
    g.extra_members = json.load(open(extra)) if os.path.exists(extra) else {}
    hdr = g.header()
    mod = os.path.join(plugin_dir, 'Source', module)
    os.makedirs(os.path.join(mod, 'Public'), exist_ok=True)
    os.makedirs(os.path.join(mod, 'Private'), exist_ok=True)
    open(os.path.join(mod, 'Public', f'{module}Standin.h'), 'w').write(hdr)
    cpp = os.path.join(mod, 'Private', f'{module}Standin.cpp')
    if not os.path.exists(cpp) or os.environ.get('STANDIN_FORCE'):
        open(cpp, 'w').write(g.source())
    dep_list = ['Core', 'CoreUObject', 'Engine'] + [d for d in deps.split(',') if d]
    bcs = os.path.join(mod, f'{module}.Build.cs')
    if not os.path.exists(bcs) or os.environ.get('STANDIN_FORCE'):
        open(bcs, 'w').write(
            f'// Stand-in for the third-party module {module} (see ../../{plugin}.uplugin).\nusing UnrealBuildTool;\n\n'
            f'public class {module} : ModuleRules\n{{\n\tpublic {module}(ReadOnlyTargetRules Target) : base(Target)\n\t{{\n'
            f'\t\tPCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;\n'
            f'\t\tPublicDependencyModuleNames.AddRange(new string[] {{ {", ".join(chr(34) + d + chr(34) for d in dep_list)} }});\n'
            f'\t}}\n}}\n')
    up = os.path.join(plugin_dir, f'{plugin}.uplugin')
    if not os.path.exists(up) or os.environ.get('STANDIN_FORCE'):
        json.dump({'FileVersion': 3, 'Version': 1, 'VersionName': '0.10.0_2-standin.1', 'FriendlyName': f'{plugin} (stand-in)',
                   'Description': f'Clean-room stand-in for the third-party plugin {plugin}: only the /Script/{module} symbols '
                                  'VotV 0.10.0_2 content imports. Replace with the real plugin if you have it.',
                   'Category': 'VotV', 'CreatedBy': 'votv-ios-port', 'CanContainContent': False,
                   'Modules': [{'Name': module, 'Type': 'Runtime', 'LoadingPhase': 'Default'}]},
                  open(up, 'w'), indent='\t')
    print(plugin, 'classes', [c['name'] for c in g.classes], 'enums', [e['name'] for e in g.need_enums],
          'structs', [s['name'] for s in g.need_structs], 'delegates', list(g.pkg_delegates), 'missing', g.missing)


if __name__ == '__main__':
    main(*sys.argv[1:7])
