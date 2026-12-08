"""Dump every class, function, parameter, struct and enum of one /Script package from a UE4.27 Win64 exe.
Usage: python3 -I dump_votv_reflection.py <VotV-Win64-Shipping.exe> <out.json> [/Script/Package (default /Script/VotV)]"""
import sys,json,struct; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from uht_reflect import Reflect
exe,out=sys.argv[1],sys.argv[2]
pkg=sys.argv[3] if len(sys.argv)>3 else '/Script/VotV'
R=Reflect(exe); p=R.p
cps=R.find_class_params()
classes=[]
for cp in cps:
    r=R.resolve(p.q(cp))
    if r and r[0]=='class' and r[1]==pkg:
        classes.append(R.class_info(cp))
# package fn = OuterFunc shared by class dependency arrays: take DependencySingletonFuncArray[0] of first class
pkgfn=set()
for c in classes:
    cp=int(c['params_va'],16); arr=p.q(cp+24); nd=p.i32(cp+56)
    for k in range(nd): pkgfn.add(p.q(arr+8*k))
types=[]
for st in pkgfn:
    for loc in p.ptrs.get(st,[]):
        q=p.q(loc+24)
        if q and p.cstr(q) and R._looks_struct(loc):
            n=p.i32(loc+56); arr=p.q(loc+48)
            types.append(dict(kind='struct',name=p.cstr(q),size=p.q(loc+32),align=p.i32(loc+40),flags=p.u32(loc+64),
               properties=R.prop_list(arr,n) if n else []))
        q=p.q(loc+16)
        if q and p.cstr(q) and R._looks_enum(loc) and not R._looks_struct(loc):
            n=p.i32(loc+40); arr=p.q(loc+32)
            types.append(dict(kind='enum',name=p.cstr(q),values=[(p.cstr(p.q(arr+16*i)), struct.unpack_from('<q',p.b,p.off(arr+16*i+8))[0]) for i in range(n)]))
json.dump(dict(classes=classes,types=types),open(out,'w'),indent=1,default=str)
print(len(classes),[c['name'] for c in classes],[t['name'] for t in types])
