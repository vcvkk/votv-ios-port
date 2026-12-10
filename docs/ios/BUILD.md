# Сборка iOS-ветки VotV (каркас)

**Статус: каркас (этапы 0–1 плана).** Ничего из этого ещё не собиралось и не запускалось. Игра не пойдёт дальше `preLoad`, пока нет нативного модуля `/Script/VotV` (блокер №0) и Metal-шейдеров для материалов игры.

**BYOA.** В репозиторий, в Actions и в ipa не попадает ни `VotV-WindowsNoEditor.pak`, ни любой другой контент игры. Игрок ставит свою бесплатную копию ПК-версии с itch.io и импортирует pak через «Файлы».

## Что в ветке

| Файл | Зачем |
|---|---|
| `src/Source/VotV.Target.cs` | iOS-ветка; `VotV_Coop` не собирается под iOS (его зависимости есть только под Android) |
| `src/Source/VotV_Mobile/VotV_Mobile.Build.cs` | iOS-ветка: `UIKit`, `UniformTypeIdentifiers`, `NavigationSystem` |
| `src/Source/VotV_Mobile/IOS/VotVIOSDocumentPicker.h/.mm`, `VotVIOSFirstRun.mm` | импорт своего pak через `UIDocumentPickerViewController` вместо Android SAF: проверка места, копирование частями с прогрессом и SHA-256, проверка, что это pak, исключение из iCloud-бэкапа; при первом запуске `StartupModule` ждёт импорта. Не собрано, TODO(verify) в файлах |
| `docs/ios/SAVES.md`, `docs/ios/SHADERS-Metal.md`, `tools/shaders/` | сейвы (сейвы с ПК не грузятся) и план перевода шейдеров Vulkan→Metal с инструментом для извлечения SPIR-V |
| `src/VotV.uproject` | `VotV_Coop` с `BlacklistPlatforms: IOS`, `AvfMedia` только для iOS |
| `src/Config/DefaultEngine.ini` | секция `IOSRuntimeSettings`: MetalMRT, iOS 14+, «Файлы», без bitcode, bundle `com.vcvkk.votv`, доп. ключи Info.plist |
| `src/Config/IOS/IOS{Engine,Game,Input,DeviceProfiles}.ini` | cvar'ы из Android-конфига без Vulkan, пул текстур, упаковка Metal, ввод |
| `src/Build/IOS/VotV.entitlements` | `increased-memory-limit` + `extended-virtual-addressing` |
| `src/Plugins/VotV/` | восстановленный модуль `/Script/VotV` (блокер №0), статус в `NATIVES-VotV.md` |
| `scripts/ios/UE4CommandLine.txt` | командная строка для iOS: `-DisablePlugins` как у Android, без `-vulkan` |
| `tools/ios/patch_uplugins_for_ios.py` | добавляет `IOS` в allow-list плагинов, которые собираем под iOS |
| `tools/ios/check_ios_skeleton.py` | проверки для CI (BYOA, JSON, plist) |
| `docs/ios/PLUGINS-iOS.md` | решение по 13 плагинам без iOS |
| `.github/workflows/ios-build.yml` | тестовые сборки в GitHub Actions (ниже) |

## Сборка на хакинтоше

1. **Движок.** UE 4.27.2 из исходников (GitHub Epic, нужен привязанный аккаунт Epic). Лаунчерная сборка не подойдёт, если придётся патчить `MetalRHI`/`MetalShaderFormat`.
   ```bash
   ./Setup.command && ./GenerateProjectFiles.command
   ```
2. **Xcode.** Официально для 4.27: Xcode 12.5–13.x (macOS 11.3–12.x). На macOS 14+ Xcode 13 не запускается: либо отдельный том с Monterey, либо Xcode 14/15 и правки UBT в движке (`IOSToolChain.cs`: флаги и `-Wno-…` для новых ворнингов clang, deployment target ≥ 12). Ждать ошибок в `Engine/Source/Runtime/Apple` на новых SDK.
3. **Проверка тулчейна:** пустой C++-проект 4.27 → `BuildCookRun -platform=IOS` → ipa → Feather → запускается.
4. **Плагины.** Положить в `src/Plugins/` свои копии (список в `PLUGINS-iOS.md`), затем:
   ```bash
   python3 tools/ios/patch_uplugins_for_ios.py --apply src/Plugins
   ```
   `src/Plugins/VotV` уже лежит в git (восстановленный модуль), архив плагинов не должен его перезаписывать.
5. **Компиляция:**
   ```bash
   "$UE_ROOT/Engine/Build/BatchFiles/Mac/Build.sh" VotV IOS Development -project="$PWD/src/VotV.uproject" -SkipDeploy
   ```
6. **Пакет (после блокера №0):**
   ```bash
   "$UE_ROOT/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$PWD/src/VotV.uproject" -platform=IOS \
     -clientconfig=Development -build -cook -stage -package -pak \
     -cmdline="$(cut -d' ' -f2- scripts/ios/UE4CommandLine.txt)"
   ```
   Без `-distribution`. Нужен dev-сертификат и профиль (`bAutomaticSigning=False` в `DefaultEngine.ini`), потом переподпись в Feather.
