#!/usr/bin/env python3
"""Add IOS to the module platform allow-lists of the third-party plugins we build for iOS.

The plugins themselves are NOT in this repo (marketplace/third-party code, src/Plugins is git-ignored).
Run this against YOUR local engine / project plugin copies before an iOS build.

Only plugins marked "build" in docs/ios/PLUGINS-iOS.md are touched. Editor modules are left alone.
Plugins marked "disable" keep their Win64-only allow-lists, so UBT simply does not build them for iOS,
and scripts/ios/UE4CommandLine.txt disables them at runtime.

Usage:
  python3 tools/ios/patch_uplugins_for_ios.py <dir> [<dir> ...]          # dry run, prints the plan
  python3 tools/ios/patch_uplugins_for_ios.py --apply <dir> [<dir> ...]  # writes, keeps <file>.uplugin.bak
"""
import argparse
import json
import pathlib
import shutil
import sys

# plugin file stem -> runtime modules that should get IOS
BUILD_FOR_IOS = {
    "FileSDK": ["FileSDK"],
    "VictoryBPLibrary": ["VictoryBPLibrary"],
    "HLSLMaterial": ["HLSLMaterialRuntime"],
}
RUNTIME_TYPES = {"Runtime", "RuntimeNoCommandlet", "RuntimeAndProgram", "ClientOnly", "ClientOnlyNoCommandlet"}
ALLOW_KEYS = ("WhitelistPlatforms", "PlatformAllowList")


def plan_for(path: pathlib.Path):
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    wanted = BUILD_FOR_IOS[path.stem]
    changes = []
    for module in data.get("Modules", []):
        if module.get("Name") not in wanted or module.get("Type") not in RUNTIME_TYPES:
            continue
        key = next((k for k in ALLOW_KEYS if k in module), None)
        if key is None:
            continue  # no allow-list means all platforms already
        if "IOS" not in module[key]:
            module[key] = list(module[key]) + ["IOS"]
            changes.append(f"{module['Name']}: {key} += IOS")
    return data, changes


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--apply", action="store_true", help="write changes (default: dry run)")
    parser.add_argument("dirs", nargs="+", type=pathlib.Path)
    args = parser.parse_args()

    found = {}
    for root in args.dirs:
        for path in root.rglob("*.uplugin"):
            if path.stem in BUILD_FOR_IOS:
                found.setdefault(path.stem, []).append(path)

    missing = sorted(set(BUILD_FOR_IOS) - set(found))
    for name in missing:
        print(f"MISSING  {name}.uplugin not found under the given dirs")

    for stem, paths in sorted(found.items()):
        for path in paths:
            data, changes = plan_for(path)
            if not changes:
                print(f"OK       {path} (already allows IOS)")
                continue
            for change in changes:
                print(f"{'PATCH' if args.apply else 'WOULD'}    {path}: {change}")
            if args.apply:
                shutil.copy2(path, path.with_suffix(".uplugin.bak"))
                path.write_text(json.dumps(data, indent="\t") + "\n", encoding="utf-8")

    print("\nNote: allowing IOS only lets UBT try. Windows-only code in these plugins (ShellExecute, clipboard,")
    print("Win32 file dialogs) still has to be wrapped in #if PLATFORM_WINDOWS by hand. See docs/ios/PLUGINS-iOS.md.")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
