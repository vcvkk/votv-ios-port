# Шейдеры: Vulkan (SPIR-V) → Metal

Статус: SPIR-V → MSL с раскладкой ресурсов Metal прогнан на копии игры 0.10.0_2 (результаты ниже). MSL не компилировался компилятором Metal (здесь нет Xcode), часть шага 4, которая требует исходников движка, и шаг 5 не сделаны, на устройстве ничего не проверено.

## Почему это нужно

UE 4.27 на iOS рисует только через Metal. В pak игры 0.10.0 есть шейдерные архивы `PCD3D_SM5`,
`PCD3D_ES31` и `SF_VULKAN_SM5`, но нет Metal. Исходного проекта нет (решение пользователя), поэтому
штатный кук материалов под `SF_METAL_MRT` невозможен. Остаётся путь B из `ios-port-plan`: перевести
готовые Vulkan-шейдеры в Metal. Для того, что не переведётся, путь C: свои замены материалов
(как `RenderHost` в Android-порте подменяет материалы и текстуры).

## Шаги пути B

1. **Достать SPIR-V** (готово как инструмент, `tools/shaders/shader_archive.py`).
   Игрок распаковывает из своего pak `ShaderArchive-*-SF_VULKAN_SM5.ushaderbytecode` и запускает
   `shader_archive.py spirv <архив> <папка>`. Формат архива проверен на VotV 0.10.0_2. Шейдеры сжаты LZ4
   (нужен пакет `lz4`).
2. **SPIR-V → MSL.** `shader_archive.py msl ...` вызывает `spirv-cross --msl --msl-ios --msl-version 20100`.
   Это та же библиотека, что внутри MoltenVK. Ожидаемые отказы: геометрические шейдеры (в Metal их нет),
   dual-source blend, `SampleMask` на входе, тесселяция. Их список — первый результат, который нужен.
3. **MSL → metallib** на маке: `xcrun -sdk iphoneos metal -c` и `metallib`.
4. **Раскладка ресурсов.** Самая тяжёлая часть. Vulkan-шейдер UE несёт `FVulkanShaderHeader`
   (descriptor sets, uniform buffers, сэмплеры), а `MetalRHI` ждёт `FMetalCodeHeader` с индексами
   буферов и текстур. Нужна таблица соответствия: SPIRV-Cross умеет задавать индексы
   (`--msl-decoration-binding`, resource bindings через API), заголовок Metal пишем сами.
5. **Свой архив `SF_METAL_MRT`** с теми же хешами шейдеров и шейдер-карт, что у Vulkan-архива,
   чтобы cooked-материалы нашли свои шейдеры. Риск: cooked-материал хранит шейдер-карту по
   платформам, и записи для Metal в ней нет. Тогда понадобится либо подмена в рантайме
   (как у Android-порта через свои payload-ассеты), либо патч загрузки шейдер-карт в движке.
6. **Глобальные шейдеры движка** (не игры) кукуются штатно из движка 4.27 под Metal, их переводить не надо.

## Результаты на 0.10.0_2 (8 декабря 2026)

Прогон на своей копии игры с itch, файлы удалены после анализа. SPIRV-Cross 2021.01.15 (пакет Debian),
`--msl --msl-ios --msl-version 20100`.

| Архив | Шейдер-карт | Шейдеров | VS | PS | CS | GS | SPIRV-Cross не смог |
|---|---:|---:|---:|---:|---:|---:|---:|
| Global | 177 | 1868 | 81 | 884 | 900 | 3 | 0 |
| VotV | 755 | 12280 | 2468 | 9751 | 16 | 45 | 28 |

- Все шейдеры в архивах сжаты LZ4. Все 14 148 извлечённых модулей проходят `spirv-val`.
- Все 28 отказов (`MSL cannot emit arrays-of-arrays in input and output variables`) — геометрические шейдеры.
  Остальные 17 GS SPIRV-Cross переводит, но в Metal геометрических шейдеров нет, так что и они не
  пригодны. Отказов среди VS, PS и CS нет.
