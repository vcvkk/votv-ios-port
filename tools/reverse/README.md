# tools/reverse: catalog of /Script/VotV from the player's own copy (BYOA)

These scripts read **your own** downloaded copy of Voices of the Void and produce the interface of the
native module `/Script/VotV`: which classes and functions cooked content calls, and their exact
signatures. They read names, types, flags and sizes only. They do not decompile code and do not copy
game data or assets anywhere.

Outputs are for your machine. Do not commit the pak, the exe, or anything extracted from them except
the generated declarations (headers) and the doc table, which hold names and types only.

Requirements: Python 3.9+, `pip install capstone` (for `uht_reflect.py`).
Keep the game files in their own folder and always run with `python3 -I`.

| Script | What it does |
|---|---|
| `pak11.py` | Reader for UE4.27 pak v11 (uncompressed, unencrypted, as VotV ships). Library. |
| `scan_imports.py <pak> <out.json>` | Lists every `/Script/*` import in cooked `.uasset`/`.umap` headers, with the assets that use it. |
| `pe.py` | Minimal PE64 reader. Library. |
| `uht_reflect.py` | Finds UHT `FClassParams`/`FFunctionParams`/`FPropertyParamsBase` tables in a UE4.27 Win64 exe. Library. |
| `dump_votv_reflection.py <exe> <out.json>` | Dumps every `/Script/VotV` class, function, parameter, struct and enum. |
| `gen_headers.py <reflection.json> <outdir> [version]` | Writes UHT-compatible headers (declarations only) into `src/Plugins/VotV/Source/VotV/Public`. |
| `gen_natives_doc.py <r010.json> <r090.json> <imports.json> <module_dir> <out.md>` | Writes `docs/ios/NATIVES-VotV.md` (usage counts, body status, version diff). |

Typical run for a new game version:

```bash
python3 -I tools/reverse/scan_imports.py ~/votv/VotV-WindowsNoEditor.pak /tmp/script_imports.json
python3 -I tools/reverse/dump_votv_reflection.py ~/votv/VotV-Win64-Shipping.exe /tmp/votv_reflection.json
python3 -I tools/reverse/gen_headers.py /tmp/votv_reflection.json /tmp/votv_headers 0.10.0_2
diff -r /tmp/votv_headers src/Plugins/VotV/Source/VotV/Public
```

The headers in git are exactly what `gen_headers.py` writes, so the diff shows only real interface changes.
Function bodies in `Private/` are written from scratch from names and parameters; never paste
disassembled or decompiled code from the exe.

## gen_plugin_standin.py

Writes a stand-in plugin for one third-party `/Script/<Package>`: only the classes, structs, enums and
delegates VotV content imports, with names, flags and parameter types from the exe's reflection.

    python3 -I tools/reverse/dump_votv_reflection.py <exe> <out.json> /Script/<Package>
    python3 -I tools/reverse/gen_plugin_standin.py <out.json> <script_imports.json> <Plugin> <Module> src/Plugins/StandIns/<Plugin> [ExtraDep,...]

The header is always rewritten; `.uplugin`, `Build.cs` and the `.cpp` with logging stubs only when missing
(`STANDIN_FORCE=1` overwrites them). `<plugin_dir>/standin_extra.json` adds non-reflected members per class or
struct (`"__includes__"` for extra headers). Wildcard parameters get `CustomThunk` + `DECLARE_FUNCTION`.

