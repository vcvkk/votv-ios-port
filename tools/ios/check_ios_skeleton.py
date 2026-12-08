#!/usr/bin/env python3
"""Static checks for the iOS skeleton. Runs on any OS (used by the Actions 'checks' job).

- BYOA guard: no game content, no binaries, no signing material tracked in git.
- Descriptors parse: src/VotV.uproject, the in-repo .uplugin files, entitlements plist.
- iOS settings present in DefaultEngine.ini.
It does NOT build anything.
"""
import json
import pathlib
import plistlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
MAX_BYTES = 10 * 1024 * 1024
FORBIDDEN = re.compile(
    r"(?i)(\.(pak|utoc|ucas|uasset|umap|uexp|ubulk|ipa|apk|aab|obb|so|a|dylib|lib|dll|exe|pdb|"
    r"mobileprovision|p12|pfx|cer|pem|key|jks|keystore|sav)$"
    r"|(^|/)(Binaries|Intermediate|Saved|DerivedDataCache)/)"
)


def main() -> int:
    errors = []
    files = subprocess.run(["git", "-C", str(ROOT), "ls-files"], check=True,
                           capture_output=True, text=True).stdout.splitlines()
    for rel in files:
        path = ROOT / rel
        if FORBIDDEN.search(rel):
            errors.append(f"forbidden file in git (BYOA / no binaries / no signing material): {rel}")
        elif path.is_file() and path.stat().st_size > MAX_BYTES:
            errors.append(f"file over 10 MiB: {rel}")

    for rel in ["src/VotV.uproject", "src/Plugins/VotV/VotV.uplugin", "src/Plugins/VotVPluginStubs/VotVPluginStubs.uplugin"]:
        try:
            json.loads((ROOT / rel).read_text(encoding="utf-8-sig"))
        except Exception as exc:  # noqa: BLE001
            errors.append(f"{rel}: invalid JSON: {exc}")

    try:
        ent = plistlib.loads((ROOT / "src/Build/IOS/VotV.entitlements").read_bytes())
        if not ent.get("com.apple.developer.kernel.increased-memory-limit"):
            errors.append("entitlements: increased-memory-limit missing")
    except Exception as exc:  # noqa: BLE001
        errors.append(f"src/Build/IOS/VotV.entitlements: {exc}")

    engine_ini = (ROOT / "src/Config/DefaultEngine.ini").read_text(encoding="utf-8-sig")
    for needle in ["[/Script/IOSRuntimeSettings.IOSRuntimeSettings]", "bSupportsMetalMRT=True"]:
        if needle not in engine_ini:
            errors.append(f"DefaultEngine.ini: missing {needle}")

    if errors:
        print("\n".join(errors))
        return 1
    print(f"iOS skeleton checks passed ({len(files)} tracked files).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
