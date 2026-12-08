"""Writes docs/ios/NATIVES-VotV.md: every /Script/VotV symbol, its use in cooked content, body status, 0.9 diff.
Usage: python3 -I gen_natives_doc.py <refl010.json> <refl090.json> <script_imports.json> <module_dir> <out.md>"""
import json, re, sys, pathlib
r10, r09, imp, mod, out = sys.argv[1:6]
R10 = {c['name']: c for c in json.load(open(r10))['classes']}
R09 = {c['name']: c for c in json.load(open(r09))['classes']}
uses = json.load(open(imp)).get('/Script/VotV', {})
src = "\n".join(p.read_text() for p in sorted(pathlib.Path(mod, 'Private').glob('*.cpp')))

def sig(f): return [(p['name'], p['gen'], p['flags']) for p in f['params']]
def body(cls, fn):
    m = re.search(r'\bU%s::%s\(' % (re.escape(cls), re.escape(fn)), src)
    if not m: return None
    end = src.find('\n}\n', m.end())
    return src[m.end():end]
def status(cls, fn, native_event):
    if native_event: return 'интерфейс (тело в BP)'
    b = body(cls, fn)
    if b is None: return '**нет тела**'
    if 'VOTV_TODO_STUB' in b and 'TODO(stub)' in b: return 'заглушка'
    if 'VOTV_TODO_STUB' in b: return 'заглушка'
    if 'TODO(verify' in b: return 'написано, TODO(verify)'
    return 'написано'
def used(cls, fn):
    u = uses.get(f'{cls}:{fn}')
    return len(u['users']) if u else 0

rows, tally = [], {}
for name in sorted(R10, key=str.lower):
    c = R10[name]; c9 = R09.get(name)
    f9 = {f['name']: f for f in (c9 or {}).get('functions', [])}
    is_iface = 'Interface' in (c.get('super') or '')
    rows.append(f"\n### {name}\n\nБазовый класс `{(c.get('super') or '').split('.')[-1]}`. "
                f"{'Есть в 0.9.0-n.' if c9 else 'Новый в 0.10.'}\n")
    rows.append("| Функция | Ссылок в контенте | Статус | 0.9 → 0.10 |\n|---|---:|---|---|")
    for f in sorted(c['functions'], key=lambda f: f['name'].lower()):
        st = status(name, f['name'], is_iface)
        tally[st] = tally.get(st, 0) + 1
        d = 'новая' if f['name'] not in f9 else ('сигнатура изменена' if sig(f9[f['name']]) != sig(f) else '')
        rows.append(f"| `{f['name']}` | {used(name, f['name'])} | {st} | {d} |")
    for gone in sorted(set(f9) - {f['name'] for f in c['functions']}):
        rows.append(f"| ~~`{gone}`~~ | 0 | удалена в 0.10 | удалена |")

head = f"""# /Script/VotV: восстановленные нативы (блокер №0)

Сгенерировано `tools/reverse/gen_natives_doc.py`. Цель: VotV 0.10.0_2 (`VotV-Win64-Shipping.exe`), сравнение с 0.9.0-n.

**Ничего из этого не компилировалось и не запускалось.** В этой среде нет UE 4.27.

## Откуда что взято
- **Список символов:** импорты `/Script/VotV` во всех cooked-ассетах игрока (BYOA), {len(uses)} записей.
- **Сигнатуры:** рефлексия UHT из exe (`FClassParams`, `FFunctionParams`, `FPropertyParamsBase`): имена, типы, флаги параметров и функций. Это интерфейс, без кода игры.
- **Тела:** написаны заново по смыслу имён и параметров (clean-room). Машинный код exe не декомпилировался и не переносился.
- **Данные игры** в репозиторий не попадают. Для `returnMeshTemplateData` и `translateAriral` их в exe не оказалось (см. «Что выяснилось по exe»).

## Сводка
- Классов: {len(R10)} (в 0.9.0-n: {len(R09)}). Функций: {sum(len(c['functions']) for c in R10.values())} (в 0.9.0-n: {sum(len(c['functions']) for c in R09.values())}).
- Структура `FDataUnitBrokenDownComposite` (24 байта). Enum'ов в модуле нет.
- Статусы: {', '.join(f'{k} — {v}' for k, v in sorted(tally.items()))}.

«написано» значит, что тело правдоподобно, но не сверено с поведением ПК-версии. «TODO(verify)» отмечает места, где догадка особенно шаткая.

## Что осталось
1. Всё с пометкой TODO(verify) проверить в игре на устройстве: формулы написаны по смыслу, поведение ПК-версии не сверялось.
2. `mn_player1__CPP` (движение игрока) — самая рискованная догадка, проверять первой.
3. Формат сейвов `CompressedSaveLoadLib` свой, сейвы с ПК не загрузятся.
4. `cppInterface`: тела событий в Blueprint, C++ не нужен. Проверить при сборке, что UHT генерирует пустые `_Implementation`.

## Что выяснилось по exe
- `returnMeshTemplateData` вопреки имени не отдаёт данные мешей: на ПК он собирает отпечаток железа (запрос SMBIOS UUID и `\\\\.\\PhysicalDrive0` за ложными строками ошибок «UnionMesh»). Извлекать из exe нечего. На iOS возвращается стабильный идентификатор установки.
- `translateAriral` на ПК только копирует строку (обычное присваивание `FString`), перевод делается в Blueprint. Таблицы слов в exe нет.
- `getMachineID` на ПК отдаёт шестнадцатеричную строку (`%02x`).
- База нод MagicNode — `UMagicNode` из `/Script/MagicNodeRuntime`. Своя замена модуля лежит в `src/Plugins/VotVPluginStubs`.
"""
pathlib.Path(out).write_text(head + "\n## Символы\n" + "\n".join(rows) + "\n")
print(tally)