7. **Энтайтлменты.** Проверить: `codesign -d --entitlements - VotV.app`. Если UBT не подхватил `src/Build/IOS/VotV.entitlements`, добавить при переподписи (Feather, ldid). `increased-memory-limit` работает только с профилем, где эта возможность включена у App ID. С бесплатным или чужим сертификатом её может вырезать: смотреть `os_proc_available_memory()` в логе.

Флаги командной строки UBT/UAT выше взяты по документации 4.27 и на этом проекте не проверялись.

## Pak: v11 и UnrealPak

- PC-pak 0.10.0_2: версия 11 (формат UE 4.27), индекс не зашифрован, без сжатия. Движок 4.27 на iOS монтирует его как есть.
- Куда кладётся: `Documents/…/Saved/Paks/` (`FPaths::ProjectSavedDir()/Paks`), движок монтирует его на старте. Импорт делает `VotVIOSDocumentPicker.mm` (пока заглушка).
- Наши патч-паки собирать только `UnrealPak` от того же 4.27 (он пишет v11), с суффиксом `_P` и путями `/Game/...` как в оригинале, чтобы они перекрывали оригинальные ассеты.
- В патч-паки идёт только перекук наших правок и замен, без копии ассетов игры.

## Шейдеры: главный риск

В pak игры есть шейдерные архивы только `PCD3D_SM5`, `PCD3D_ES31` и `SF_VULKAN_SM5`. Metal-шейдеров нет, а граф материалов при куке вырезается. Путь A (кук из исходного проекта разработчика) закрыт: ты решил не просить исходники. Остаются:

**Путь B (основной): SPIR-V → Metal через SPIRV-Cross.** Недели–месяцы работы, высокий риск.
1. Из `ShaderArchive-*-SF_VULKAN_SM5.ushaderbytecode` своей копии игры достать SPIR-V каждого шейдера (формат `FShaderCodeArchive` 4.27).
2. SPIRV-Cross → MSL → `metallib` (тот же путь, что у MoltenVK).
3. Собрать свой шейдерный архив `SF_METAL_MRT` с теми же хешами шейдер-карт и написать сопоставление раскладки ресурсов Vulkan (`FVulkanShaderHeader`, descriptor sets) с тем, что ждёт `MetalRHI` (`FMetalCodeHeader`, слоты буферов/текстур/сэмплеров). По сути своя часть MoltenVK внутри UE.
4. Отдельно отвалятся шейдеры с тем, чего нет в Metal: геометрические шейдеры, тесселяция, dual-source blend.
5. BYOA: конвертер — наш код. Сконвертированные шейдеры генерируются из копии игрока (на маке при подготовке или на устройстве при первом запуске с кешем) и в ipa/релизы не кладутся.

**Путь C (запасной, вместе с B): свои материалы.** Что не конвертируется, заменить простыми своими материалами (как Android-порт делает с небом и водой), перекукать их под `SF_METAL_MRT`/ASTC в отдельном проекте (аналог `RenderHost`) и положить в патч-пак. Часть материалов будет выглядеть иначе, чем на ПК.

## GitHub Actions

`.github/workflows/ios-build.yml`:

- **`checks`** (каждый push/PR, Ubuntu): BYOA-проверка, JSON/plist/ini. Реально проходит уже сейчас.
- **`ios-build`** (только вручную: Actions → iOS test build → Run workflow, macOS): компиляция iOS-таргета, по желанию пакет ipa. Без настройки остановится на шаге «Locate Unreal Engine 4.27» с понятной ошибкой.

Что нужно добавить в репо (Settings → Secrets and variables → Actions). Ничего из этого я не добавлял:

| Имя | Тип | Что |
|---|---|---|
| `IOS_RUNNER_LABELS` | variable | метки раннера, например `["self-hosted","macOS"]` для хакинтоша. По умолчанию `["macos-15-intel"]` |
| `UE_ROOT` | variable | путь к UE 4.27 на self-hosted раннере |
| `UE_SOURCE_TOKEN` | secret | токен GitHub (classic PAT, scope `repo`) аккаунта с доступом к EpicGames/UnrealEngine. Сборка сама клонирует тег 4.27, запускает `Setup.sh` и `GenerateProjectFiles.sh`. Исходники остаются только во временной папке раннера |
| `UE_SOURCE_TAG` | variable | необязательно: тег движка, по умолчанию `4.27.2-release` |
| `UE_SOURCE_REPO` | variable | необязательно: откуда клонировать движок, по умолчанию `vcvkk/UnrealEngine` (приватный форк порта). Для чистого 4.27: `EpicGames/UnrealEngine` |
| `UE_SOURCE_BRANCH` | variable | необязательно: ветка или тег в этом репозитории, по умолчанию `votv-ios-4.27` (4.27.2 + правки порта для iOS). Для чистого 4.27: `4.27.2-release` |
| `UE427_ENGINE_ARCHIVE_URL` | secret | вместо `UE_ROOT`: приватная временная ссылка на архив твоей сборки движка |
| `VOTV_PLUGINS_ARCHIVE_URL` | secret | приватная ссылка на архив сторонних плагинов (папки плагинов в корне) |
| `IOS_CERT_P12_BASE64` | secret | base64 сертификата с ключом (.p12) |
| `IOS_CERT_PASSWORD` | secret | пароль .p12 |
| `IOS_PROVISION_PROFILE_BASE64` | secret | base64 профиля .mobileprovision |
| `IPA_ARCHIVE_PASSWORD` | secret | пароль для зашифрованного IPA (ниже). Без него IPA не выкладывается |