- GS встречаются в 203 из 755 шейдер-карт игры: это общие шейдеры теней точечного света в один проход
  (cube map через GS), а не особенность отдельных материалов. В этих же архивах 186 шейдеров пишут
  `Layer` из вершинного шейдера (`ShaderViewportIndexLayerEXT`), это вариант без GS.
  TODO(verify): выбирает ли MetalRHI 4.27 на iOS вариант без GS. Если нет, точечным теням нужен запасной
  путь (например, отключить тени в один проход), а не замена материалов.
- Фичи, о которых предупреждал план: dual-source blend 0, тесселяция (HS/DS) 0, `SampleMask` 8 шейдеров,
  `ClipDistance` 1285 (в Metal есть `[[clip_distance]]`), `Layer` из VS 277.

**Оценка для пути C:** по отказам SPIRV-Cross ни один материал не требует замены. Доля пути C
определится позже: шагом 3 (компилятор Metal может отвергнуть часть MSL) и шагом 4 (раскладка
ресурсов). Главный объём работы теперь — шаги 4 и 5, а не сам перевод.

## Раскладка ресурсов Vulkan → Metal (шаг 4, часть без движка)

`tools/shaders/metal_remap.py <папка .spv> <выход>` для каждого шейдера:

- находит все ресурсы (uniform/storage buffer, texture, texel buffer, storage image, sampler) с их
  именами, descriptor set и binding;
- раздаёт им индексы в трёх таблицах Metal (buffer / texture / sampler) по порядку binding;
- вписывает эти индексы в SPIR-V и вызывает `spirv-cross --msl --msl-decoration-binding`, поэтому в MSL
  стоят именно они (`[[buffer(0)]]`, `[[texture(3)]]`…);
- пишет `<шейдер>.layout.json`: имя параметра → таблица и индекс. Имена — те же, что в шейдер-картах UE
  (`View`, `Primitive`, `Material`, `Material_Texture2D_0`, `Material_Texture2D_0Sampler`…). По этой
  таблице движок должен заполнить `FMetalCodeHeader` и привязку параметров (шаг 5).

Результат на 0.10.0_2: 14 120 из 14 148 шейдеров переведены с этой раскладкой. Не переводятся те же
28 геометрических. Texel-буфер с атомиками получает индекс, свободный и среди текстур, и среди буферов
(см. «Компилятор Metal» ниже); в режиме argument buffers индексы — это `[[id(n)]]`, одна
последовательность на descriptor set.

**Лимиты Metal на iOS** (на стадию, без argument buffers): 31 буфер, 31 текстура, 16 сэмплеров.
В вершинном шейдере часть буферов занимают вершинные потоки (по умолчанию инструмент оставляет 8).

| | макс. буферов | макс. текстур | макс. сэмплеров | сверх лимита |
|---|---:|---:|---:|---|
| VS | 9 | 14 | 8 | 0 |
| PS | 9 | 35 | 11 | 21 шейдер по текстурам |
| CS | 7 | 23 | 11 | 0 |

21 пиксельный шейдер (в 34 шейдер-картах) — материалы ландшафта: 33–35 текстур, из них 33 текстуры
слоёв. С флагом `--argument-buffers-over-limit` они переводятся через argument buffers (все 21 успешно).
Больше 31 текстуры на стадию через argument buffers — это Tier 2, A13 и новее. TODO(verify) на устройстве.
Запасной вариант для A12: урезать число слоёв ландшафта (путь C, только для этих материалов).

## Тени без геометрических шейдеров

В 201 из 203 шейдер-карт с GS есть и вершинный шейдер, который сам пишет `Layer`
(`ShadowDepthPass`, вариант для `VK_EXT_shader_viewport_index_layer`). SPIRV-Cross переводит его в
`[[render_target_array_index]]`, а Metal поддерживает это в вершинных функциях на iOS с A12.
Значит, для Metal нужны только эти VS-варианты, а GS можно не переводить.
TODO(verify): что MetalRHI 4.27 для iOS сам выбирает этот путь (настройка поддержки слоя из вершинного
шейдера для `SF_METAL_MRT`); если нет, это правка конфига или движка, а не материалов.
2 шейдер-карты содержат только GS: их точечные тени в один проход на iOS не заработают без замены.

