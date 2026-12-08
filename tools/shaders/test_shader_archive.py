#!/usr/bin/env python3
"""Self-test for shader_archive.py on a synthetic archive (no game data)."""
import os
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shader_archive as sa  # noqa: E402


def arr(fmt, items):
    out = struct.pack("<i", len(items))
    for it in items:
        out += struct.pack(fmt, *it) if isinstance(it, tuple) else it
    return out


def main():
    # Minimal SPIR-V: header + OpCapability Shader (2 words) + OpMemoryModel (3 words), then junk "optional data".
    spv = struct.pack("<5I", sa.SPIRV_MAGIC, 0x10000, 0, 1, 0) + struct.pack("<2I", (2 << 16) | 17, 1) \
        + struct.pack("<3I", (3 << 16) | 14, 0, 1)
    vk_blob = b"HDR!" * 6 + spv + b"\x00\x00\x00\x00TAIL"
    other = b"not a vulkan shader"
    blob = vk_blob + other
    data = struct.pack("<I", 2)
    data += arr("", [b"\x11" * 20])
    data += arr("", [b"\x22" * 20, b"\x33" * 20])
    data += arr("<IIII", [(0, 2, 0, 1)])
    data += arr("<QIIB", [(0, len(vk_blob), len(vk_blob), 3), (len(vk_blob), len(other), len(other), 0)])
    data += arr("<qq", [(0, len(blob))])
    data += arr("<I", [(0,), (1,)])
    data += blob
    a = sa.parse(data)
    assert len(a["shaders"]) == 2 and a["shaders"][0][3] == 3
    code, how = sa.shader_bytes(data, a, 0)
    assert how == "none" and code == vk_blob
    assert sa.find_spirv(code) == spv, "SPIR-V extraction"
    assert sa.find_spirv(other) is None
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "a.ushaderbytecode")
        with open(path, "wb") as f:
            f.write(data)
        assert sa.main(["info", path]) == 0
        assert sa.main(["spirv", path, os.path.join(d, "out")]) == 1  # second shader has no SPIR-V
        assert len(os.listdir(os.path.join(d, "out"))) == 1
    print("shader_archive self-test passed")


if __name__ == "__main__":
    main()
