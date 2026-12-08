#!/usr/bin/env python3
"""Vulkan -> Metal resource layout for UE Vulkan SPIR-V shaders, plus MSL output through SPIRV-Cross.

Vulkan shaders address resources as (descriptor set, binding). Metal has three separate argument
tables per stage: buffers, textures and samplers, each starting at 0. This tool:

  1. reads every resource variable of a SPIR-V module (name, set, binding, kind),
  2. gives each one an index in its Metal table (buffers / textures / samplers, in binding order),
  3. writes that index into the module's Binding decorations and runs
     `spirv-cross --msl --msl-decoration-binding`, so the MSL uses exactly these indices,
  4. writes a JSON table per shader: name -> Metal table + index. This table is what the UE side
     needs to fill FMetalCodeHeader and the shader parameter map (steps 4-5 in docs/ios/SHADERS-Metal.md).

Use on the player's own copy of the game; never commit the .spv/.metal/.json outputs (BYOA).

    python3 -I metal_remap.py <dir_with_.spv> <out_dir> [--textures-limit 31] [--argument-buffers-over-limit]

Limits default to Apple's per-stage argument tables on iOS without argument buffers:
31 buffers, 31 textures, 16 samplers. In a vertex shader, Metal shares the buffer table with vertex
streams, so --vertex-stream-slots (default 8) are kept free at the top of the buffer table.
"""
import argparse
import collections
import json
import os
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

SPIRV_MAGIC = 0x07230203

# Opcodes used here (SPIR-V 1.x unified spec).
OP_NAME, OP_DECORATE, OP_ENTRY_POINT = 5, 71, 15
OP_TYPE_IMAGE, OP_TYPE_SAMPLER, OP_TYPE_SAMPLED_IMAGE = 25, 26, 27
OP_TYPE_ARRAY, OP_TYPE_RUNTIME_ARRAY, OP_TYPE_STRUCT, OP_TYPE_POINTER = 28, 29, 30, 32
OP_VARIABLE = 59
OP_IMAGE_TEXEL_POINTER = 60
DEC_BLOCK, DEC_BUFFER_BLOCK, DEC_BINDING, DEC_DESCRIPTOR_SET = 2, 3, 33, 34
SC_UNIFORM_CONSTANT, SC_UNIFORM, SC_STORAGE_BUFFER = 0, 2, 12
DIM_BUFFER = 5
EXEC_MODELS = {0: "vs", 1: "hs", 2: "ds", 3: "gs", 4: "ps", 5: "cs"}

LIMITS = {"buffer": 31, "texture": 31, "sampler": 16}


