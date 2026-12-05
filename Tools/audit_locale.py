"""Find English player-facing strings that have no Russian translation.

Run it after any change that adds or rewords text:

    python3 Tools/audit_locale.py                 # summary by game section
    python3 Tools/audit_locale.py --list          # every untranslated string
    python3 Tools/audit_locale.py --csv out.csv   # full table for the registry
    python3 Tools/audit_locale.py --baseline docs/localization/audit-baseline.json --fail-on-new

What it reads:

* every TEXT("...") literal in Source/RobotDuel (tests, reviews, asset
  authoring and diagnostics are skipped: they never reach the screen);
* the text fields of Content/Data/*.json (name, desc, shortName, ...).

Each literal is sorted into one of three kinds:

* ui: drawn by a HUD call on the same line (Text, TextButton, MenuHeader,
  Notify, Toast, ...) or reads like prose (two or more words, lower case);
* tech: an identifier, path, asset or log/config/console text;
* maybe: everything else. These are listed separately for a person to check.

A string counts as translated when FRobotLocale::Tr (its Python copy in
Tools/check_dynamic_locale.py) gives a result without Latin words other than
the agreed ones (MK, HP, LMB, key names, roman numerals, ...). A template with
%s/%d is tried as written, then with sample arguments. The game is not run:
this is a static estimate, not a visual check.

Two hand-kept lists sit next to the registry:

* docs/localization/audit-ignore.json: strings a person checked and found
  technical (file regex, text regex, reason);
* docs/localization/audit-samples.json: lines as the game assembles them at
  run time (weather, module status), which no single literal shows.

--pending takes another ru.json or a git ref such as
origin/feature/duel-008-lab-localization, so strings an open PR translates are
counted apart and not done twice.

The script only reads files. It exits with 1 only with --fail-on-new, when an
untranslated ui string is missing from the baseline.
"""
from pathlib import Path
import argparse
import csv
import importlib.util
import json
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "Source" / "RobotDuel"
DATA = ROOT / "Content" / "Data"
CATALOG = DATA / "Localization" / "ru.json"

SKIP_FILE = re.compile(r"(Test|Tests|Review|Author|Check|Diagnostics|Locale|Art|Shapes|Fit|Mesh|Preview|TestDuel)\.(cpp|h)$")
DATA_FIELDS = {"name", "desc", "shortName", "rankNames", "text", "names", "rewardName",
               "levelNames", "detail", "enemy", "question"}
SKIP_DATA = {"Localization"}

# A call on the line that puts its text on the screen.
UI_CALL = re.compile(
    r"\b(Text|TextButton|TextCentered|TextRight|TextFit|MenuHeader|MenuMeasure|MenuButton|MenuText|Notify|Toast|"
    r"ShowMessage|Announce|Banner|AddLine|PushLine|AddFeed|Feed|KillFeed|Say|Hint|Tooltip|SetTip|Caption|Shown|"
    r"Tr|TrLine|Format|DrawText|DrawLabel|Label|Headline|Prompt|PushNote|Note|Message|Popup|Center|Centered)\s*\("
    r"|\b(Label|Title|Desc|Hint|Tip|Reason|Message|Msg|Caption|Header|Headline|Status|Note|Prompt|Line)\w*\s*(=|\+=)(?!=)")
TECH_CALL = re.compile(
    r"UE_LOG|UE_CLOG|ensure|checkf|\bcheck\(|LoadObject|FindObject|StaticLoad|ConstructorHelpers|"
    r"FSoftObjectPath|FPaths|GConfig|GetConfig|IConsoleManager|ConsoleCommand|ExecCmd|Exec\(|"
    r"SetScalarParameter|SetVectorParameter|SetTextureParameter|SetFloatParameter|Parameter|"
    r"FName\(|NAME_|GetStringField|GetNumberField|GetArrayField|GetObjectField|GetBoolField|TryGet\w*Field|"
    r"SetStringField|SetNumberField|SetBoolField|SetArrayField|SetObjectField|HasField|"
    r"CreateDefaultSubobject|NewObject|SpawnActor|Tags\.|ActorHasTag|ComponentHasTag|FParse|"
    r"IFileManager|FFileHelper|PlatformMisc|CommandLine|Switch\(|FCommandLine|Socket|Bone|"
    r"AddMapping|InputAction|BindAction|BindAxis|RPC|Steam\w*\(|SessionSettings|Settings\.Set|Settings\.Get|"
    r"TAutoConsoleVariable|FAutoConsole|\bCheck\(|\bExpect\w*\(|\bTest\w*\(|AddError|AddWarning|AddInfo|"
    r"Diagnostics|\bEvent\(|MaterialSlotName|Contains\(|StartsWith\(|EndsWith\(|Equals\(|Code\b|Expression|"
    r"OutputLog|TRACE|Stat\w*Cycle|Profil|TagSurface|Hints?\[\]|SurfaceHint|"
    r"\bFail\(|OutWhy|Printf\(TEXT\(\"[^\"]*=%|Logf\(|FPlatformMisc::LocalPrint|\bWhy\s*[+=]|Problem|Validate|Material\w*\(|MakeMaterial|Physical")
