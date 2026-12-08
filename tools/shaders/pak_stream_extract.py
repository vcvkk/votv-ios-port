#!/usr/bin/env python3
"""Pull a few files out of a UE 4.27 pak that only exists as a stream (e.g. `7zz e -so game.7z ...`).

Lets a CI runner with little disk get the shader archives without unpacking the 8+ GB pak:
the stream is read twice and only the pak index and the wanted entries are written, into a sparse
file of the pak's size (unwritten ranges take no disk space).

    7zz e -so game.7z '*/VotV-WindowsNoEditor.pak' -r | python3 -I pak_stream_extract.py index  <sparse.pak> <names...>
    7zz e -so game.7z '*/VotV-WindowsNoEditor.pak' -r | python3 -I pak_stream_extract.py extract <sparse.pak> <out_dir> <names...>

Names are pak paths such as VotV/Content/ShaderArchive-VotV-SF_VULKAN_SM5.ushaderbytecode.
BYOA: everything written here is the player's game content; never commit or upload it.
"""
import collections
import json
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "reverse"))
from pak11 import Pak  # noqa: E402

CHUNK = 8 << 20
TAIL = 64 << 20  # the 0.10.0_2 index + directory index is ~3 MB


def stream():
    src = sys.stdin.buffer
    while True:
        b = src.read(CHUNK)
        if not b:
            return
        yield b


def cmd_index(sparse, names):
    tail, kept, total = collections.deque(), 0, 0
    for b in stream():
        tail.append(b)
        kept += len(b)
        total += len(b)
        while kept - len(tail[0]) >= TAIL:
            kept -= len(tail.popleft())
    with open(sparse, "wb") as f:
        f.truncate(total)
        f.seek(total - kept)
        for b in tail:
            f.write(b)
    p = Pak(sparse)
    if p.index_off < total - kept:
        raise SystemExit("pak index is larger than the kept tail; raise TAIL")
    want = {}
    for n in names:
        e = p.entry(n)
        if e["cm"] or e["enc"]:
            raise SystemExit("compressed or encrypted entry, not supported: " + n)
        want[n] = e
    with open(sparse + ".want.json", "w") as f:
        json.dump(want, f)
    print("pak %d bytes, version %d, %d files; found %d wanted entries" % (total, p.version, len(p.files), len(want)))


def cmd_extract(sparse, out_dir, names):
    want = json.load(open(sparse + ".want.json"))
    ranges = sorted((e["off"], e["off"] + 53 + e["size"]) for n, e in want.items() if n in names)
    pos = 0
    with open(sparse, "r+b") as f:
        for b in stream():
            lo, hi = pos, pos + len(b)
            for s, t in ranges:
                if s < hi and t > lo:
                    a, z = max(s, lo), min(t, hi)
                    f.seek(a)
                    f.write(b[a - lo:z - lo])
            pos = hi
    p = Pak(sparse)
    os.makedirs(out_dir, exist_ok=True)
    for n in names:
        with open(os.path.join(out_dir, os.path.basename(n)), "wb") as f:
            f.write(p.read(n))
        print("extracted", n)


def main(argv):
    if len(argv) >= 3 and argv[0] == "index":
        cmd_index(argv[1], argv[2:])
    elif len(argv) >= 4 and argv[0] == "extract":
        cmd_extract(argv[1], argv[2], argv[3:])
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
