#!/usr/bin/env python3
"""Read a UE 4.25-4.27 shader code archive (*.ushaderbytecode) and dump its shaders.

Use on the player's OWN copy of the game, on their own machine. Never commit the output:
the shaders are part of the game's content (BYOA).

    python3 -I shader_archive.py info  <ShaderArchive-VotV-SF_VULKAN_SM5.ushaderbytecode>
    python3 -I shader_archive.py dump  <archive> <out_dir>          # one .bin per shader, decompressed
    python3 -I shader_archive.py spirv <archive> <out_dir>          # only the SPIR-V part, as .spv
    python3 -I shader_archive.py msl   <archive> <out_dir>          # .spv -> .metal via spirv-cross (PATH)

Layout (from the engine's FSerializedShaderArchive, 4.25+; TODO(verify) against the real file):
    uint32 version (2)
    TArray<FSHAHash> ShaderMapHashes        int32 count + count*20 bytes
    TArray<FSHAHash> ShaderHashes           int32 count + count*20 bytes
    TArray<FShaderMapEntry>  {uint32 ShaderIndicesOffset, NumShaders, FirstPreloadIndex, NumPreloadEntries}
    TArray<FShaderCodeEntry> {uint64 Offset, uint32 Size, uint32 UncompressedSize, uint8 Frequency}
    TArray<FFileCachePreloadEntry> {int64 Offset, int64 Size}
    TArray<uint32> ShaderIndices
    code blob; ShaderCodeEntry.Offset is relative to the start of the blob.
A shader whose Size != UncompressedSize is compressed. 4.27 uses LZ4 for shader code by default
(needs the 'lz4' Python package); Oodle or zlib archives are reported, not decompressed.

The decompressed Vulkan shader is "FVulkanShaderHeader + SPIR-V + optional data". Instead of parsing
the header (its layout changes between engine versions), the SPIR-V part is found by its magic
0x07230203 at any byte offset; its length is the int32 word count in front of it (TArray<uint32>),
or, if that does not fit, the end of the SPIR-V instruction stream.
Checked on VotV 0.10.0_2: the archive layout matches, every shader is LZ4, and every module found
this way passes spirv-val.
"""
import os
import shutil
import struct
import subprocess
import sys

SPIRV_MAGIC = 0x07230203
FREQ = {0: "vs", 1: "hs", 2: "ds", 3: "ps", 4: "gs", 5: "cs"}


class Reader:
    def __init__(self, data):
        self.d = data
        self.p = 0

    def take(self, fmt):
        n = struct.calcsize(fmt)
        if self.p + n > len(self.d):
            raise ValueError("archive truncated at offset %d" % self.p)
        v = struct.unpack_from(fmt, self.d, self.p)
        self.p += n
        return v

    def count(self, elem_size):
        (n,) = self.take("<i")
        if n < 0 or self.p + n * elem_size > len(self.d):
            raise ValueError("bad array count %d at offset %d" % (n, self.p - 4))
        return n


def parse(data):
    r = Reader(data)
    (version,) = r.take("<I")
    if version != 2:
        raise ValueError("unexpected archive version %d (expected 2 for UE 4.25-4.27)" % version)
    a = {"version": version}
    n = r.count(20)
    a["shadermap_hashes"] = [data[r.p + i * 20:r.p + i * 20 + 20].hex() for i in range(n)]
    r.p += n * 20
    n = r.count(20)
    a["shader_hashes"] = [data[r.p + i * 20:r.p + i * 20 + 20].hex() for i in range(n)]
    r.p += n * 20
    n = r.count(16)
    a["shadermaps"] = [r.take("<IIII") for _ in range(n)]
    n = r.count(17)
    a["shaders"] = [r.take("<QIIB") for _ in range(n)]
    n = r.count(16)
    a["preload"] = [r.take("<qq") for _ in range(n)]
    n = r.count(4)
    a["indices"] = list(r.take("<%dI" % n)) if n else []
    a["blob_start"] = r.p
    if len(a["shader_hashes"]) != len(a["shaders"]):
        raise ValueError("shader hash count does not match shader entry count")
    if len(a["shadermap_hashes"]) != len(a["shadermaps"]):
        raise ValueError("shader map hash count does not match shader map entry count")
    return a


