#!/usr/bin/env python3
"""Self-test for metal_remap.py on a hand-built SPIR-V module (no game data, no spirv-cross)."""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import metal_remap as mr  # noqa: E402


def ins(op, *ops):
    return [((len(ops) + 1) << 16) | op] + list(ops)


def string(s):
    b = s.encode() + b"\0"
    b += b"\0" * (-len(b) % 4)
    return list(struct.unpack("<%dI" % (len(b) // 4), b))


def module():
    w = [mr.SPIRV_MAGIC, 0x10000, 0, 100, 0]
    w += ins(17, 1)                                # OpCapability Shader
    w += ins(14, 0, 1)                             # OpMemoryModel Logical GLSL450
    w += ins(15, 4, 50, *string("main"))           # OpEntryPoint Fragment %50 "main"
    for vid, name in ((20, "View"), (21, "Material_Texture2D_0"), (22, "Material_Texture2D_0Sampler"), (23, "Material")):
        w += ins(mr.OP_NAME, vid, *string(name))
    # Vulkan layout: set 1, bindings deliberately out of order and mixed across kinds.
    for vid, binding in ((20, 0), (21, 3), (22, 4), (23, 1)):
        w += ins(mr.OP_DECORATE, vid, mr.DEC_DESCRIPTOR_SET, 1)
        w += ins(mr.OP_DECORATE, vid, mr.DEC_BINDING, binding)
    w += ins(mr.OP_DECORATE, 10, mr.DEC_BLOCK)
    w += ins(22, 1, 32)                            # OpTypeFloat %1 32
    w += ins(mr.OP_TYPE_STRUCT, 10, 1)             # struct { float }
    w += ins(mr.OP_TYPE_IMAGE, 11, 1, 1, 0, 0, 0, 1, 0)  # 2D sampled image
    w += ins(mr.OP_TYPE_SAMPLER, 12)
    w += ins(mr.OP_TYPE_POINTER, 13, mr.SC_UNIFORM, 10)
    w += ins(mr.OP_TYPE_POINTER, 14, mr.SC_UNIFORM_CONSTANT, 11)
    w += ins(mr.OP_TYPE_POINTER, 15, mr.SC_UNIFORM_CONSTANT, 12)
    w += ins(mr.OP_VARIABLE, 13, 20, mr.SC_UNIFORM)
    w += ins(mr.OP_VARIABLE, 14, 21, mr.SC_UNIFORM_CONSTANT)
    w += ins(mr.OP_VARIABLE, 15, 22, mr.SC_UNIFORM_CONSTANT)
    w += ins(mr.OP_VARIABLE, 13, 23, mr.SC_UNIFORM)
    return w


def atomic_module():
    w = [mr.SPIRV_MAGIC, 0x10000, 0, 100, 0]
    w += ins(17, 1)
    w += ins(14, 0, 1)
    w += ins(15, 5, 50, *string("main"))           # OpEntryPoint GLCompute
    names = ((20, "Params"), (21, "RWCounts"), (22, "RWOut"), (23, "InData"))
    for vid, name in names:
        w += ins(mr.OP_NAME, vid, *string(name))
    for vid, binding in ((20, 0), (21, 1), (22, 2), (23, 3)):
        w += ins(mr.OP_DECORATE, vid, mr.DEC_DESCRIPTOR_SET, 0)
        w += ins(mr.OP_DECORATE, vid, mr.DEC_BINDING, binding)
    w += ins(mr.OP_DECORATE, 10, mr.DEC_BLOCK)
    w += ins(21, 1, 32, 0)                         # OpTypeInt %1 32 unsigned
    w += ins(mr.OP_TYPE_STRUCT, 10, 1)
    w += ins(mr.OP_TYPE_IMAGE, 11, 1, mr.DIM_BUFFER, 0, 0, 0, 2, 33)  # storage texel buffer r32ui
    w += ins(mr.OP_TYPE_IMAGE, 12, 1, mr.DIM_BUFFER, 0, 0, 0, 1, 0)   # sampled texel buffer
    w += ins(mr.OP_TYPE_POINTER, 13, mr.SC_UNIFORM, 10)
    w += ins(mr.OP_TYPE_POINTER, 14, mr.SC_UNIFORM_CONSTANT, 11)
    w += ins(mr.OP_TYPE_POINTER, 15, mr.SC_UNIFORM_CONSTANT, 12)
    w += ins(mr.OP_TYPE_POINTER, 16, mr.SC_STORAGE_BUFFER, 10)
    w += ins(mr.OP_TYPE_POINTER, 17, 5, 1)          # Image storage class pointer to uint
    w += ins(mr.OP_VARIABLE, 13, 20, mr.SC_UNIFORM)
    w += ins(mr.OP_VARIABLE, 14, 21, mr.SC_UNIFORM_CONSTANT)
    w += ins(mr.OP_VARIABLE, 16, 22, mr.SC_STORAGE_BUFFER)
    w += ins(mr.OP_VARIABLE, 15, 23, mr.SC_UNIFORM_CONSTANT)
    w += ins(mr.OP_IMAGE_TEXEL_POINTER, 17, 30, 21, 31, 32)  # atomics on RWCounts
    return w


def main():
    words = module()
    model, res, counts, over, pos = mr.plan(words, vertex_stream_slots=8)
    got = {r["name"]: (r["table"], r["metal_index"]) for r in res}
    assert model == "ps", model
    assert got == {"View": ("buffer", 0), "Material": ("buffer", 1),
                   "Material_Texture2D_0": ("texture", 0), "Material_Texture2D_0Sampler": ("sampler", 0)}, got
    assert counts == {"buffer": 2, "texture": 1, "sampler": 1} and not over
    out = mr.words_of(mr.patched(words, res, pos))
    for r in res:
        assert out[pos[r["id"]]] == r["metal_index"]
    # A texel buffer used with atomics also takes a buffer slot (SPIRV-Cross's atomic alias), at the
    # same index as its texture slot, so that index must be free in both tables.
    model, res, counts, over, pos = mr.plan(atomic_module(), vertex_stream_slots=8)
    got = {r["name"]: (r["table"], r["metal_index"]) for r in res}
    assert model == "cs", model
    assert got == {"Params": ("buffer", 0), "RWCounts": ("texture", 1), "RWOut": ("buffer", 2),
                   "InData": ("texture", 2)}, got
    assert [r["name"] for r in res if r.get("atomic_buffer_alias")] == ["RWCounts"]
    # Argument buffers share one id space per descriptor set, so ids must not repeat across tables.
    model, res, counts, over, pos = mr.plan(module(), vertex_stream_slots=8)
    ids = {r["name"]: r["metal_index"] for r in mr.argument_buffer_ids(res)}
    assert ids == {"View": 0, "Material": 1, "Material_Texture2D_0": 2, "Material_Texture2D_0Sampler": 3}, ids
    print("metal_remap self-test passed")


if __name__ == "__main__":
    main()