SHADER = re.compile(r";|\bfloat[234]?\b|\breturn\b|\bsaturate\(|\blerp\(")
PATH_LIKE = re.compile(r"^/|\\|\.(json|png|wav|uasset|umap|ini|txt|csv|log|exe|ogg|fbx)\b|^[A-Za-z]:")
IDENT = re.compile(r"^[A-Za-z0-9_.:/\-\[\]#+]*$")
LITERAL = re.compile(r'TEXT\("((?:[^"\\]|\\.)*)"\)')

ALLOWED = {
    "MK", "HP", "LMB", "RMB", "MMB", "WASD", "EMP", "FPS", "OK", "AI", "ID", "UI", "HUD", "RGB",
    "HDR", "DLSS", "FSR", "TAA", "TSR", "FXAA", "MSAA", "SSAO", "VSYNC", "V-SYNC", "DPI",
    "ESC", "BACKSPACE", "TAB", "SHIFT", "CTRL", "ALT", "SPACE", "ENTER", "F1", "F2", "F3", "F4", "F5", "F6",
    "F7", "F8", "F9", "F10", "F11", "F12", "STEAM", "UNREAL", "ROBOT", "DUEL", "DISCORD", "PC",
    "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X", "XP", "PVP", "PVE", "LAN", "IP",
    "UDP", "TCP", "QE", "MULE", "DX11", "DX12", "VULKAN", "SM5", "SM6", "PS", "XBOX", "RTX", "GPU", "CPU", "RAM", "VRAM",
}
LATIN_WORD = re.compile(r"[A-Za-z][A-Za-z'\-]*")
SPEC = re.compile(r"%[-+#0]*\d*(?:\.\d+)?(?:hh|ll|[hljztL])?[diouxXfFeEgGaAcspn]")

SECTIONS = [
    (1, "Главное меню и настройки", r"VideoSettings|AudioSettings|AimSettings|Settings|Controls|Keybind|MenuHUD|Menu\b|Launcher"),
    (2, "Выбор карт и режимов", r"DuelGameMode|MapSelect|ModeSelect|Arena\b|ArenaLayout|BotMatch"),
    (3, "Ангар и магазин", r"Shop|Hangar|Fusion|Cosmetics|Garage|Armory|PartLock|GunWear|Loadout"),
    (4, "Оружие, роботы, модули и оборудование", r"Modules|Weapon(?!Range)|Chassis|Legs|Reactor|Gear|Guns?\b"),
    (5, "Характеристики и описания", r"HudIcons|Stats|Codex(?!HUD)"),
    (6, "Контракты и задания", r"Contracts|Mastery|Campaign"),
    (7, "Перки и улучшения", r"Perks|CodexHUD|Upgrade"),
    (8, "Боевой интерфейс", r"DuelHUD|HudInput|TeamTable|SectorControl|Objectives|Weather|Pawn|Cockpit|HeatCues|Reticle|AimZoom|DamageFeedback|City|Desert|Mars|Tropical|Village|Winter|Alesino|Autumn"),
    (9, "Результаты боя", r"Rewards|Results|Scoreboard|War\b"),
    (10, "Сетевой интерфейс и лобби", r"Online|Lobby|Session|Net\b"),
    (11, "Подсказки, уведомления и ошибки", r"Combat|DroneRestore|PlayerController|Notif|Hints|ControlHints|Profile"),
    (12, "Лаборатории и Factory Assault", r"Lab|FactoryLane|Factory|Mule|WeaponRange|CoreDamagePreview|Tactical"),
]
DATA_SECTION = {
    "chassis": 4, "legs": 4, "reactor": 4, "armor": 4, "guns": 4, "modules": 4, "shoulder": 4,
    "perks": 7, "codex": 7, "contracts": 6, "campaigns": 6, "mastery": 6, "ranks": 9, "rankNames": 9,
    "ai": 2, "arenaLayouts": 2, "maps": 2, "modes": 2, "cosmetics": 3, "banners": 3, "emblems": 3,
    "titles": 3, "rarities": 3, "fusion": 3, "tactics": 12, "stand": 12,
}


