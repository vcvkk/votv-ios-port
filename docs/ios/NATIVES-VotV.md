# /Script/VotV: восстановленные нативы (блокер №0)

Сгенерировано `tools/reverse/gen_natives_doc.py`. Цель: VotV 0.10.0_2 (`VotV-Win64-Shipping.exe`), сравнение с 0.9.0-n.

**Ничего из этого не компилировалось и не запускалось.** В этой среде нет UE 4.27.

## Откуда что взято
- **Список символов:** импорты `/Script/VotV` во всех cooked-ассетах игрока (BYOA), 71 записей.
- **Сигнатуры:** рефлексия UHT из exe (`FClassParams`, `FFunctionParams`, `FPropertyParamsBase`): имена, типы, флаги параметров и функций. Это интерфейс, без кода игры.
- **Тела:** написаны заново по смыслу имён и параметров (clean-room). Машинный код exe не декомпилировался и не переносился.
- **Данные игры** в репозиторий не попадают. Для `returnMeshTemplateData` и `translateAriral` их в exe не оказалось (см. «Что выяснилось по exe»).

## Сводка
- Классов: 8 (в 0.9.0-n: 3). Функций: 82 (в 0.9.0-n: 41).
- Структура `FDataUnitBrokenDownComposite` (24 байта). Enum'ов в модуле нет.
- Статусы: интерфейс (тело в BP) — 5, написано — 40, написано, TODO(verify) — 37.

«написано» значит, что тело правдоподобно, но не сверено с поведением ПК-версии. «TODO(verify)» отмечает места, где догадка особенно шаткая.

## Что осталось
1. Всё с пометкой TODO(verify) проверить в игре на устройстве: формулы написаны по смыслу, поведение ПК-версии не сверялось.
2. `mn_player1__CPP` (движение игрока) — самая рискованная догадка, проверять первой.
3. Формат сейвов `CompressedSaveLoadLib` свой, сейвы с ПК не загрузятся.
4. `cppInterface`: тела событий в Blueprint, C++ не нужен. Проверить при сборке, что UHT генерирует пустые `_Implementation`.

## Что выяснилось по exe
- `returnMeshTemplateData` вопреки имени не отдаёт данные мешей: на ПК он собирает отпечаток железа (запрос SMBIOS UUID и `\\.\PhysicalDrive0` за ложными строками ошибок «UnionMesh»). Извлекать из exe нечего. На iOS возвращается стабильный идентификатор установки.
- `translateAriral` на ПК только копирует строку (обычное присваивание `FString`), перевод делается в Blueprint. Таблицы слов в exe нет.
- `getMachineID` на ПК отдаёт шестнадцатеричную строку (`%02x`).
- База нод MagicNode — `UMagicNode` из `/Script/MagicNodeRuntime`. Своя замена модуля лежит в `src/Plugins/VotVPluginStubs`.

## Символы

### bpCodeLib

Базовый класс `BlueprintFunctionLibrary`. Есть в 0.9.0-n.

| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |
|---|---:|---|---|
| `areaOfCirclesIntersection_distance` | 2 | написано |  |
| `areaOfCirclesIntersection_points` | 1 | написано |  |
| `BoundingBox2D` | 1 | написано, TODO(verify) | сигнатура изменена |
| `BoundingBox2DPoints` | 3 | написано | сигнатура изменена |
| `boyoancy` | 1 | написано, TODO(verify) | сигнатура изменена |
| `boyoancyForce` | 0 | написано, TODO(verify) |  |
| `bringWindowToFront` | 1 | написано |  |
| `canBoxFitInBox` | 1 | написано |  |
| `CaptureComponent2D_DeProject` | 0 | написано |  |
| `duplicateObjectWithTransform` | 2 | написано |  |
| `GetAllAttachedActors` | 1 | написано |  |
| `getAudioComponents` | 1 | написано, TODO(verify) |  |
| `getComponentObjectByName` | 4 | написано |  |
| `getMachineID` | 0 | написано, TODO(verify) |  |
| `getMotion` | 0 | написано, TODO(verify) |  |
| `isBoxInFrustum` | 1 | написано |  |
| `isPointInFrustum` | 2 | написано |  |
| `isPointInWater` | 2 | написано, TODO(verify) | новая |
| `isSphereInFrustum` | 0 | написано |  |
| `meshConvexVolume` | 1 | написано, TODO(verify) |  |
| `meshConvexVolume2` | 3 | написано |  |
| `processPhysImpact` | 1 | написано, TODO(verify) |  |
| `returnMeshTemplateData` | 2 | написано, TODO(verify) |  |
| `rugGen` | 2 | написано, TODO(verify) |  |
| `scrapingMath` | 1 | написано, TODO(verify) | сигнатура изменена |
| `setApplicationScale` | 0 | написано |  |
| `SetPhysicsAssetShapeDamping` | 1 | написано |  |
| `SetPhysicsAssetShapeSimulatePhysics` | 2 | написано |  |
| `SetPhysicsAssetShapeTransform` | 3 | написано |  |
| `tetrahedronVolume` | 0 | написано |  |
| `translateAriral` | 1 | написано |  |
| `triangleNormal` | 4 | написано, TODO(verify) |  |
| `vecBoundBox` | 2 | написано, TODO(verify) |  |
| `weightedRandomV2` | 18 | написано |  |
| `weightedRandomV2_exponent` | 3 | написано, TODO(verify) |  |
| `weightedRandomV2_lerp` | 2 | написано, TODO(verify) |  |
| ~~`stringEquation`~~ | 0 | удалена в 0.10 | удалена |