## Компилятор Metal (шаг 3), 8 декабря 2026

Прогон на своей копии 0.10.0_2 компилятором Apple из «Metal Developer Tools for Windows»
(`Apple metal version 32023.850`) под Wine 9.0 на Linux, флаги `-std=ios-metal2.1 -mios-version-min=13.0`,
только `-c` в `.air` (без линковки в `metallib`). Установщик проверен: подпись Apple Inc.
Сам компилятор и его вывод в репозиторий не кладутся.

| Архив | .metal | Собрались | Не собрались |
|---|---:|---:|---:|
| Global | 1868 | 1865 | 3 GS |
| VotV | 12252 | 12235 | 17 GS |

Все 14 100 VS, PS и CS собираются. Не собираются только геометрические шейдеры, которые SPIRV-Cross
формально перевёл (`unknown type name`): в Metal их нет, и по разделу выше они не нужны.

Первый прогон нашёл две ошибки в `metal_remap.py`, обе исправлены:

- **Атомики в texel-буфере** (`cannot reserve 'buffer' resource location`, 13 шейдеров Global:
  отсечение объектов для distance field теней). До MSL 3.1 SPIRV-Cross привязывает к такому
  `RWBuffer` ещё и `device atomic_uint*` в таблице буферов с тем же индексом, что у текстуры. Теперь
  этому ресурсу достаётся индекс, свободный в обеих таблицах (`"atomic_buffer_alias": true` в layout.json).
- **Argument buffers** (`cannot assign resource locations`, 21 шейдер ландшафта): в одном argument
  buffer у всех членов общее пространство `[[id(n)]]`, а индексы шли по отдельным таблицам. Теперь в
  этом режиме ресурсы нумеруются одной последовательностью на descriptor set, и в layout.json это id.
  Все 21 собираются. Компилятор их принимает, но больше 31 текстуры на стадию во время работы — это
  Tier 2 (A13+), TODO(verify) на устройстве.

Компилятор под Wine: нужен `XDG_RUNTIME_DIR` на существующую папку (иначе wineserver падает с
`free(): invalid pointer`), строки `Rename failed` безвредны, `.air` пишется.

```
XDG_RUNTIME_DIR=/run/user/0 WINEPREFIX=~/wine-metal python3 -I tools/shaders/metal_compile_check.py work/msl \
    --compiler "wine64 '/путь/к/Metal Developer Tools/bin/metal.exe'" --list-failed work/failed.tsv
```

`--list-failed` пишет пути упавших файлов и первую ошибку (держать локально).

## На устройстве игрока

`tools/ios/MetalProbe/probe_core.cpp` повторяет весь путь (индекс pak → архив → LZ4 → SPIR-V →
раскладка Metal → SPIRV-Cross `vulkan-sdk-1.3.296.0`) на C++, чтобы MSL получался на телефоне из pak игрока и
нигде больше не хранился. На копии 0.10.0_2 (`probe_cli`): 14 100 VS, PS и CS за 26 с на одном ядре ПК,
привязки ресурсов совпадают с `metal_remap.py`. Тестовое приложение с этим ядром описано в `IPA-ACTIONS.md`.

Вывод ядра тоже проверен компилятором Metal под Wine (`-std=ios-metal2.1`): Global 1865 из 1865,
VotV 12 235 из 12 235 (VS, PS, CS; не собираются только 20 GS, как выше). С тегом SPIRV-Cross
`2021-01-15` из исходников 188 VS VotV падали с `invalid return type … for vertex function`: эта
версия выкидывает `gl_Position` из выхода. Пакет Debian с тем же номером версии этого не делал, поэтому
первые прогоны были чистыми. Начиная с `vulkan-sdk-1.3.296.0` всё собирается, этот тег и закреплён.

## Проверка на устройстве (iPhone 17 Pro, iOS 27 beta)

Проба 0.2 (`tools/ios/MetalProbe`) на iPhone18,2, A19 Pro: `MTLGPUFamilyApple9`, argument buffers Tier 2,
BC-текстуры поддерживаются. Весь прогон 492 с. Драйвер собрал библиотеки для всех VS, PS и CS, кроме одного.
Все ошибки пайплайнов были в самой пробе или в одном шейдере, у игры их нет:

