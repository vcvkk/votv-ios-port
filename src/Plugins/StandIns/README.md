# Plugins/StandIns: clean-room stand-ins for VotV's third-party plugins

VotV 0.10.0_2 content calls about 230 functions in 11 third-party plugins (marketplace and GitHub). Their
source is not in this repo, and the paid ones cannot be redistributed. Each folder here is a plugin with the
**same plugin, module, class, struct, enum, delegate and function names** as the original, but only the
symbols the game's own content imports. Cooked Blueprints bind to native code by these names, so the calls
bind to this code instead.

| Plugin | Calls from content | Bodies |
|---|---|---|
| `FileSDK` | 11 | implemented (engine file API) |
| `JSONParser` | 7 | implemented on the engine Json module; a top-level array is kept under the empty key |
| `LowEntryEncryption` | 9 | AES implemented with this port's own layout (self-consistent, not checked against PC data); RSA stubbed (only `test/crypto2` uses it) |
| `LowEntryExtendedStandardLibrary` | 53 | implemented; the byte-data reader encoding and the Pearson table are this port's own choices |
| `RealTimeImport` | 21 | files, images and render-target export implemented; mesh import (`LoadMeshFile`) not yet |
| `RuntimeAudioImporter` | 4 | microphone wave is created but stays silent; device list is empty |
| `RuntimeFilesDownloader` | 2 | implemented on the engine HTTP module |
| `SortPlugin` | 8 | implemented |
| `VictoryBPLibrary` | 42 | implemented |
| `RHIManager` | 2 | Metal only: reports DX11, ignores changes |
| `HLSLMaterialRuntime` | class only | empty class |

Headers come from `tools/reverse/gen_plugin_standin.py`, run on the reflection tables of the player's own exe
and the import list of the player's own pak. Bodies (`Private/*Standin.cpp`) are written by hand from the
names and parameters only; the original plugins' code is not used or decompiled. `StandinSha2.h` is an
independent SHA-256/512 + HMAC, checked against Python's hashlib.

If you own a real plugin and it builds for iOS, put it in `src/Plugins/` (or in the private archive behind
`VOTV_PLUGINS_ARCHIVE_URL`): the iOS workflow then deletes the matching stand-in before the build.

**Not compiled yet.**