Проверить токен без сборки: Actions → iOS test build → Run workflow → галочка `engine_access_check`. Задача на Ubuntu делает только `git ls-remote` по тегу и пишет «Access OK» или что не так.

Из раннеров GitHub на macOS этому репозиторию стартуют `macos-15-intel` и `macos-15` (проверено 8 декабря 2026, подробности в `IPA-ACTIONS.md`). На обоих только Xcode 16+ и 26.x, новее, чем поддерживает 4.27, так что сборка движка там, скорее всего, потребует патчей UBT. Self-hosted раннер с Xcode 13 этого избегает. Движок и плагины по EULA/лицензиям не выкладывать публично, только приватные ссылки.

Шаг пакета помечен `continue-on-error` и **ожидаемо падает**, пока нет блокера №0. Без секретов подписи он пропускается. Готовый ipa выкладывается только зашифрованным (раздел «Зашифрованный IPA» ниже). У кода автора Android-порта нет лицензии (`DISCLAIMER.md`), так что публиковать iOS-сборки на его коде можно только с его согласия.

## Зашифрованный IPA для своего телефона

Репозиторий публичный, а в приложении движок Epic и код Android-порта без лицензии, поэтому IPA не
выкладывается открыто. Если задан секрет `IPA_ARCHIVE_PASSWORD`, сборка с `target=VotV` после
компиляции делает неподписанный `VotV.ipa` (без контента игры, BYOA), кладёт его в zip с шифрованием
AES-256 этим паролем и выкладывает артефакт `votv-ios-ipa-encrypted` на 3 дня. Без секрета ничего
не выкладывается.

1. Settings → Secrets and variables → Actions → New repository secret: имя `IPA_ARCHIVE_PASSWORD`,
   значение: длинный случайный пароль (например, `openssl rand -base64 24`). В чат его не писать.
2. Actions → iOS test build → Run workflow (`target=VotV`).
3. Скачать артефакт `votv-ios-ipa-encrypted` со страницы прогона (нужен вход в GitHub). Это zip,
   внутри которого лежит `VotV-ipa-encrypted.zip`.
4. Распаковать на Linux: `7z x VotV-ipa-encrypted.zip` (пакет `7zip` или `p7zip`; обычный `unzip`
   не умеет AES) и ввести пароль. Получится `VotV.ipa`.
5. Перенести `VotV.ipa` на iPhone и поставить через Feather (он подпишет).

### Первый запуск на iPhone

- Pak игры нужен до старта движка: из него движок берёт конфиги и контент. Поэтому при первом запуске,
  ещё до движка, приложение просит выбрать `VotV-WindowsNoEditor.pak` («Файлы») и копирует его в
  `Library/VotV/Saved/Paks`. Можно и без выбора: положить pak в папку VotV через «Файлы» (На iPhone →
  VotV) и перезапустить, приложение само перенесёт его туда.
- Логи движка при каждом запуске копируются в «Файлы» → На iPhone → VotV → Logs. Если движок не стартует,
  вместо вылета показывается сообщение с кодом, а лог уже лежит там.

## Кеш компиляции

Каждый раннер начинает с нуля, и движок компилируется ~100 минут. Сборка заворачивает clang в ccache, а
кеш (скомпилированный код Epic, ~несколько ГБ) хранит в релизе `votv-ccache` приватного форка движка
(`UE_SOURCE_REPO`, токен `UE_SOURCE_TOKEN`), а не в Actions-кеше или артефактах публичного репо. Первая
сборка его наполняет, следующие берут готовые объекты и перекомпилируют только изменённое. Выключить:
переменная репо `VOTV_CCACHE=off`.

## Что ещё блокирует запуск игры

1. **Блокер №0:** `/Script/VotV` восстановлен не полностью: заглушки и непроверенные тела (`docs/ios/NATIVES-VotV.md`), модуль не компилировался.
2. **Metal-шейдеры** для материалов игры: путь B/C выше.
3. **Сторонние плагины** не в репо, `VictoryBPLibrary`/`FileSDK` нужно доработать под iOS руками.
4. **Платформенная обвязка:** импорт pak — заглушка; `idleTimerDisabled`, `os_log`, диагностика памяти, watchdog под iOS не написаны.
5. **Кооп** выключен под iOS (нет iOS-сборок protobuf/GameNetworkingSockets).
6. **Версия игры:** нативы и патч-паки Android-порта восстановлены под 0.9.0-n, цель — 0.10.0_2.
