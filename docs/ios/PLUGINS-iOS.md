# Плагины VotV на iOS

Источник: `.uplugin` из pak игры **Alpha 0.10.0_2**. У 13 из 37 включённых плагинов в списке разрешённых платформ модулей (`WhitelistPlatforms`) нет iOS. Ниже решение по каждому.

Самих плагинов в репозитории нет: это сторонний код (маркетплейс, Rama, Valve и т. д.), а `src/Plugins/` в `.gitignore`. Поэтому «настроить .uplugin под iOS» здесь означает три механизма:

1. **build** — добавить `IOS` в `WhitelistPlatforms` рантайм-модулей твоей локальной копии плагина: `python3 tools/ios/patch_uplugins_for_ios.py --apply <папка с плагинами>`. Скрипт трогает только плагины из строк «build».
2. **disable** — `.uplugin` не меняем: без `IOS` в списке UBT модуль под iOS просто не собирает, а `scripts/ios/UE4CommandLine.txt` выключает плагин в рантайме (`-DisablePlugins=…`, тот же список, что у Android-порта, плюс `MeshOpsPlugin`).
3. **swap** — замена движковым аналогом. В `src/VotV.uproject` добавлена только одна ссылка: `AvfMedia` с `WhitelistPlatforms: ["IOS"]`, Android и ПК она не трогает.

Если cooked-Blueprint'ы ссылаются на классы выключенного плагина (`/Script/<Plugin>`), нужна **замена**: модуль с тем же именем пакета, классами и функциями. Такие замены лежат в `src/Plugins/VotVPluginStubs` и генерируются `tools/reverse/gen_stub_module.py` из импорт-таблиц ассетов и рефлексии exe своей копии игры. Остальные выключенные плагины (`DynamicGravityCharacter`, `EasyWebsockets`, `SteamAudio`, `WindowsDialogBox`) контент самой игры не зовёт, им замена не нужна.

| Плагин | Разрешено сейчас | Что делает | Решение для iOS | Статус |
|---|---|---|---|---|
| `FileSDK` (Incanta) | Win, Mac, Linux | файлы и папки из BP | **build**: `IOS` в allow-list, пути только через `FPaths`/песочницу | скрипт готов, сборка не проверялась |
| `VictoryBPLibrary` (Rama) | Win | BP-утилиты | **build**: `IOS` в allow-list, Windows-функции (`ShellExecute`, буфер обмена, диалоги) завернуть в `#if PLATFORM_WINDOWS` вручную | скрипт готов, правки кода TODO |
| `HLSLMaterial` | Win, Linux, Mac | кастомные HLSL-ноды | **build** только `HLSLMaterialRuntime`, редакторный модуль не нужен. Шейдеры этих нод упираются в проблему Metal-шейдеров (см. BUILD.md) | скрипт готов |
| `MfMedia` | Xbox, HoloLens, Win | видео через Media Foundation | **swap → `AvfMedia`** (движковый, iOS/Mac). Включён в uproject только для iOS. `MfMedia` в `-DisablePlugins` | сделано в uproject |
| `WebBrowserWidget` (CEF на ПК) | iOS есть | встроенный браузер | **swap → WKWebView**: на iOS движок сам рисует `WebBrowserWidget` через `WKWebView`, CEF там не используется. Проверить, что игра не зовёт CEF-специфичное | ничего менять не надо, проверить на устройстве |
| `EasyWebsockets` | Win | websockets | **swap → встроенный модуль `WebSockets`** (есть iOS): заглушка-модуль `/Script/EasyWebsockets` поверх `IWebSocket`, если BP им пользуются. Сейчас **disable**, как в Android-порте | TODO заглушка |
| `SteamAudio` (Valve) | Win, Android | пространственный звук | **disable/stub**: встроенный спатиализатор UE. iOS-бинарников Steam Audio под UE 4.27 я не проверял | в `-DisablePlugins` |
| `MSC_Record` | Win | запись видео (ffmpeg, `MSC_Merger.exe`) | **disable/stub**: в репо уже есть свой модуль `Source/MSC_Record` с теми же классами, запись выключена. Позже, если нужно: ReplayKit / `AVAssetWriter` | модуль в репо, на iOS не собирался |
| `WindowsDialogBox` | Win | нативные диалоги Windows | **disable/stub**, при необходимости `UIAlertController` | в `-DisablePlugins` |
| `NativeFunctionLibrary` | Win | нативные BP-функции | свой модуль `Source/NativeFunctionLibrary` (как в Android-порте), маркетплейсный плагин выключен | модуль в репо |
| `VehicleSystemPlugin` | Win, Android, Linux, Mac, консоли | транспорт | **disable**, как в Android-порте. Контент игры зовёт из него только `VehicleSystemFunctions::SetAngularDamping` (`waterFloatMaster`), его даёт модуль-замена в `src/Plugins/VotVPluginStubs` | замена в репо, не компилировалась |
| `DriftIslandPlugin` | Win | маркетплейсный | **disable** + замена: контроллеры НЛО зовут `GetDistanceAlongSplineAtWorldLocation`, модуль в `VotVPluginStubs` | замена в репо, не компилировалась |
| `MeshOpsPlugin` (+ `OpsMeshComponent`) | Win | операции с мешами | **disable** + замена в `VotVPluginStubs`: 29 функций, которые зовёт контент (mainGamemode, генератор бэкрумов, тыква, mazenet). Простая геометрия написана, булевы операции и упрощение — заглушки. Если есть исходник MeshOps и он собирается под iOS, лучше он | замена в репо, не компилировалась |
| `MagicNode` | Win | C++-ноды в редакторе | **disable** (как в Android-порте) + замена `MagicNodeRuntime` в `VotVPluginStubs`: от `UMagicNode` наследуются ноды `mn_*__CPP` модуля VotV | замена в репо, не компилировалась |
| `ElectronicNodes` | только редактор | раскладка нод | не нужен в рантайме | в `-DisablePlugins` |

## Остальные сторонние плагины: модули-замены в репо

`RHIManager`, `HLSLMaterialRuntime`, `LowEntryEncryption`, `LowEntryExtendedStandardLibrary`, `RuntimeAudioImporter`, `RuntimeFilesDownloader`, `RealTimeImport`, `JSONParser`, `SortPlugin`, `VictoryBPLibrary`, `FileSDK`: исходников в репо нет, но для каждого есть замена в `src/Plugins/StandIns/` с теми же именами модулей, классов и функций. Объявления сгенерированы `tools/reverse/gen_plugin_standin.py` из рефлексии exe и импортов контента, тела написаны с нуля. Что реализовано, а что заглушка: `src/Plugins/StandIns/README.md`.

Поэтому секрет `VOTV_PLUGINS_ARCHIVE_URL` больше не обязателен. Если он задан и в архиве есть настоящий плагин, workflow удаляет его замену перед сборкой.

`BlueprintFileUtils` — плагин движка, его не надо класть. `VotV` — блокер №0, восстанавливается в репозитории (`src/Plugins/VotV`, `docs/ios/NATIVES-VotV.md`).