### CompressedSaveLoadLib

Базовый класс `BlueprintFunctionLibrary`. Новый в 0.10.

| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |
|---|---:|---|---|
| `LoadGameCompressed` | 10 | написано | новая |
| `SaveGameCompressed` | 8 | написано | новая |

### cppInterface

Базовый класс `Interface`. Есть в 0.9.0-n.

| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |
|---|---:|---|---|
| `enteredTheWater` | 0 | интерфейс (тело в BP) |  |
| `exitTheWater` | 0 | интерфейс (тело в BP) |  |
| `impactDamageCPP` | 0 | интерфейс (тело в BP) |  |
| `impactSquishCPP` | 0 | интерфейс (тело в BP) |  |
| `inventoryUpdateItemByteDataCPP` | 0 | интерфейс (тело в BP) | новая |

### mn_player1__CPP

Базовый класс `MagicNode`. Новый в 0.10.

| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |
|---|---:|---|---|
| `Execute` | 1 | написано, TODO(verify) | новая |

### mn_test__CPP

Базовый класс `MagicNode`. Есть в 0.9.0-n.

| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |
|---|---:|---|---|
| `Execute` | 1 | написано |  |

### mn_wrapCraterVerts__CPP

Базовый класс `MagicNode`. Новый в 0.10.

| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |
|---|---:|---|---|
| `Execute` | 2 | написано, TODO(verify) | новая |

### mn_wrapMeshPlane__CPP

Базовый класс `MagicNode`. Новый в 0.10.

| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |
|---|---:|---|---|
| `Execute` | 1 | написано, TODO(verify) | новая |

### thingsAndStuffLib

Базовый класс `BlueprintFunctionLibrary`. Новый в 0.10.

| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |
|---|---:|---|---|
| `actorDistanceToCamera` | 1 | написано, TODO(verify) | новая |
| `ActorToBytes` | 22 | написано, TODO(verify) | новая |
| `AddNumberToPropertyInObjectBytes` | 2 | написано | новая |
| `breakDownBytesToComposite` | 2 | написано, TODO(verify) | новая |
| `BytesIntoActor` | 23 | написано | новая |
| `BytesIntoObject` | 7 | написано | новая |
| `BytesIntoObjectComplete` | 0 | написано | новая |
| `distanceToPathAsVectorArray` | 0 | написано, TODO(verify) | новая |
| `doByteParametersMatchOfTheSameClass` | 0 | написано, TODO(verify) | новая |
| `doByteParametersWithPrefixMatchOfTheSameClass` | 1 | написано | новая |
| `DoesPropertyExistObjectBytes` | 1 | написано, TODO(verify) | новая |
| `getAllPropertiesFromObjectBytes` | 1 | написано | новая |
| `getBoundingBoxFromPixels` | 1 | написано, TODO(verify) | новая |
| `GetDirectionalLightComponents` | 1 | написано | новая |
| `GetInstancesWithinRadius` | 1 | написано | новая |
| `getLightIntensityAtPoint` | 4 | написано, TODO(verify) | новая |
| `GetManyPropertiesInObjectBytes` | 2 | написано | новая |
| `getPropertiesFromObjectBytesWithPrefix` | 1 | написано | новая |
| `GetPropertyFromObjectBytes` | 6 | написано | новая |
| `GetRandomLocationInRadiusRange` | 1 | написано, TODO(verify) | новая |
| `inventoryUpdateItemByteDataInterfaceCall` | 0 | написано, TODO(verify) | новая |
| `lineTraceComponentWithFaceIndex` | 0 | написано, TODO(verify) | новая |
| `lineTraceToCameraForObjects` | 1 | написано, TODO(verify) | новая |
| `locationDistanceToCamera` | 0 | написано | новая |
| `ObjectToBytes` | 9 | написано | новая |
| `ObjectToBytesComplete` | 0 | написано, TODO(verify) | новая |
| `OccludedExplosionImpulse` | 2 | написано, TODO(verify) | новая |
| `pickDataTypeBytes` | 2 | написано, TODO(verify) | новая |
| `projectPointOnXYPlaneBP` | 0 | написано, TODO(verify) | новая |
| `SetManyPropertiesInObjectBytes` | 2 | написано | новая |
| `SetPropertyInObjectBytes` | 3 | написано | новая |
| `softToActorNow` | 2 | написано | новая |
| `stringEvaluateEquation` | 2 | написано, TODO(verify) | новая |
| `tempObject` | 0 | написано | новая |
| `UpdateChristmasLights` | 1 | написано, TODO(verify) | новая |
