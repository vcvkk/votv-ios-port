#!/usr/bin/env python3
"""Compile every .metal file in a folder with Apple's Metal compiler (iOS) and summarize the errors.

Runs on macOS with Xcode, or wherever Apple's "Metal Developer Tools for Windows" metal.exe runs
(Windows, or Wine on Linux: --compiler "wine64 /path/to/bin/metal.exe").
Prints only counts and error messages with the shader source stripped:
compiler output normally quotes the offending source line, which is game content (BYOA), and CI logs
of a public repo are public. Quoted names in messages are replaced with '…' for the same reason.

    python3 -I metal_compile_check.py <dir_with_.metal> [--jobs N] [--summary summary.md] [--compiler CMD]

Wine notes (Ubuntu 24.04 wine 9.0): wineserver aborts with "free(): invalid pointer" unless
XDG_RUNTIME_DIR points to an existing directory; metal.exe then prints harmless "Rename failed"
lines (its atomic rename is not supported by Wine) and still writes the .air file.
"""
import argparse
import collections
import hashlib
import os
import re
import shlex
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

# Tried in order on a trivial shader; the first that compiles is used for every file.
FLAG_SETS = [
    ["-std=ios-metal2.1", "-mios-version-min=13.0"],
    ["-std=metal2.1", "-target", "air64-apple-ios13.0"],
    ["-std=ios-metal2.1"],
]
PROBE = "#include <metal_stdlib>\nusing namespace metal;\nkernel void k(device float* b [[buffer(0)]]) { b[0] = 1.0; }\n"
ERR = re.compile(r"^[^\s:][^:]*:\d+:\d+: (error|fatal error): (.*)$")


COMPILER = ["xcrun", "-sdk", "iphoneos", "metal"]


def metal(src, flags, air):
    return subprocess.run(COMPILER + ["-c", src, "-o", air] + flags, capture_output=True, text=True)


def pick_flags(tmp):
    src = os.path.join(tmp, "probe.metal")
    with open(src, "w") as f:
        f.write(PROBE)
    for flags in FLAG_SETS:
        if metal(src, flags, os.path.join(tmp, "probe.air")).returncode == 0:
            return flags
    raise SystemExit("none of the Metal compiler flag sets works on this Xcode")


def sanitize(msg):
    msg = re.sub(r"'[^']*'", "'…'", msg)
    msg = re.sub(r"\d+", "N", msg)
    return msg[:160]


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--summary")
    ap.add_argument("--list-failed", help="write failing .metal paths and their first error to this file (keep it local)")
    ap.add_argument("--compiler", help='command that runs Apple\'s metal compiler, default "xcrun -sdk iphoneos metal"')
    a = ap.parse_args(argv)
    global COMPILER
    if a.compiler:
        COMPILER = shlex.split(a.compiler)
    files = sorted(os.path.join(a.src, f) for f in os.listdir(a.src) if f.endswith(".metal"))
    unique = {}
    for p in files:
        h = hashlib.sha1(open(p, "rb").read()).hexdigest()
        unique.setdefault(h, []).append(p)
    with tempfile.TemporaryDirectory() as tmp:
        flags = pick_flags(tmp)

        def one(item):
            h, paths = item
            r = metal(paths[0], flags, os.path.join(tmp, h + ".air"))
            try:
                os.remove(os.path.join(tmp, h + ".air"))
            except OSError:
                pass
            errs = [sanitize(m.group(2)) for line in (r.stderr + r.stdout).splitlines() for m in [ERR.match(line)] if m]
            if r.returncode != 0 and not errs:
                errs = ["compiler exited %d without an error line" % r.returncode]
            stage = os.path.basename(paths[0]).split("_")[1] if "_" in os.path.basename(paths[0]) else "?"
            return h, len(paths), stage, r.returncode == 0 and not errs, errs

        with ThreadPoolExecutor(a.jobs) as ex:
            res = list(ex.map(one, unique.items()))
    ok = sum(n for _, n, _, good, _ in res if good)
    by_stage = collections.Counter()
    first_err = collections.Counter()
    for _, n, stage, good, errs in res:
        if not good:
            by_stage[stage] += n
            first_err[errs[0] if errs else "?"] += n
    lines = ["Metal compiler flags: `%s`" % " ".join(flags),
             "",
             "| | count |", "|---|---:|",
             "| .metal files | %d |" % len(files), "| unique sources | %d |" % len(unique),
             "| compiled | %d |" % ok, "| failed | %d |" % (len(files) - ok), ""]
    if by_stage:
        lines += ["Failed by stage: " + ", ".join("%s %d" % kv for kv in sorted(by_stage.items())), "",
                  "| first error (source stripped) | files |", "|---|---:|"]
        lines += ["| %s | %d |" % (m.replace("|", "\\|"), n) for m, n in first_err.most_common(40)]
    if a.list_failed:
        rev = {h: paths for h, paths in unique.items()}
        with open(a.list_failed, "w") as f:
            for h, _, _, good, errs in res:
                if not good:
                    for p in rev[h]:
                        f.write("%s\t%s\n" % (p, errs[0] if errs else "?"))
    text = "\n".join(lines)
    print(text)
    if a.summary:
        with open(a.summary, "a") as f:
            f.write(text + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