def words_of(data):
    if len(data) % 4 or len(data) < 20 or struct.unpack_from("<I", data, 0)[0] != SPIRV_MAGIC:
        raise ValueError("not a little-endian SPIR-V module")
    return list(struct.unpack("<%dI" % (len(data) // 4), data))


def instructions(words):
    p = 5
    while p < len(words):
        wc, op = words[p] >> 16, words[p] & 0xFFFF
        if wc == 0:
            raise ValueError("zero-length instruction at word %d" % p)
        yield p, op, words[p + 1:p + wc]
        p += wc


def literal_string(ops):
    raw = struct.pack("<%dI" % len(ops), *ops)
    return raw.split(b"\0", 1)[0].decode("utf-8", "replace")


def scan(words):
    names, decos, binding_pos = {}, collections.defaultdict(dict), {}
    types, ptrs, variables, model = {}, {}, [], None
    texel_ptr_images = set()
    for p, op, ops in instructions(words):
        if op == OP_NAME:
            names[ops[0]] = literal_string(ops[1:])
        elif op == OP_ENTRY_POINT and model is None:
            model = EXEC_MODELS.get(ops[0], "x%d" % ops[0])
        elif op == OP_DECORATE:
            target, dec = ops[0], ops[1]
            decos[target][dec] = ops[2] if len(ops) > 2 else True
            if dec == DEC_BINDING:
                binding_pos[target] = p + 3  # word index of the binding literal
        elif op == OP_TYPE_IMAGE:
            # result, sampled type, dim, depth, arrayed, ms, sampled(1=sampled, 2=storage), format
            types[ops[0]] = ("image", ops[2], ops[6])
        elif op == OP_TYPE_SAMPLER:
            types[ops[0]] = ("sampler",)
        elif op == OP_TYPE_SAMPLED_IMAGE:
            types[ops[0]] = ("sampled_image", ops[1])
        elif op in (OP_TYPE_ARRAY, OP_TYPE_RUNTIME_ARRAY):
            types[ops[0]] = ("array", ops[1])
        elif op == OP_TYPE_STRUCT:
            types[ops[0]] = ("struct",)
        elif op == OP_TYPE_POINTER:
            ptrs[ops[0]] = (ops[1], ops[2])
        elif op == OP_VARIABLE:
            variables.append((ops[1], ops[0], ops[2]))  # id, pointer type, storage class
        elif op == OP_IMAGE_TEXEL_POINTER:
            texel_ptr_images.add(ops[2])  # result type, result, image variable, coordinate, sample
    return names, decos, binding_pos, types, ptrs, variables, model, texel_ptr_images


def classify(type_id, storage, types, decos):
    t = types.get(type_id)
    while t and t[0] == "array":
        type_id = t[1]
        t = types.get(type_id)
    if storage == SC_STORAGE_BUFFER:
        return "buffer", "storage_buffer"
    if storage == SC_UNIFORM:
        if decos[type_id].get(DEC_BUFFER_BLOCK):
            return "buffer", "storage_buffer"
        return "buffer", "uniform_buffer"
    if t is None:
        return None, None
    if t[0] == "sampler":
        return "sampler", "sampler"
    if t[0] == "sampled_image":
        return "combined", "combined_image_sampler"
    if t[0] == "image":
        dim, sampled = t[1], t[2]
        if dim == DIM_BUFFER:
            return "texture", "texel_buffer" if sampled == 1 else "storage_texel_buffer"
        return "texture", "sampled_image" if sampled == 1 else "storage_image"
    return None, None


def plan(words, vertex_stream_slots):
    names, decos, binding_pos, types, ptrs, variables, model, texel_ptr_images = scan(words)
    res = []
    for var_id, ptr_type, storage in variables:
        if storage not in (SC_UNIFORM_CONSTANT, SC_UNIFORM, SC_STORAGE_BUFFER):
            continue
        if var_id not in binding_pos:
            continue
        pointee = ptrs.get(ptr_type, (None, None))[1]
        table, kind = classify(pointee, storage, types, decos)
        if table is None:
            continue
        name = names.get(var_id) or names.get(pointee) or "_%d" % var_id
        r = dict(id=var_id, name=name, kind=kind, table=table,
                 set=decos[var_id].get(DEC_DESCRIPTOR_SET, 0), binding=decos[var_id][DEC_BINDING])
        if kind == "storage_texel_buffer" and var_id in texel_ptr_images:
            # Atomics on a texel buffer: before MSL 3.1 SPIRV-Cross also binds a `device atomic_uint*`
            # alias of it in the buffer table, at the same index as the texture (from the Binding
            # decoration). That index must therefore be free in both tables.
            r["atomic_buffer_alias"] = True
        res.append(r)
    res.sort(key=lambda r: (r["set"], r["binding"], r["id"]))
    nxt = collections.Counter()
    for r in res:
        if r["table"] == "combined":
            raise ValueError("combined image-samplers are not handled (UE Vulkan SM5 uses separate ones)")
        if r.get("atomic_buffer_alias"):
            idx = max(nxt["texture"], nxt["buffer"])
            r["metal_index"] = idx
            nxt["texture"] = nxt["buffer"] = idx + 1
            continue
        r["metal_index"] = nxt[r["table"]]
        nxt[r["table"]] += 1
    limits = dict(LIMITS)
    if model == "vs":
        limits["buffer"] -= vertex_stream_slots
    over = {t: nxt[t] for t in limits if nxt[t] > limits[t]}
    return model, res, dict(nxt), over, binding_pos


def argument_buffer_ids(res):
    """Renumber resources for argument buffers: one [[id(n)]] sequence per descriptor set."""
    per_set = collections.Counter()
    for r in res:
        r["metal_index"] = per_set[r["set"]]
        per_set[r["set"]] += 1
    return res


def patched(words, res, binding_pos):
    w = list(words)
    for r in res:
        w[binding_pos[r["id"]]] = r["metal_index"]
    return struct.pack("<%dI" % len(w), *w)


def convert(path, out_dir, cross, vertex_stream_slots, ab_over_limit):
    base = os.path.splitext(os.path.basename(path))[0]
    with open(path, "rb") as f:
        words = words_of(f.read())
    model, res, counts, over, binding_pos = plan(words, vertex_stream_slots)
    spv = os.path.join(out_dir, base + ".remapped.spv")
    with open(spv, "wb") as f:
        f.write(patched(words, res, binding_pos))
    args = [cross, "--msl", "--msl-ios", "--msl-version", "20100", "--msl-decoration-binding",
            "--msl-texture-buffer-native"]
    used_ab = bool(over) and ab_over_limit
    if used_ab:
        # Inside one argument buffer every member shares a single [[id(n)]] space, so the per-table
        # indices above would collide (buffer 0, texture 0, sampler 0...). Number all resources of a
        # descriptor set in one sequence instead; layout.json then holds argument-buffer ids.
        argument_buffer_ids(res)
        with open(spv, "wb") as f:
            f.write(patched(words, res, binding_pos))
        # Argument buffers lift the 31-entry texture table limit. Past 31 textures per stage this needs
        # Tier 2 argument buffers (A13 and later); TODO(verify) on a device. The SPIRV-Cross 2021 CLI
        # rejects --msl-argument-buffers-tier, so the tier is not passed here.
        args += ["--msl-argument-buffers"]
    args += [spv, "--output", os.path.join(out_dir, base + ".metal")]
    r = subprocess.run(args, capture_output=True, text=True)
    os.remove(spv)
    table = dict(shader=base, stage=model, counts=counts, over_limit=over, argument_buffers=used_ab,
                 resources=[{k: v for k, v in x.items() if k != "id"} for x in res])
    with open(os.path.join(out_dir, base + ".layout.json"), "w") as f:
        json.dump(table, f, indent=1)
    err = (r.stderr or "").strip().splitlines()
    return base, model, r.returncode, (err[-1] if err else ("signal %d" % -r.returncode if r.returncode < 0 else "")), over, used_ab


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src")
    ap.add_argument("out")
    ap.add_argument("--vertex-stream-slots", type=int, default=8)
    ap.add_argument("--argument-buffers-over-limit", action="store_true")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    a = ap.parse_args(argv)
    cross = shutil.which("spirv-cross")
    if not cross:
        print("spirv-cross not found on PATH")
        return 2
    os.makedirs(a.out, exist_ok=True)
    files = sorted(os.path.join(a.src, f) for f in os.listdir(a.src) if f.endswith(".spv"))
    with ThreadPoolExecutor(a.jobs) as ex:
        results = list(ex.map(lambda p: convert(p, a.out, cross, a.vertex_stream_slots, a.argument_buffers_over_limit), files))
    fails = collections.Counter()
    over = collections.Counter()
    ok = 0
    for base, model, rc, err, ov, ab in results:
        for t in ov:
            over[(model, t, "argument buffers" if ab else "plain")] += 1
        if rc == 0:
            ok += 1
        else:
            fails[(model, err[:120])] += 1
    print("shaders %d, MSL ok %d, failed %d" % (len(results), ok, len(results) - ok))
    for (model, err), n in fails.most_common():
        print("  fail %4d %s: %s" % (n, model, err))
    for (model, table, how), n in sorted(over.items()):
        print("  over the %s table limit: %d %s (%s)" % (table, n, model, how))
    return 0 if ok == len(results) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
