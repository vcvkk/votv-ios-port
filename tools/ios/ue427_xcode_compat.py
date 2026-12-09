#!/usr/bin/env python3
"""Small source fixes so UE 4.27 builds with Xcode 16+ (Apple clang 16-17).

Runs on the CI runner against the freshly cloned engine (never committed anywhere, see the
ios-build workflow). Each fix is a regex edit, applied once (a marker comment makes it idempotent).
Only file paths and line numbers are printed, never engine source text.

Usage: python3 -I ue427_xcode_compat.py <UnrealEngine root>
"""
import re
import sys
from pathlib import Path

MARK = "votv-ios-port xcode-compat"

# (relative path, description, pattern, replacement). Pattern must match exactly once.
FIXES = [
    (
        "Engine/Source/Runtime/CoreUObject/Public/UObject/ScriptInterface.h",
        "clang 16+: TScriptInterface's operator<< calls FScriptInterface::Serialize, which is private",
        re.compile(r"^([ \t]*)((?:COREUOBJECT_API[ \t]+)?FArchive[ \t]*&[ \t]*Serialize[ \t]*\([ \t]*FArchive[ \t]*&)", re.M),
        lambda m: f"public: // {MARK}\n{m.group(1)}{m.group(2)}",
    ),
    (
        "Engine/Source/Runtime/Core/Private/GenericPlatform/GenericPlatformCrashContext.cpp",
        "hosted macOS VM: FMacPlatformGPUManager crashes (objc_retain on a freed GPU-descriptor string) when "
        "the crash context asks for the GPU brand at startup of every tool; the brand is only crash-report text",
        re.compile(r"FPlatformMisc::GetPrimaryGPUBrand\(\)"),
        lambda m: f'FString(TEXT("Unknown")) /* {MARK} */',
    ),
    (
        "Engine/Source/Runtime/Core/Private/Mac/MacPlatformMisc.cpp",
        "same crash, also reached from FMacApplicationInfo::Init: GetPrimaryGPUBrand returns Unknown "
        "without enumerating GPUs",
        re.compile(r"(FString[ \t]+FMacPlatformMisc::GetPrimaryGPUBrand[ \t]*\([ \t]*\)[ \t\r\n]*\{)"),
        lambda m: f'{m.group(1)}\n\treturn FString(TEXT("Unknown")); // {MARK}\n',
    ),
]


def main() -> int:
    root = Path(sys.argv[1])
    failed = 0
    for rel, why, pat, repl in FIXES:
        path = root / rel
        if not path.is_file():
            print(f"::warning::compat: {rel} not found ({why})")
            failed += 1
            continue
        text = path.read_text(encoding="utf-8", errors="surrogateescape")
        if MARK in text:
            print(f"compat: {rel} already patched")
            continue
        hits = list(pat.finditer(text))
        if len(hits) != 1:
            print(f"::warning::compat: {rel}: expected 1 match, found {len(hits)} ({why})")
            failed += 1
            continue
        line = text.count("\n", 0, hits[0].start()) + 1
        text = pat.sub(repl, text, count=1)
        path.write_text(text, encoding="utf-8", errors="surrogateescape")
        print(f"compat: {rel}:{line} patched ({why})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