def load_locale_copy():
    spec = importlib.util.spec_from_file_location("check_dynamic_locale", ROOT / "Tools" / "check_dynamic_locale.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def unescape(text):
    return (text.replace("\\n", "\n").replace("\\t", "\t").replace('\\"', '"').replace("\\'", "'")
            .replace("\\\\", "\\"))


def section_of_file(name):
    stem = name.rsplit(".", 1)[0].removeprefix("Robot")
    for number, title, pattern in SECTIONS:
        if re.search(pattern, stem):
            return number, title
    return 0, "Прочее"


def section_by_number(number):
    for n, title, _ in SECTIONS:
        if n == number:
            return n, title
    return 0, "Прочее"


def latin_words(text):
    text = SPEC.sub(" ", text.replace("%%", " "))
    words = []
    for word in LATIN_WORD.findall(text):
        bare = word.strip("'-")
        if not bare or bare.upper() in ALLOWED or len(bare) == 1:
            continue
        words.append(bare)
    return words


def kind_of(text, line):
    """ui, tech or maybe for one literal on its source line."""
    words = latin_words(text)
    if not words:
        return "tech"  # nothing to translate: numbers, symbols, allowed abbreviations
    if SHADER.search(text) and re.search(r"[=();]", text):
        return "tech"
    if PATH_LIKE.search(text) or "_" in text and " " not in text.strip():
        return "tech"
    if TECH_CALL.search(line) and not UI_CALL.search(line):
        return "tech"
    if re.fullmatch(r"#[0-9A-Fa-f]{3,8}", text) or IDENT.match(text) and "." in text.strip(".") and " " not in text:
        return "tech"  # colour or dotted parameter name such as "User.Velocity"
    if re.fullmatch(r"[A-Z]{1,3}[A-Z][a-z]\w*|[A-Z][a-z]+(?:[A-Z][a-z0-9]*)+", text):
        return "tech"  # mesh or class name such as "VBark", "CWAlienMetal", "MRRailCap", "FRobotMenuAudio"
    if re.search(r"\b\w+=%|\b[a-z]+_[a-z_]+=", text):
        return "tech"  # key=value statistics line for a log file
    if IDENT.match(text) and not re.search(r"[A-Z]{2,}", text) and re.search(r"[a-z][A-Z]|^[a-z]", text):
        return "tech"  # camelCase or lower-case key such as "incMg", "armL"
    if text != text.strip() or text.startswith((",", ";", ":")):
        return "maybe"  # a piece glued to other text; the full line is what Tr sees
    if UI_CALL.search(line):
        return "ui"
    if len(words) >= 2 and re.search(r"[a-z]{2,}", text) and " " in text.strip():
        return "ui"
    if re.fullmatch(r"[A-Z][A-Z \-:!?.%]+", text.strip()) and len(text.strip()) >= 3:
        return "ui"  # caps label such as "SHOP"
    return "maybe"


def scan_source():
    found = []
    for path in sorted(SOURCE.rglob("*")):
        if path.suffix not in (".cpp", ".h") or SKIP_FILE.search(path.name):
            continue
        number, title = section_of_file(path.name)
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        in_block = False
        for index, line in enumerate(lines, 1):
            stripped = line.strip()
            if in_block:
                if "*/" in stripped:
                    in_block = False
                continue
            if stripped.startswith("/*") and "*/" not in stripped:
                in_block = True
                continue
            if stripped.startswith("//"):
                continue
            start = index - 1
            while start > 0 and index - start < 6 and not lines[start - 1].rstrip().endswith((";", "{", "}")):
                start -= 1
            context = " ".join(lines[start:index])
            for match in LITERAL.finditer(line):
                text = unescape(match.group(1))
                if not text.strip():
                    continue
                found.append({
                    "text": text, "where": f"{path.relative_to(ROOT).as_posix()}:{index}",
                    "file": path.name, "section": number, "section_name": title,
                    "kind": kind_of(text, context),
                })
    return found


def scan_data():
    found = []
    for path in sorted(DATA.rglob("*.json")):
        if any(part in SKIP_DATA for part in path.parts):
            continue
        data = json.loads(path.read_text(encoding="utf-8-sig"))
        default = 12 if "Tactics" in path.parts else 3 if "Cosmetics" in path.parts else 0

        def walk(node, trail):
            if isinstance(node, dict):
                for key, value in node.items():
                    walk(value, trail + [key])
            elif isinstance(node, list):
                for value in node:
                    walk(value, trail)
            elif isinstance(node, str) and trail and trail[-1] in DATA_FIELDS and node.strip():
                top = next((t for t in trail if t in DATA_SECTION), None)
                number = DATA_SECTION.get(top, default) if top else default
                if not number:
                    number = 4
                number, title = section_by_number(number)
                kind = "tech" if (IDENT.match(node) and re.search(r"[a-z][A-Z]|_|^[a-z]+$", node)) else "ui"
                if not latin_words(node):
                    kind = "tech"
                found.append({
                    "text": node, "where": f"{path.relative_to(ROOT).as_posix()}:{'.'.join(trail)}",
                    "file": path.name, "section": number, "section_name": title, "kind": kind,
                })

        walk(data, [])
    return found


def sample_args(text, word):
    """The template with numbers for numeric tokens and word for %s."""
    return SPEC.sub(lambda m: word if m.group(0)[-1] == "s" else "7", text)


def status_of(loc, table, prepared, text):
    if text in table:
        return ("full" if not latin_words(table[text]) else "partial"), table[text]
    shown = loc.translate(table, prepared, text)
    if shown == text and SPEC.search(text):
        # A %s is usually a number, a roman tier or a name the game already translated.
        for word in ("7", "I", "Ворон"):
            filled = sample_args(text, word)
            shown = loc.translate(table, prepared, filled)
            if shown != filled:
                text = filled
                break
        else:
            return "none", ""
    if shown == text:
        return "none", ""
    left = latin_words(shown)
    if not left:
        return "full", shown
    return ("partial" if len(left) < len(latin_words(text)) else "none"), shown


def catalog_checks(loc, text):
    table, repeated = loc.load_catalog(text)
    token_mismatch = []
    same_as_key = []
    for key, value in table.items():
        if sorted(SPEC.findall(key)) != sorted(SPEC.findall(value)):
            token_mismatch.append(key)
        if value == key and latin_words(key):
            same_as_key.append(key)
    lower = {}
    case_twins = []
    for key in table:
        folded = key.strip().casefold()
        if folded in lower and table[lower[folded]].strip().casefold() != table[key].strip().casefold():
            case_twins.append([lower[folded], key])
        lower.setdefault(folded, key)
    return table, {"repeated_keys": repeated, "token_mismatch": token_mismatch,
                   "value_equals_english_key": same_as_key, "case_twins_differ": case_twins}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--list", action="store_true", help="print every untranslated ui/maybe string")
    parser.add_argument("--csv", help="write every candidate string with its status")
    parser.add_argument("--missing-only", action="store_true", help="with --csv: only strings that still need work")
    parser.add_argument("--json", help="write the summary and untranslated strings")
    parser.add_argument("--baseline", help="JSON list of accepted untranslated texts")
    parser.add_argument("--write-baseline", help="save the current untranslated ui texts as a baseline")
    parser.add_argument("--pending", action="append", default=[],
                        help="ru.json of an open PR, or its git ref (origin/feature/x): strings it "
                             "translates are marked in_open_pr")
    parser.add_argument("--ignore", default=str(ROOT / "docs" / "localization" / "audit-ignore.json"),
                        help="JSON list of {file, text, reason}: strings checked by a person and found technical")
    parser.add_argument("--samples", default=str(ROOT / "docs" / "localization" / "audit-samples.json"),
                        help="JSON list of {section, where, text}: lines as the game assembles them at run time")
    parser.add_argument("--fail-on-new", action="store_true", help="exit 1 when a ui string is new and untranslated")
    args = parser.parse_args()

    loc = load_locale_copy()
    table, checks = catalog_checks(loc, CATALOG.read_text(encoding="utf-8-sig"))
    prepared = loc.prepare(table)

    pending = []
    for path in args.pending:
        if Path(path).exists():
            text = Path(path).read_text(encoding="utf-8-sig")
        else:
            text = subprocess.run(["git", "-C", str(ROOT), "show", f"{path}:Content/Data/Localization/ru.json"],
                                  check=True, capture_output=True).stdout.decode("utf-8-sig")
        merged = dict(table)
        merged.update(json.loads(text))
        pending.append((path, merged, loc.prepare(merged)))
    ignored = []
    if args.ignore and Path(args.ignore).exists():
        ignored = [(re.compile(i["file"]), re.compile(i["text"], re.S), i["reason"])
                   for i in json.loads(Path(args.ignore).read_text(encoding="utf-8"))]

    rows = scan_source() + scan_data()
    if args.samples and Path(args.samples).exists():
        for sample in json.loads(Path(args.samples).read_text(encoding="utf-8")):
            number, title = section_by_number(sample["section"])
            rows.append({"text": sample["text"], "where": "sample: " + sample["where"], "file": "samples",
                         "section": number, "section_name": title, "kind": "ui"})
    for row in rows:
        for file_re, text_re, reason in ignored:
            if file_re.search(row["where"]) and text_re.fullmatch(row["text"]):
                row["kind"] = "tech"
                break
    unique = {}
    for row in rows:
        key = (row["text"], row["section"])
        if key in unique:
            unique[key]["where"] += "; " + row["where"]
            if row["kind"] == "ui" or (row["kind"] == "maybe" and unique[key]["kind"] == "tech"):
                unique[key]["kind"] = row["kind"]
            continue
        unique[key] = dict(row)
    for row in unique.values():
        if row["kind"] == "tech":
            row["status"], row["shown"] = "skip", ""
            continue
        row["status"], row["shown"] = status_of(loc, table, prepared, row["text"])
        for name, merged, merged_prepared in pending:
            if row["status"] != "full" and status_of(loc, merged, merged_prepared, row["text"])[0] == "full":
                row["status"] = "in_open_pr"
                row["shown"] = name

    summary = {}
    for row in unique.values():
        if row["kind"] == "tech":
            continue
        bucket = summary.setdefault((row["section"], row["section_name"]),
                                    {"ui": {"full": 0, "in_open_pr": 0, "partial": 0, "none": 0},
                                     "maybe": {"full": 0, "in_open_pr": 0, "partial": 0, "none": 0}})
        bucket[row["kind"]][row["status"]] += 1

    print("Раздел: ui всего / переведено / в открытых PR / частично / нет | под вопросом без перевода")
    total = {"full": 0, "in_open_pr": 0, "partial": 0, "none": 0}
    for (number, title), bucket in sorted(summary.items()):
        ui = bucket["ui"]
        count = sum(ui.values())
        for k in total:
            total[k] += ui[k]
        print(f"{number:>2} {title}: {count} / {ui['full']} / {ui['in_open_pr']} / {ui['partial']} / {ui['none']} | {bucket['maybe']['none'] + bucket['maybe']['partial']}")
    count = sum(total.values())
    percent = 100.0 * total["full"] / count if count else 100.0
    print(f"Итого ui: {count}, переведено {total['full']} ({percent:.1f}%), в открытых PR {total['in_open_pr']}, "
          f"частично {total['partial']}, нет {total['none']}")
    for name, items in checks.items():
        print(f"Словарь, {name}: {len(items)}")

    missing = [r for r in unique.values() if r["kind"] != "tech" and r["status"] not in ("full", "in_open_pr")]
    missing.sort(key=lambda r: (r["section"], r["kind"] != "ui", r["where"]))
    if args.list:
        for row in missing:
            print(f"[{row['section']:>2}] {row['kind']:<5} {row['status']:<7} {row['where'].split('; ')[0]}  {row['text']!r}")

    if args.csv:
        with open(args.csv, "w", newline="", encoding="utf-8-sig") as handle:
            writer = csv.writer(handle)
            writer.writerow(["section", "section_name", "kind", "status", "text", "shown_ru", "where"])
            chosen = missing if args.missing_only else unique.values()
            for row in sorted(chosen, key=lambda r: (r["section"], r["kind"], r["status"], r["text"])):
                writer.writerow([row["section"], row["section_name"], row["kind"], row["status"],
                                 row["text"], row["shown"], row["where"]])

    if args.json:
        Path(args.json).write_text(json.dumps({
            "ui_total": count, "ui_full": total["full"], "ui_in_open_pr": total["in_open_pr"],
            "ui_partial": total["partial"], "ui_none": total["none"],
            "sections": [{"section": n, "name": t, **b} for (n, t), b in sorted(summary.items())],
            "catalog_checks": checks,
            "untranslated": [{k: r[k] for k in ("section", "kind", "status", "text", "where")} for r in missing],
        }, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")

    ui_missing = sorted({r["text"] for r in missing if r["kind"] == "ui"})
    if args.write_baseline:
        Path(args.write_baseline).write_text(json.dumps(ui_missing, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    if args.fail_on_new:
        known = set(json.loads(Path(args.baseline).read_text(encoding="utf-8"))) if args.baseline else set()
        new = [t for t in ui_missing if t not in known]
        for text in new:
            print(f"Новая строка без перевода: {text!r}")
        if checks["repeated_keys"] or checks["token_mismatch"]:
            print("Ошибка словаря: повторённые ключи или несовпадение %-токенов")
            return 1
        return 1 if new else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