def shader_bytes(data, a, i):
    off, size, usize, _freq = a["shaders"][i]
    start = a["blob_start"] + off
    raw = data[start:start + size]
    if len(raw) != size:
        raise ValueError("shader %d runs past the end of the file" % i)
    if size == usize:
        return raw, "none"
    try:
        import lz4.block  # optional dependency, only needed for compressed archives
    except ImportError:
        return None, "lz4 (install the 'lz4' package)"
    try:
        return lz4.block.decompress(raw, uncompressed_size=usize), "lz4"
    except Exception:
        return None, "not lz4 (Oodle or zlib?)"


def find_spirv(code):
    """Return the SPIR-V module inside a Vulkan shader blob, or None.

    The header in front of the SPIR-V has no fixed alignment (on VotV 0.10.0_2 the module starts
    at every offset mod 4), so the magic is searched byte by byte.
    """
    magic = struct.pack("<I", SPIRV_MAGIC)
    start = code.find(magic)
    # UE serializes the module as TArray<uint32>: an int32 word count sits right before the magic.
    # Trust it when it fits; walking the instruction stream would run into the data after the module
    # (on VotV 0.10.0_2 a second copy of the module follows the first).
    if start >= 4:
        words = struct.unpack_from("<i", code, start - 4)[0]
        if 5 < words and start + words * 4 <= len(code):
            return code[start:start + words * 4]
    while start >= 0 and start + 20 <= len(code):
        p = start + 20  # 5-word header: magic, version, generator, bound, schema
        while p + 4 <= len(code):
            wc = struct.unpack_from("<I", code, p)[0] >> 16
            if wc == 0 or p + wc * 4 > len(code):
                break
            p += wc * 4
        if p > start + 20:
            return code[start:p]
        start = code.find(magic, start + 1)
    return None


def name(a, i):
    return "%05d_%s_%s" % (i, FREQ.get(a["shaders"][i][3], "f%d" % a["shaders"][i][3]), a["shader_hashes"][i][:16])


def main(argv):
    if len(argv) < 2 or argv[0] not in ("info", "dump", "spirv", "msl"):
        print(__doc__)
        return 2
    with open(argv[1], "rb") as f:
        data = f.read()
    a = parse(data)
    if argv[0] == "info":
        freqs = {}
        compressed = sum(1 for s in a["shaders"] if s[1] != s[2])
        for s in a["shaders"]:
            freqs[FREQ.get(s[3], str(s[3]))] = freqs.get(FREQ.get(s[3], str(s[3])), 0) + 1
        print("version %d, %d shader maps, %d shaders (%d compressed), %d preload entries"
              % (a["version"], len(a["shadermaps"]), len(a["shaders"]), compressed, len(a["preload"])))
        print("by stage:", ", ".join("%s=%d" % kv for kv in sorted(freqs.items())))
        return 0
    out = argv[2] if len(argv) > 2 else None
    if not out:
        print("missing <out_dir>")
        return 2
    os.makedirs(out, exist_ok=True)
    cross = shutil.which("spirv-cross") if argv[0] == "msl" else None
    if argv[0] == "msl" and not cross:
        print("spirv-cross not found on PATH (https://github.com/KhronosGroup/SPIRV-Cross)")
        return 2
    ok = fail = 0
    for i in range(len(a["shaders"])):
        code, how = shader_bytes(data, a, i)
        if code is None:
            print("skip %s: compression %s" % (name(a, i), how))
            fail += 1
            continue
        if argv[0] == "dump":
            with open(os.path.join(out, name(a, i) + ".bin"), "wb") as f:
                f.write(code)
            ok += 1
            continue
        spv = find_spirv(code)
        if spv is None:
            print("skip %s: no SPIR-V inside" % name(a, i))
            fail += 1
            continue
        spv_path = os.path.join(out, name(a, i) + ".spv")
        with open(spv_path, "wb") as f:
            f.write(spv)
        if argv[0] == "msl":
            # Metal 2.1 / iOS: what UE 4.27's MetalMRT targets on A12+.
            res = subprocess.run([cross, "--msl", "--msl-version", "20100", "--msl-ios", spv_path,
                                  "--output", spv_path[:-4] + ".metal"], capture_output=True, text=True)
            if res.returncode != 0:
                print("spirv-cross failed on %s: %s" % (name(a, i), res.stderr.strip().splitlines()[:1]))
                fail += 1
                continue
        ok += 1
    print("done: %d ok, %d skipped/failed" % (ok, fail))
    return 0 if fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