| что | сколько | причина | где чинить |
|---|---:|---|---|
| PS: `color output does not have enough components` | 27 | проба брала RGBA для выхода `float`/`float2` | проба 0.3; в движке формат цели задаёт UE |
| VS: `writes render_target_array_index but inputPrimitiveTopology is not specified` | 186 | слоёные тени точечных источников | проба 0.3; **MetalRHI тоже должен ставить `inputPrimitiveTopology`** |
| CS Global 01149 (TAA, атомики в 2D-текстуре): abort в валидации дескриптора | 1 | до MSL 3.1 SPIRV-Cross эмулирует атомики текстуры буфером-двойником | MSL 3.1 для таких шейдеров (`Layout::image_atomics`), iOS 17+ |

Все 21 PS ландшафта с argument buffers собрали пайплайн. Под Wine 01149 на MSL 3.1 компилируется.

Проба 0.3 на том же телефоне: Global без ошибок (01149 на MSL 3.1 собрал пайплайн), VotV: 2468/2468 VS,
9749/9751 PS, 16/16 CS. Оставшиеся 2 PS пишут `float3`, а проба ставила RGBA; в 0.4 для `float3` стоит
`RG11B10Float`. Повторный прогон занял 16 с вместо 492 с: драйвер кэширует собранные шейдеры. Значит,
игре на первом запуске нужно около 8 минут на шейдеры, дальше секунды, пока система не сбросит кэш
(переустановка приложения, обновление iOS). Чтобы не зависеть от системного кэша, движку стоит хранить
собранное в `MTLBinaryArchive` или в своём кэше рядом с импортированным pak.

## Что дальше

1. Шаги 1–3 и часть шага 4 сделаны (выше). Пункт 1 повторяется на каждой новой версии игры.
2. Шаг 3, остаток: линковка в `metallib` и проверка на устройстве (особенно 21 шейдер с argument
   buffers).
3. Шаг 4, часть с движком: из `layout.json` заполнить `FMetalCodeHeader` (нужны исходники UE 4.27, их
   здесь нет).
4. Шаг 5: архив `SF_METAL_MRT` с теми же хешами и привязка параметров в шейдер-картах.

## Шаг 3 на своём маке

Всё на машине игрока, со своей копией игры:

```
# 1. Достать архивы шейдеров из pak (можно прямо из 7z, без распаковки pak на диск)
7zz e -so game.7z '*/VotV-WindowsNoEditor.pak' -r | python3 -I tools/shaders/pak_stream_extract.py index  work/sparse.pak VotV/Content/ShaderArchive-VotV-SF_VULKAN_SM5.ushaderbytecode
7zz e -so game.7z '*/VotV-WindowsNoEditor.pak' -r | python3 -I tools/shaders/pak_stream_extract.py extract work/sparse.pak work/arch VotV/Content/ShaderArchive-VotV-SF_VULKAN_SM5.ushaderbytecode
# 2. SPIR-V, затем MSL с раскладкой Metal
python3 -I tools/shaders/shader_archive.py spirv work/arch/ShaderArchive-VotV-SF_VULKAN_SM5.ushaderbytecode work/spv
python3 -I tools/shaders/metal_remap.py work/spv work/msl --argument-buffers-over-limit
# 3. Компилятор Metal (Xcode, или metal.exe из Metal Developer Tools for Windows через --compiler),
#    в выводе только счётчики и тексты ошибок без исходника
python3 -I tools/shaders/metal_compile_check.py work/msl
```

Нужны `spirv-cross` (`brew install spirv-cross`), 7-Zip (`brew install sevenzip`) и `pip install lz4`.
Этот шаг не выносится в GitHub Actions: workflow, который сам скачивает игру на раннер публичного
репозитория, противоречит правилу BYOA, а все результаты здесь — производные контента игры.

## Правила

- Шейдеры, `.spv`, `.metal` и `metallib` из игры — это контент игры. В репозиторий не коммитятся
  (BYOA), собираются у игрока из его копии.
- Сам переводчик и таблицы соответствия раскладок — наш код, его коммитить можно.
