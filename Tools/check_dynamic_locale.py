"""Check Russian format templates without Unreal.

Two paths, matching FRobotLocale:

* format_display is Format: the caller already rendered each argument, and
  those pieces are spliced into the catalog translation. Adjacent %s and a
  name that contains a separator are not parsed out of the English sentence.
* translate is Tr: an exact entry, then a team tag ("Red 2"), then a template
  from the prepared catalog, then the kill-feed exception, then whole catalog
  phrases inside the sentence. %s copies its capture and does not translate
  it. Two argument tokens with nothing between them are ambiguous and do not
  match. A %s before a literal tries the rightmost separator first. Strings
  longer than 800 characters are left alone. The C++ cache holds at most 256
  entries; this script has no cache.
* translate_line is TrLine, for the battle log: the robot's name at the start
  of the line, and a second one after " > " or " vs ", is taken out before
  Tr and put back afterwards. A name a person typed is kept as typed. A label
  the game gave to its own robot is translated on its own.

A translation whose % tokens differ is ignored. English mode returns the
English sentence. Names are copied through.
"""
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
CATALOG = ROOT / "Content" / "Data" / "Localization" / "ru.json"
LOCALE_CPP = ROOT / "Source" / "RobotDuel" / "Private" / "RobotLocale.cpp"
CONVERSIONS = set("diouxXfFeEgGaAcspn")
SEARCH_MAX = 800
MATCH_TRIES = 64
SPLIT_CAP = 32
TAG_MAX = 12


def try_specifier(text, i):
    """A printf token starting at i, or None when the % is a literal percent."""
    if i + 1 < len(text) and text[i + 1] == "%":
        return ("esc", "%%", i + 2)
    start = i
    j = i + 1
    # Space is prose, not a flag. "60% faster" is not a specifier.
    while j < len(text) and text[j] in "-+#0":
        j += 1
    if j < len(text) and text[j] == "*":
        return None
    while j < len(text) and text[j].isdigit():
        j += 1
    if j < len(text) and text[j] == ".":
        dot = j
        j += 1
        if j < len(text) and text[j] == "*":
            return None
        while j < len(text) and text[j].isdigit():
            j += 1
        if j == dot + 1:
            return None
    if j + 1 < len(text) and text[j] in "hl" and text[j + 1] == text[j]:
        j += 2
    elif j < len(text) and text[j] in "hljztL":
        j += 1
    if j >= len(text) or text[j] not in CONVERSIONS:
        return None
    return ("arg", text[start:j + 1], j + 1)


def tokenize(text):
    out = []
    i = 0
    while i < len(text):
        if text[i] != "%":
            start = i
            while i < len(text) and text[i] != "%":
                i += 1
            out.append(("lit", text[start:i]))
            continue
        spec = try_specifier(text, i)
        if spec is None:
            out.append(("lit", "%"))
            i += 1
            continue
        kind, token, i = spec
        out.append((kind, token))
    return out


def tokens(text):
    return [item[1] for item in tokenize(text) if item[0] != "lit"]


def number_end(text, at, conv):
    end = at
    if end < len(text) and text[end] in "+-":
        end += 1
    floating = conv in "fFeEgGaA"
    digit = False
    dot = False
    while end < len(text):
        ch = text[end]
        if ch.isdigit():
            digit = True
            end += 1
            continue
        if floating and ch == "." and not dot:
            dot = True
            end += 1
            continue
        break
    if floating and end < len(text) and text[end] in "eE":
        exp = end + 1
        if exp < len(text) and text[exp] in "+-":
            exp += 1
        dig = exp
        while exp < len(text) and text[exp].isdigit():
            exp += 1
        if exp > dig:
            end = exp
    return end if digit else None


def match(toks, ti, text, pi, caps, tries):
    tries[0] += 1
    if tries[0] > MATCH_TRIES:
        return False
    if ti == len(toks):
        return pi == len(text)
    kind, value = toks[ti]
    if kind != "arg":
        lit = "%" if kind == "esc" else value
        if not text.startswith(lit, pi):
            return False
        return match(toks, ti + 1, text, pi + len(lit), caps, tries)
    if value.endswith("s"):
        if ti + 1 == len(toks):
            caps.append(text[pi:])
            return True
        nkind, nvalue = toks[ti + 1]
        if nkind == "arg":
            return False
        lit = "%" if nkind == "esc" else nvalue
        ats = []
        start = pi
        # Same bound as MatchTokens: Unreal's FString::Find clamps a start
        # past the end to the last character, so the C++ loop stops here.
        while start <= len(text) - len(lit):
            at = text.find(lit, start)
            if at < 0:
                break
            ats.append(at)
            if len(ats) > SPLIT_CAP:
                del ats[0]
            start = at + 1
        for at in reversed(ats):
            saved = len(caps)
            caps.append(text[pi:at])
            if match(toks, ti + 2, text, at + len(lit), caps, tries):
                return True
            del caps[saved:]
        return False
    end = number_end(text, pi, value[-1])
    if end is None:
        return False
    caps.append(text[pi:end])
    return match(toks, ti + 1, text, end, caps, tries)


def fill(pattern, args):
    toks = tokenize(pattern)
    need = sum(1 for kind, _ in toks if kind == "arg")
    if need != len(args):
        return None
    out = []
    index = 0
    for kind, value in toks:
        if kind == "arg":
            out.append(args[index])
            index += 1
        elif kind == "esc":
            out.append("%")
        else:
            out.append(value)
    return "".join(out)


def fill_caps(toks, caps):
    out = []
    index = 0
    for kind, value in toks:
        if kind != "arg":
            out.append("%" if kind == "esc" else value)
        else:
            if index >= len(caps):
                return None
            out.append(caps[index])
            index += 1
    if index != len(caps):
        return None
    return "".join(out)


def prepare(table):
    items = []
    for key, value in table.items():
        if "%" not in key:
            continue
        src = tokenize(key)
        dst = tokenize(value)
        if tokens(key) != tokens(value):
            continue
        if not any(kind == "arg" for kind, _ in src):
            continue
        literal = 0
        anchor = ""
        for kind, value_tok in src:
            if kind == "arg":
                continue
            lit = "%" if kind == "esc" else value_tok
            literal += len(lit)
            if not anchor and kind == "lit" and len(lit) >= 4:
                anchor = lit
        items.append((key, value, src, dst, literal, anchor))
    items.sort(key=lambda item: (-len(item[0]), item[0]))
    return items


def gear_template_keys():
    """The GearTemplates array of RobotLocale.cpp. A %s there is a name of the game."""
    found = getattr(gear_template_keys, "cache", None)
    if found is None:
        text = LOCALE_CPP.read_text(encoding="utf-8")
        block = re.search(r"GearTemplates\[\]\s*=\s*\{(.*?)\};", text, re.S)
        found = tuple(re.findall(r'TEXT\("((?:[^"\\]|\\.)*)"\)', block.group(1))) if block else ()
        gear_template_keys.cache = found
    return found


def gear_lower_keys():
    """Gear sentences that write a catalog name after a colon, in lower case."""
    found = getattr(gear_lower_keys, "cache", None)
    if found is None:
        text = LOCALE_CPP.read_text(encoding="utf-8")
        block = re.search(r"bool GearLower\(const FString& Key\)\s*\{.*?Keys\[\]\s*=\s*\{(.*?)\};", text, re.S)
        found = tuple(re.findall(r'TEXT\("((?:[^"\\]|\\.)*)"\)', block.group(1))) if block else ()
        gear_lower_keys.cache = found
    return found


def lower_start(text):
    """The dictionary form starts with a capital; after a colon it is written lower-case."""
    if not text:
        return text
    char = text[0]
    if "A" <= char <= "Z":
        return chr(ord(char) - ord("A") + ord("a")) + text[1:]
    if "\u0410" <= char <= "\u042f":
        return chr(ord(char) + 0x20) + text[1:]
    if char == "\u0401":
        return "\u0451" + text[1:]
    return text


def log_template_entries():
    """The LogTemplates array of RobotLocale.cpp: {pattern: (robot bits, kind)}."""
    found = getattr(log_template_entries, "cache", None)
    if found is None:
        text = LOCALE_CPP.read_text(encoding="utf-8")
        block = re.search(r"LogTemplates\[\]\s*=\s*\{(.*?)\n\t\};", text, re.S)
        rows = re.findall(r'\{TEXT\("((?:[^"\\]|\\.)*)"\),\s*(0x[0-9A-Fa-f]+),\s*EGameArg::(\w+)\}', block.group(1)) if block else ()
        found = {key: (int(bits, 16), kind) for key, bits, kind in rows}
        log_template_entries.cache = found
    return found


def folded_of(table):
    """Entries without a format token, keyed without case; a key that meets another is left out."""
    cache = getattr(folded_of, "cache", None)
    if cache is not None and cache[0] is table:
        return cache[1]
    folded = {}
    twice = set()
    for key, value in table.items():
        if "%" in key:
            continue
        low = key.lower()
        if low in folded:
            twice.add(low)
        else:
            folded[low] = value
    for low in twice:
        folded.pop(low, None)
    folded_of.cache = (table, folded)
    return folded


def localize_gear(table, pattern, caps):
    """Only a %s that is an exact catalog entry is a system name. Numbers stay as printed.

    A battle-log sentence (LogTemplates) copies its robots' names; a folded
    name is looked up without case; a list is translated item by item.
    """
    entry = log_template_entries().get(pattern)
    if entry is None and pattern not in gear_template_keys():
        return caps
    robots, kind = entry if entry else (0, "Exact")
    args = [(kind_tok, spec) for kind_tok, spec in tokenize(pattern) if kind_tok == "arg"]
    shown = list(caps)
    lower = pattern in gear_lower_keys()
    for i, (_kind, spec) in enumerate(args):
        if i >= len(shown) or not spec.endswith("s"):
            continue
        if entry and i < 32 and robots & (1 << i):
            continue
        if entry and kind == "List":
            items = shown[i].split(", ")
            if len(items) <= SPLIT_CAP:
                prepared = prepare(table)
                shown[i] = ", ".join(translate(table, prepared, item) for item in items)
            continue
        hit = table.get(shown[i])
        if hit is None and entry and kind == "Folded":
            hit = folded_of(table).get(shown[i].lower())
        if hit is None:
            continue
        shown[i] = lower_start(hit) if lower else hit
    return shown


def apply_template(prepared, source, not_name_led=False, table=None, lead=None):
    """not_name_led leaves out the templates that begin with %s.

    lead: the character TrLine put in place of the robot's name at the start
    of the line. A template that begins with %s must capture it alone.
    """
    if len(source) > SEARCH_MAX:
        return None
    for key, _value, src, dst, literal, anchor in prepared:
        name_led = bool(src) and src[0][0] == "arg" and src[0][1].endswith("s")
        if not_name_led and name_led:
            continue
        if literal > len(source):
            continue
        if anchor and anchor not in source:
            continue
        caps = []
        tries = [0]
        if not match(src, 0, source, 0, caps, tries):
            continue
        if lead is not None and name_led and not (caps and caps[0] == lead):
            continue
        if table is not None:
            caps = localize_gear(table, key, caps)
        body = fill_caps(dst, caps)
        if body is not None:
            return body
    return None


def blocked_words():
    """The words RobotLocale.cpp never substitutes inside a longer sentence."""
    text = LOCALE_CPP.read_text(encoding="utf-8")
    start = text.index("static const TCHAR* Block[]")
    body = text[start:text.index("};", start)]
    words = []
    at = 0
    while True:
        at = body.find('TEXT("', at)
        if at < 0:
            break
        end = body.index('")', at)
        words.append(body[at + 6:end])
        at = end
    return words


def word_char(char):
    return char.isascii() and char.isalnum()


def name_char(char):
    """A name ends where no letter or digit follows. Above ASCII everything is a letter."""
    return word_char(char) or ord(char) > 127


def all_digits(text):
    return bool(text) and all("0" <= char <= "9" for char in text)


def team_tag(source):
    """"Red 2", "Blue AI 1", "Red M-01": built in code, never in the table whole."""
    for english, russian in (("Red", "Красный"), ("Blue", "Синий")):
        if not source.startswith(english):
            continue
        rest = source[len(english):]
        if rest.startswith(" AI ") and all_digits(rest[4:]):
            return russian + " ИИ " + rest[4:]
        if rest.startswith(" M-") and all_digits(rest[3:]):
            return russian + rest
        if len(rest) >= 2 and rest[0] == " " and all_digits(rest[1:]):
            return russian + rest
    return None


def phrase_keys(table, blocked):
    # FString compares without case, so "GUNS" is held back by "Guns".
    held = {word.lower() for word in blocked}
    keys = [key for key in table if len(key) >= 4 and key.lower() not in held]
    keys.sort(key=lambda key: (-len(key), key))
    return keys


def apply_phrases(table, phrases, source):
    hits = []
    for key in phrases:
        start = 0
        while start < len(source):
            at = source.find(key, start)
            if at < 0:
                break
            end = at + len(key)
            inside = (at > 0 and word_char(source[at - 1])) or (end < len(source) and word_char(source[end]))
            if not inside and not any(not (end <= a or at >= b) for a, b, _ in hits):
                hits.append((at, end, table[key]))
            start = at + 1
    if not hits:
        return source
    hits.sort(key=lambda hit: hit[0])
    out = []
    cursor = 0
    for a, b, text in hits:
        if a < cursor:
            continue
        out.append(source[cursor:a])
        out.append(text)
        cursor = b
    out.append(source[cursor:])
    return "".join(out)


_PHRASES = {}


def phrases_of(table):
    """The phrase list of a table, rebuilt when the table gains or loses a key."""
    found = _PHRASES.get(id(table))
    if found is None or found[0] is not table or found[1] != len(table):
        found = (table, len(table), phrase_keys(table, blocked_words()))
        _PHRASES[id(table)] = found
    return found[2]


def translate(table, prepared, source, language="ru"):
    """Tr: exact entry, team tag, prepared template, kill-feed exception, phrases."""
    if language != "ru" or not source:
        return source
    if source in table:
        return table[source]
    tag = team_tag(source)
    if tag is not None:
        return tag
    found = apply_template(prepared, source, table=table)
    if found is not None:
        return found
    caps = []
    tries = [0]
    if match(tokenize("%s > %s"), 0, source, 0, caps, tries):
        return source
    if len(source) > SEARCH_MAX:
        return source
    return apply_phrases(table, phrases_of(table), source)


def show_name(table, prepared, label, person):
    """Name: a name a person typed is shown as typed, a label of the game is translated."""
    return label if person else translate(table, prepared, label)


# Sentences the game writes only about a person: no robot of the game joins,
# leaves or is removed by the host. The same list is in RobotLocale.cpp.
PERSON_TAILS = (" joined", " left: the AI takes their robot", " was removed by the host")


def ends_like_person_sentence(source):
    return any(len(source) > len(tail) and source.endswith(tail) for tail in PERSON_TAILS)


def name_at(table, prepared, source, start, people, labels):
    """The longest name that begins at start: (length, shown, typed by a person) or None."""
    def fits(name):
        end = start + len(name)
        if not name or end > len(source) or not source.startswith(name, start):
            return False
        return end == len(source) or not name_char(source[end]) or not name_char(name[-1])

    length = 0
    shown = ""
    person = False
    for name in people:
        if len(name) > length and fits(name):
            length, shown, person = len(name), name, True
    label = None
    for name in labels:
        if len(name) > length and fits(name):
            length, label = len(name), name
    if label is not None:
        shown, person = translate(table, prepared, label), False
    for end in range(min(len(source), start + TAG_MAX), start + length, -1):
        if end < len(source) and name_char(source[end]):
            continue
        tag = team_tag(source[start:end])
        if tag is None:
            continue
        length, shown, person = end - start, tag, False
        break
    return (length, shown, person) if length > 0 else None


def led_by_name(table, prepared, source, people=(), labels=()):
    """LedByName: the text begins with one of these names or with a team tag."""
    return name_at(table, prepared, source, 0, people, labels) is not None


def weapon_stat_lines(source):
    """True when the text is a weapon tooltip, not a teammate card."""
    return (
        "\nHeat " in source
        or "\nFire " in source
        or ("\nDamage " in source and "\nDamage dealt:" not in source)
        or "\nBest use " in source
        or "\nFuel jet" in source
        or "\nBlast core" in source
    )


def translate_tooltip(table, prepared, source, people=(), labels=(), language="ru"):
    """RobotNames::Tooltip.

    A weapon tooltip is several sentences: the gun, the robot, then each stat
    line. The first line is the gun even when a person is called the same
    thing. A teammate card is one sentence of several lines.
    """
    if language != "ru":
        return source
    cut = source.find("\n")
    b_split = cut >= 0 and (
        weapon_stat_lines(source)
        or led_by_name(table, prepared, source[cut + 1 :], people, labels)
    )
    if b_split:
        shown = []
        for i, line in enumerate(source.split("\n")):
            if i > 0 and led_by_name(table, prepared, line, people, labels):
                shown.append(translate_line(table, prepared, line, people, labels))
            else:
                shown.append(translate(table, prepared, line))
        return "\n".join(shown)
    return translate_line(table, prepared, source, people, labels)


def translate_line(table, prepared, source, people=(), labels=(), language="ru"):
    """TrLine: Tr for a battle-log line, with the robots' names taken out first."""
    if language != "ru" or not source or len(source) > SEARCH_MAX:
        return translate(table, prepared, source, language)
    spots = []
    lead = name_at(table, prepared, source, 0, people, labels)
    if lead:
        spots.append((0, lead[0], lead[1], lead[2]))
    start = lead[0] if lead else 0
    versus = source.find(" vs ", start)
    if versus >= 0:
        second = name_at(table, prepared, source, versus + 4, people, labels)
        if second:
            end = versus + 4 + second[0]
            if end == len(source) or source.startswith(" (", end):
                spots.append((versus + 4, second[0], second[1], second[2]))
                start = end
    arrow = source.rfind(" > ")
    if arrow >= 0 and arrow >= start:
        victim = name_at(table, prepared, source, arrow + 3, people, labels)
        if victim and arrow + 3 + victim[0] == len(source):
            spots.append((arrow + 3, victim[0], victim[1], victim[2]))
    if not spots:
        return translate(table, prepared, source)
    # "Red 2 joined": the sentence says the name is a person's, unless it is a
    # kill line whose victim is a person called "Bob joined".
    if spots[0][0] == 0 and not spots[0][3] and ends_like_person_sentence(source):
        last = spots[-1]
        if not (last[0] > 0 and last[3] and last[0] + last[1] == len(source)):
            return translate(table, prepared, source)
    if spots[0][1] == len(source):
        return spots[0][2]
    if source in table or apply_template(prepared, source, True) is not None:
        return translate(table, prepared, source)
    masked = []
    marks = []
    mark = 0xE000
    cursor = 0
    for at, length, _shown, _person in spots:
        while mark < 0xF8FF and chr(mark) in source:
            mark += 1
        if mark >= 0xF8FF:
            return translate(table, prepared, source)
        masked.append(source[cursor:at])
        masked.append(chr(mark))
        marks.append(chr(mark))
        mark += 1
        cursor = at + length
    masked.append(source[cursor:])
    masked = "".join(masked)
    # "Red 2: Machine gun salvage 2/3, Autocannon salvage 1/3": when no
    # sentence of the catalog covers the line, each item after the name and
    # the colon is translated on its own.
    head = marks[0] + ": "
    covered = None
    if masked not in table and spots[0][0] == 0:
        covered = apply_template(prepared, masked, table=table, lead=marks[0])
    if masked in table:
        translated = translate(table, prepared, masked)
    elif covered is not None:
        translated = covered
    elif spots[0][0] == 0 and masked.startswith(head):
        items = masked[len(head):].split(", ")
        if len(items) > SPLIT_CAP:
            translated = translate(table, prepared, masked)
        else:
            translated = head + ", ".join(translate(table, prepared, item) for item in items)
    else:
        translated = translate(table, prepared, masked)
    out = []
    restored = 0
    for char in translated:
        if char in marks:
            out.append(spots[marks.index(char)][2])
            restored += 1
        else:
            out.append(char)
    if restored != len(spots):
        return translate(table, prepared, source)
    return "".join(out)


def format_display(table, pattern, args, language="ru"):
    """Format: splice already-rendered arguments. Never re-parse them."""
    english = fill(pattern, args)
    if english is None:
        return None
    if language != "ru":
        return english
    translated = table.get(pattern, pattern)
    if tokens(pattern) != tokens(translated):
        return english
    shown = localize_gear(table, pattern, [arg if isinstance(arg, str) else str(arg) for arg in args])
    body = fill(translated, shown)
    return english if body is None else body


def load_catalog(text):
    """Parse the catalog; also return every key that is written more than once.

    json.loads keeps the last of two equal keys and says nothing, so a second
    entry would silently replace the first.
    """
    repeated = []

    def pairs(items):
        seen = {}
        for key, value in items:
            if key in seen:
                repeated.append(key)
            seen[key] = value
        return seen

    return json.loads(text, object_pairs_hook=pairs), repeated


# Complete English strings that are drawn as they are. Each must have its own
# catalog entry; the agreed terms are Уничтожение, Цель боя, Контроль секторов,
# маяк for a capture point and Уровень for a fusion tier.
STATIC_CASES = {
    "Elimination": "Уничтожение",
    # Context terms (DUEL-003.4): the play menu lists every fitted weapon, the shop filter only guns;
    # an EMP jams the guns for a few seconds and the robot panel has room for one short word.
    "Guns fitted": "Орудия",
    "Guns": "Пушки",
    "JAMMED": "СБОЙ",
    "Jammed": "Заклинило",
    "Elimination: no respawns. The last team standing wins.": "Уничтожение: без возрождений. Побеждает последняя команда.",
    "Team elimination": "Уничтожение команды",
    "Objective": "Цель боя",
    "Sector Control": "Контроль секторов",
    "West relay": "Западный маяк",
    "Central relay": "Центральный маяк",
    "East relay": "Восточный маяк",
    "South relay": "Южный маяк",
    "North relay": "Северный маяк",
    "Avalanche Relay": "Лавинный маяк",
    # The beacons of the City in Sector Control.
    "West yard": "Западный двор",
    "Skybridge crossing": "Переход по надземному мосту",
    "East yard": "Восточный двор",
    # The frame and the energy wall of another frame are two things.
    "Bastion": "Бастион",
    "Bulwark": "Оплот",
    "Bulwark: READY (F)": "Оплот: ГОТОВ (F)",
    "AVALANCHE RELAY / 02": "ЛАВИННЫЙ МАЯК / 02",
    "Frostpeak relay": "Маяк Ледяного перевала",
    "Relay market": "Рынок у маяка",
    "Capture relays, shops, respawns": "Захват маяков, магазины, возрождения",
    "TIER I": "УРОВЕНЬ I",
    "TIER II": "УРОВЕНЬ II",
    "TIER III": "УРОВЕНЬ III",
    "FUSION TIERS I / II / III": "УРОВНИ СЛИЯНИЯ I / II / III",
    "Sector Control: Blue team's reserves ran out": "Контроль секторов: резерв синих исчерпан",
    "Sector Control: Red team's reserves ran out": "Контроль секторов: резерв красных исчерпан",
    "Sector Control: more reserves at time limit": "Контроль секторов: больше резерва к концу времени",
    "Sector Control: majority secured in overtime": "Контроль секторов: большинство удержано в добавочное время",
    "Pilot knocked out": "Пилот выведен из строя",
    "Core destroyed": "Ядро уничтожено",
    "Core": "Ядро",
    "Inner ring": "Внутреннее кольцо",
    "Outer ring": "Внешнее кольцо",
    "Glacier Works": "Ледниковый цех",
    "Old Mine": "Старая шахта",
    "Core breach": "Пролом ядра",
    "Loading pad": "Погрузочная площадка",
    "Tidal battery": "Приливная батарея",
    "Main road": "Главная дорога",
    "Recruit": "Рекрут",
    "Pilot First Class": "Пилот первого класса",
    "Staff Sergeant": "Штаб-сержант",
    "Warrant Officer": "Уорент-офицер",
    "Major": "Майор",
    "Veteran Ace": "Ас-ветеран",
    "Iron Legend": "Железная легенда",
    "Ricochet": "Рикошет",
    "Shop shield": "Щит магазина",
    "On fire": "Горит",
    "Overheated: cooling": "Перегрев: остывание",
    "Kamikaze drone restocked": "Дрон-камикадзе пополнен",
    "Robot hired": "Робот нанят",
    "Purchase requires a living robot inside a shop dome.": "Для покупки нужен живой робот под куполом магазина.",
    "Weather: The storm is passing. Fresh snow lies over the pass.": "Погода: буря уходит. На перевале лежит свежий снег.",
    "Thin wind / -38 C / 7 mbar": "Разреженный ветер / -38 °C / 7 мбар",
    "Gusting regolith / -41 C": "Порывы с реголитом / -41 °C",
    "Dry wind / 38 C": "Сухой ветер / 38 °C",
    "FIT TO MOUNT": "УСТАНОВИТЬ",
    "Payload": "Масса",
    "Best use": "Опт. дальность",
    "Unlimited": "Не ограничена",
    "Frame rate cap": "Макс. частота кадров",
    "No free socket": "Нет свободного слота",
    "Spawn guard: +20% damage / 20% damage resistance": "Защита при возрождении: +20% к урону / 20% сопротивления урону",
    "Hover pod": "Подвесные подушки",
    "Biped leg": "Двуногие",
    "Track": "Гусеницы",
    "Brawler arm": "Рука рамы «Боец»",
    "Aegis assault arm": "Рука штурмовой рамы «Эгида»",
    "FUSION TECH TREE": "ДЕРЕВО СЛИЯНИЯ",
    "Cannot assemble here": "Здесь собрать нельзя",
    "LEFT / LMB": "ЛЕВАЯ / LMB",
    "RIGHT / RMB": "ПРАВАЯ / RMB",
    "Gun drone": "Стрелковый дрон",
    "Kamikaze drone": "Дрон-камикадзе",
    "Cockpit": "Кабина",
    "Left track": "Левая гусеница",
    "Core plate": "Плита ядра",
    "Gun drone rebuilt": "Стрелковый дрон восстановлен",
    "ROBOT": "РОБОТ",
}

# Keys that differ only by case are separate entries: a label, a heading in
# capitals and the same word inside a sentence. The game looks them up exactly.
CASE_CASES = {
    "Damage": "Урон",
    "damage": "урона",
    "VICTORY": "ПОБЕДА",
    "Victory": "Победа",
    "BLUE": "СИНИЕ",
    "Blue": "Синий",
    "SETTINGS": "НАСТРОЙКИ",
    "Settings": "Настройки",
    "settings": "настройки",
}


def case_groups(table):
    """Keys that an ignore-case lookup would treat as one, when their values differ."""
    groups = {}
    for key in table:
        groups.setdefault(key.lower(), []).append(key)
    return [sorted(keys) for keys in groups.values()
            if len(keys) > 1 and len({table[key] for key in keys}) > 1]


# Names typed by people. Several are catalog words: a rank, a part of the
# robot, a mastery grade. They are shown exactly as typed.
PEOPLE = ["Major", "General", "Core", "Commander", "Recruit", "Иван Петров", "Ann Lee", "Machine gun"]
# Labels the game gives to its own robots. They are translated.
LABELS = ["You", "Red 2", "Blue AI 1", "Red 3", "Your Scrapper", "Enemy Hound"]

LABEL_CASES = {
    "You": "Вы",
    "Red 2": "Красный 2",
    "Blue AI 1": "Синий ИИ 1",
    "Red 3": "Красный 3",
    # Watching two AI pilots fight: the colour and the skill of each.
    "Blue Rookie": "Синий новичок",
    "Blue Veteran": "Синий ветеран",
    "Red Ace": "Красный ас",
    # The opponent in a duel, and the wingmen in a team battle.
    "Veteran AI": "ИИ-ветеран",
    "Blue wing 2": "Синий ведомый 2",
    "RED HEADQUARTERS": "ШТАБ КРАСНЫХ",
}

# Sentences that take a name as an argument. The name is spliced in as given.
NAME_FORMATS = [
    ("%s WINS", ["MAJOR"], "ПОБЕДИТЕЛЬ: MAJOR"),
    ("%s  (you)", ["Major"], "Major  (вы)"),
    ("Camera: %s", ["Core"], "Камера: Core"),
    ("Camera: %s", ["Синий ветеран"], "Камера: Синий ветеран"),
    ("Cabin: %s", ["Core"], "Кабина: Core"),
    ("%s   |   1 blue   2 red   3 overview   4 free   5 cabin   Shift zoom   N / V robot   Tab menu", ["Recruit"],
     "Recruit   |   1 — синие   2 — красные   3 — общий вид   4 — свободная камера   5 — кабина   Shift — приближение   N / V — выбор робота   Tab — меню"),
]

# The same words are still translated where the game uses them as its own text.
WORD_CASES = {
    "Major": "Майор",
    "General": "Генерал",
    "Core": "Ядро",
    "Commander": "Коммандер",
    "Recruit": "Рекрут",
}

# Battle-log lines and tooltips as the game builds them, with PEOPLE and LABELS in the match.
LINE_CASES = {
    "Major: core destroyed": "Major: ядро уничтожено",
    "General: Reactor breach": "General: пробой реактора",
    "Core: core destroyed": "Core: ядро уничтожено",
    "Commander respawned": "Commander: возрождение",
    "Recruit: Pilot knocked out": "Recruit: Пилот выведен из строя",
    "Иван Петров: core destroyed": "Иван Петров: ядро уничтожено",
    "Ann Lee respawned": "Ann Lee: возрождение",
    "Ann Lee > Иван Петров": "Ann Lee > Иван Петров",
    "Red 2: laser drone shot down": "Красный 2: лазерный дрон сбит",
    "Red 2 > Major": "Красный 2 > Major",
    "Major > Red 2": "Major > Красный 2",
    "Blue AI 1 > Red 3": "Синий ИИ 1 > Красный 3",
    "You (Bastion) vs Red 3 (Bastion)": "Вы (Бастион) — Красный 3 (Бастион)",
    "Major (Bastion) vs General (Bastion)": "Major (Бастион) — General (Бастион)",
    "Major wins: Core destroyed": "Победитель: Major (ядро уничтожено)",
    "You wins: Time up: 5 kills to 3": "Победитель: Вы (время вышло, счёт убийств 5:3)",
    # DUEL-003.3.4: the battle log
    "Red 2: left arm destroyed": "Красный 2: левая рука уничтожена",
    "Red 2: left arm destroyed, machine gun lost": "Красный 2: левая рука уничтожена, потеряно орудие «Пулемёт»",
    "Major: right arm destroyed, rotary cannon lost": "Major: правая рука уничтожена, потеряно орудие «Роторная пушка»",
    "Red 2: right legs destroyed, immobilised": "Красный 2: правые ноги уничтожены, робот обездвижен",
    "Red 2: left track destroyed, immobilised": "Красный 2: левая гусеница уничтожена, робот обездвижен",
    "Red 2: machine gun destroyed": "Красный 2: орудие «Пулемёт» уничтожено",
    "General: unknown thing destroyed": "General: орудие «unknown thing» уничтожено",
    "Red 2 took the perk: Coolant pump": "Красный 2: выбран перк «Насос охлаждения»",
    "Major took the perk: Coolant pump MK2": "Major: выбран перк «Насос охлаждения» MK2",
    "Red 2: Beam lance overheated, emitter shut down to cool": "Красный 2: перегрев орудия «Лучевое копьё», излучатель отключён для охлаждения",
    "You launched a kamikaze drone": "Вы: запуск дрона-камикадзе",
    "You pops smoke": "Вы: дымовая завеса",
    "Red 2 bought repairs, Machine gun, Coolant pump MK2": "Красный 2: куплено — ремонт, Пулемёт, Насос охлаждения MK2",
    "Major bought Machine gun": "Major: куплено — Пулемёт",
    "Red 2: Machine gun salvage 2/3": "Красный 2: Пулемёт — утиль 2/3",
    "Red 2: Machine gun salvage 2/3, Brawler arm salvage 1/3": "Красный 2: Пулемёт — утиль 2/3, Рука рамы «Боец» — утиль 1/3",
    "Red 2: Machine gun is now MK3, Autocannon salvage 1/3": "Красный 2: Пулемёт теперь MK3, Автопушка — утиль 1/3",
    "Red 2: Reactor breach (rear hull hit)": "Красный 2: пробой реактора (попадание в корму)",
    "Red 2: Machine gun (already MK6), Autocannon salvage 2/3": "Красный 2: Пулемёт (уже MK6), Автопушка — утиль 2/3",
    "Red 2 > Your Scrapper": "Красный 2 > Ваш Утильщик",
    "Your Scrapper > Enemy Hound": "Ваш Утильщик > Вражеский Пёс",
    "General joined": "General подключился",
    "Recruit left: the AI takes their robot": "Recruit вышел: его робота забирает ИИ",
    "Core: Rotary cannon MK2": "Core: Роторная пушка MK2",
    "Red 2: 4141 credits, +10/s": "Красный 2: 4141 кр., +10 кр./с",
    "Major: 4141 credits, +10/s": "Major: 4141 кр., +10 кр./с",
    "Иван Петров: 12 credits, +5/s": "Иван Петров: 12 кр., +5 кр./с",
    "Red 2: Bought: Rotary cannon": "Красный 2: Куплено: Роторная пушка",
    "Major: Brawler arm is now MK2": "Major: Рука рамы «Боец» теперь MK2",
    "Commander / team rank #1\nDamage dealt: 120\nKills: 2 / Deaths: 1\nRank: damage, kills, then fewer deaths.":
        "Commander / место в команде №1\nНанесённый урон: 120\nУбийства: 2 / Потери: 1\nМесто: урон, убийства, затем меньше потерь.",
    # A robot that has left the match is still recognised by its team tag.
    "Red 7 respawned": "Красный 7: возрождение",
    # A line that is only a name.
    "Core": "Core",
    # A whole sentence of the game, not a line about the player called "Major".
    "Time up: 5 kills to 3": "Время вышло: счёт убийств 5:3",
    # "Major" is not found inside a longer word.
    "Majority secured": "Majority secured",
}


# People who join, leave or are removed by the host. Some watch without a
# seat, so no robot carries their name. Their names read like a rank, a part
# of the robot, a label of the game, or hold the separators of a log line.
VISITORS = [
    "Major", "General", "Core", "Commander", "Recruit", "Red 2", "Blue AI 1", "Red M-01", "You", "AI", "Player",
    "Ann Lee", "Иван Петров", "  spaced  name", "Ann: Bob", "A > B", "X vs Y", "Neo (EU)", "50% Off", "%s",
    "Tom / Jerry", "a | b", "Red 2 > Red 3", "Red 2: boss", "Blue AI 1 (EU)", "Red 2 vs Red 3", "You > Me",
    "Major General", "Bulwark",
]
PERSON_SENTENCES = {
    "%s joined": "%s подключился",
    "%s left: the AI takes their robot": "%s вышел: его робота забирает ИИ",
    "%s was removed by the host": "%s удалён хостом",
}
SOURCE_DIR = ROOT / "Source" / "RobotDuel" / "Private"
# A name a person typed, handed to the HUD as plain text: the HUD would look it up in the catalog.
BARE_NAME = re.compile(r"\b(?:Text|MenuText)\(\s*[\w.>*-]*(?:GetPlayerName\(\)|\bRow\.Host|\bSl\.Name|NetSpawn\.Pilot)\s*,")


# The name of a capture point spliced into a sentence as the data spells it.
RAW_ZONE = re.compile(r"FRobotLocale::Format\([^;]*\*\s*Z\.Name\b")


def raw_zone_errors(sources):
    """A capture point's name is game text: it goes into FRobotLocale::Format translated."""
    errors = []
    for name, text in sorted(sources.items()):
        for number, line in enumerate(text.splitlines(), 1):
            if RAW_ZONE.search(line):
                errors.append(f"zone: {name}:{number} puts a capture point's name into a sentence untranslated; pass FRobotLocale::Tr(Z.Name)")
    return errors


def person_tails_of(cpp):
    """The PersonTails array of RobotLocale.cpp."""
    block = re.search(r"PersonTails\[\]\s*=\s*\{(.*?)\};", cpp, re.S)
    return tuple(re.findall(r'TEXT\("((?:[^"\\]|\\.)*)"\)', block.group(1))) if block else ()


def bare_name_errors(sources):
    """sources: {file name: text}. A person's name must reach Text and MenuText as FRobotDisplay::Ready."""
    errors = []
    for name, text in sorted(sources.items()):
        for number, line in enumerate(text.splitlines(), 1):
            if BARE_NAME.search(line):
                errors.append(f"name: {name}:{number} draws a person's name through the catalog; wrap it in FRobotDisplay::Ready")
    return errors


def person_sentence_errors(table, prepared, sources, cpp_tails):
    """The sentences about a person: one list in the code and here, a template each, the name kept in every case."""
    errors = []
    if tuple(cpp_tails) != PERSON_TAILS:
        errors.append(f"person sentences: RobotLocale.cpp lists {list(cpp_tails)!r}, the check lists {list(PERSON_TAILS)!r}")
    if sorted(PERSON_SENTENCES) != sorted("%s" + tail for tail in PERSON_TAILS):
        errors.append("person sentences: PERSON_SENTENCES and PERSON_TAILS must name the same sentences")
    code = "\n".join(text for name, text in sources.items() if name != "RobotLocale.cpp")
    for pattern, wanted in PERSON_SENTENCES.items():
        if table.get(pattern) != wanted:
            errors.append(f"person sentences: {pattern!r} must be a template of the catalog: {table.get(pattern)!r}")
        if f'FRobotLocale::Source(TEXT("{pattern}")' not in code:
            errors.append(f"person sentences: the game no longer writes {pattern!r} with FRobotLocale::Source")
    known = (
        ("nobody known", lambda name: ([], [])),
        ("only the robots known", lambda name: ([], LABELS)),
        ("a robot of the same name", lambda name: ([], LABELS + [name])),
        ("the person known", lambda name: ([name], LABELS)),
        ("the person and a robot of the same name", lambda name: ([name], LABELS + [name])),
        ("other people known", lambda name: (PEOPLE + ["Red 2"], LABELS)),
    )
    for name in VISITORS:
        for pattern, wanted in PERSON_SENTENCES.items():
            source = pattern.replace("%s", name)
            for label, names in known:
                people, labels = names(name)
                got = translate_line(table, prepared, source, people, labels)
                if got != wanted.replace("%s", name):
                    errors.append(f"person sentence {source!r}, {label}\n  got {got!r}\n  want {wanted.replace('%s', name)!r}")
                if translate_line(table, prepared, source, people, labels, "en") != source:
                    errors.append(f"person sentence {source!r}, {label}: the English line must stay as written")
    return errors


def gear_twin_errors(table, gear):
    """Two different things of the game must not share one Russian name."""
    errors = []
    seen = {}
    for name in gear:
        value = table.get(name)
        if value is None:
            continue
        other = seen.setdefault(value, name)
        if other != name:
            errors.append(f"wording: {other!r} and {name!r} are both called {value!r}")
    return errors


# Tooltips are kept as English source and translated when drawn.
TOOLTIP_CASES = {
    # A weapon's tooltip: the weapon, then its robot and the mount.
    "Rotary cannon  MK2\nCore / Left arm\nCore cooling for next shot":
        "Роторная пушка  MK2\nCore / Левая рука\nЯдро остывает перед следующим выстрелом",
    "Rotary cannon  MK2\nRed 2 / Left arm\nReady to fire":
        "Роторная пушка  MK2\nКрасный 2 / Левая рука\nГотов стрелять",
    # Each stat line is its own template. A person's name on the second line stays as typed.
    "Rotary cannon  MK2\nCore / Left arm\nDamage 12.0 / hit | Penetration 3.0\nHeat 45% | Ready to fire":
        "Роторная пушка  MK2\nCore / Левая рука\nУрон 12.0 / попадание | Пробитие 3.0\nНагрев 45% | Готов стрелять",
    "Machine gun  MK2 / FUSION  II\nRed 2 / Right arm\nFire 2.50/s x3 burst | Nominal DPS 90.0":
        "Пулемёт  MK2 / СЛИЯНИЕ  II\nКрасный 2 / Правая рука\nСкорострельность 2.50 выстр./с x3 в очереди | 90.0 ед. урона/с",
    # The first line is the gun even when a person in the match is called the same thing.
    "Machine gun  MK2\nMachine gun / Right arm\nHeat 45% | Ready to fire":
        "Пулемёт  MK2\nMachine gun / Правая рука\nНагрев 45% | Готов стрелять",
    # A teammate's card: the robot, then the item under the pointer.
    "Major: Rotary cannon MK2": "Major: Роторная пушка MK2",
    "Commander / team rank #1\nDamage dealt: 120\nKills: 2 / Deaths: 1\nRank: damage, kills, then fewer deaths.":
        "Commander / место в команде №1\nНанесённый урон: 120\nУбийства: 2 / Потери: 1\nМесто: урон, убийства, затем меньше потерь.",
    # No robot is named: the tooltip is translated as before.
    "Wing work": None,
}


# The approved Russian map names. The English names and the map ids stay as
# they are; MARS 2230 is written in capitals in both languages.
MAP_NAMES = {
    "Arena": "Арена",
    "Salvage Yard": "Свалка",
    "Salvage yard": "Свалка",
    "Sunshine City": "Солнечный город",
    "Village": "Деревня",
    "Frostpeak Pass": "Ледяной перевал",
    "Cinderwake": "Пепельная пустошь",
    "Coral Cove": "Коралловая бухта",
    "MARS 2230": "МАРС 2230",
}

# A sentence that names a map uses the approved name in the right case form,
# with a capital first letter. The stem is enough to accept every case ending.
MAP_STEMS = {
    "Frostpeak": ("Ледян", "перевал"),
    "Cinderwake": ("Пепельн", "пустош"),
    "Coral Cove": ("Коралл", "бухт"),
    "MARS 2230": ("МАРС 2230", ""),
}
RETIRED_MAP_WORDS = ("Фростпик", "Синдервейк")

# Sentences that name a map, with the case ending the sentence needs.
MAP_SENTENCES = {
    "Frostpeak relay": "Маяк Ледяного перевала",
    "Sector Control on Frostpeak Pass against an ace team. Hold the points through the whiteouts.":
        "Контроль секторов на Ледяном перевале против команды асов. Держите точки сквозь пургу.",
    "Cinderwake: salvage the core breach, drive well and rig. Wind-blown dust reduces visibility.":
        "Пепельная пустошь: добывайте утиль у пролома ядра, шахты привода и вышки. Пыль на ветру ухудшает видимость.",
    "Coral Cove: battery, relay, temple. Flank through the sluices.":
        "Коралловая бухта: батарея, маяк, храм. Обходите через шлюзы.",
    "MARS 2230: hold the loading pad, the pump station and the research module. Dust fronts cut sight.":
        "МАРС 2230: держите погрузочную площадку, насосную и исследовательский модуль. Пылевые фронты режут обзор.",
    "Arena duel": "Дуэль на Арене",
    "Village war": "Бой в Деревне",
    "Finish 5 arena matches": "Закончить 5 матчей на Арене",
    "Win 4 arena matches": "Выиграть 4 матча на Арене",
    "A Salvage war in the yard: earn credits, shop, and be first to five kills.":
        "Бой за утиль на Свалке: заработайте кредиты, закупитесь и первыми возьмите пять убийств.",
    "Yard rights": "Права на Свалку",
}


def map_name_errors(table):
    """Every way a catalog value can break the approved map names."""
    errors = []
    for key, wanted in MAP_NAMES.items():
        if table.get(key) != wanted:
            errors.append(f"map name: {key!r} must be {wanted!r}, got {table.get(key)!r}")
    for key, value in table.items():
        for word in RETIRED_MAP_WORDS:
            if word.lower() in value.lower():
                errors.append(f"map name: {key!r} still uses the retired name {word!r}: {value!r}")
        for english, (first, second) in MAP_STEMS.items():
            if english not in key:
                continue
            at = value.find(first)
            if at < 0 or second not in value[at:at + len(first) + len(second) + 8]:
                errors.append(f"map name: {key!r} names {english} but the value has no {first}… {second}…: {value!r}")
    return errors


# Units of the Russian version (docs/localization/style-ru.md). A number, or the
# specifier that stands for one, is not followed by a Latin unit in a value.
LATIN_UNIT = re.compile(r"(?:%[-+#0]*\d*(?:\.\d+)?[dif]|\d) ?(?:m/s|fps|mbar|km|cr|m|t|s|C)(?![A-Za-zА-Яа-яЁё0-9])")
RETIRED_WORDS = {
    "гнезд": "socket is «слот»",
    "гнёзд": "socket is «слот»",
    " к/с": "frames per second are «кадр/с»",
}
# Labels of a characteristic in the shop and the hangar start with a capital.
STAT_LABELS = ("Damage", "Fire rate", "Best use", "Reach", "Payload", "Type", "Current MK", "Base DPS", "Armor", "Speed", "Mass", "Heat")
# A key whose first letter is a capital may get a lower-case value only here.
CASE_EXCEPTIONS = {"the AI", "not yet"}
DATA = ROOT / "Content" / "Data" / "RobotDuelData.json"
NAMED_SECTIONS = ("chassis", "legs", "reactors", "armor", "weapons", "supers", "modules", "presets")


def letters_of(text):
    """The letters of a sentence, without format specifiers."""
    return [char for char in re.sub(r"%[-+#0]*\d*(?:\.\d+)?[a-zA-Z]", "", text) if char.isalpha()]


def gear_names():
    """Names of frames, legs, guns and modules as the data file spells them."""
    data = json.loads(DATA.read_text(encoding="utf-8"))
    names = []
    for section in NAMED_SECTIONS:
        entries = data.get(section)
        entries = entries.values() if isinstance(entries, dict) else entries or []
        names.extend(entry["name"] for entry in entries if isinstance(entry, dict) and isinstance(entry.get("name"), str))
    return names


def style_errors(table, gear):
    """Units, retired words and the case standard of the Russian version."""
    errors = []
    for key, value in table.items():
        unit = LATIN_UNIT.search(value)
        if unit:
            errors.append(f"unit: {key!r} keeps a Latin unit {unit.group(0)!r}: {value!r}")
        for word, why in RETIRED_WORDS.items():
            if word in value.lower():
                errors.append(f"wording: {key!r}: {why}: {value!r}")
        key_letters, value_letters = letters_of(key), letters_of(value)
        if len(key_letters) >= 3 and all(char.isupper() for char in key_letters) and any(char.islower() for char in value_letters):
            errors.append(f"case: {key!r} is a heading in capitals, the value is not: {value!r}")
        if key[:1].isalpha() and value[:1].isalpha() and key[0].isupper() != value[0].isupper() and key not in CASE_EXCEPTIONS:
            errors.append(f"case: {key!r} and its value start with letters of different case: {value!r}")
    for name in list(gear) + list(STAT_LABELS):
        value = table.get(name)
        first = next((char for char in value or "" if char.isalpha()), "")
        if first and not first.isupper():
            errors.append(f"case: the name {name!r} must start with a capital: {value!r}")
    return errors


# Capture points of every map with control points (RobotCity.cpp, RobotDesert.cpp,
# RobotMars.cpp, RobotTropical.cpp, RobotVillageBattle.h, RobotWinter.cpp,
# RobotSectorControl.cpp). The battle log names them in "Red captured %s".
CAPTURE_POINTS = (
    "West yard", "Skybridge crossing", "East yard", "Core breach", "Drive well", "Salvage rig",
    "Loading pad", "Pump station", "Research module", "South drill rig", "North drill rig",
    "Tidal battery", "Relay market", "Sun temple", "South sluice", "North sluice",
    "Farm yard", "Water tower", "Cottage yard", "Avalanche Relay", "Glacier Works", "Old Mine",
    "West relay", "Central relay", "East relay", "South relay", "North relay",
)
# Call signs of hired robots (war.hangar.names in RobotDuelData.json, "Drifter" in RobotWar.cpp).
MERC_NAMES = {
    "Scrapper": "Утильщик", "Runner": "Бегун", "Raider": "Рейдер", "Lancer": "Копейщик", "Hound": "Пёс",
    "Brute": "Громила", "Warden": "Страж", "Breaker": "Крушитель", "Bulwark": "Оплот", "Reaper": "Жнец",
    "Stalker": "Сталкер", "Hammer": "Молот", "Drifter": "Бродяга",
}


# English sentences as the game builds them, with the numbers and names it
# puts in. Numbers must come through unchanged and names must not be translated.
DYNAMIC_CASES = [
    ("Time up: 5 kills to 3", "Время вышло: счёт убийств 5:3"),
    ("Time up: 4 kills each, more damage dealt", "Время вышло: убийств поровну (4), нанесено больше урона"),
    ("Salvage war won 5 to 2", "Бой за утиль выигран со счётом 5:2"),
    ("Scout wins: Core destroyed", "Победитель: Scout (ядро уничтожено)"),
    ("Scout wins: Time up: 5 kills to 3", "Победитель: Scout (время вышло, счёт убийств 5:3)"),
    ("Scout wins: Sector Control: Red team's reserves ran out", "Победитель: Scout (контроль секторов, резерв красных исчерпан)"),
    ("Scout wins: Red team wiped out", "Победитель: Scout (команда красных уничтожена)"),
    ("Scout: core destroyed", "Scout: ядро уничтожено"),
    ("Scout: pilot knocked out", "Scout: пилот выведен из строя"),
    ("Core: core destroyed", "Core: ядро уничтожено"),
    ("Major respawned", "Major: возрождение"),
    ("Scout: gun drone shot down", "Scout: стрелковый дрон сбит"),
    ("Scout: no perk taken, pilot health +15%", "Scout: перк не выбран, прочность пилота +15%"),
    ("Pierced 42", "Пробито 42"),
    ("Crash 17", "Столкновение 17"),
    ("Perk round 2 (MK3)", "Раунд перков 2 (MK3)"),
    ("Perk round 2: pick 1, 2 or 3 (MK3)", "Раунд перков 2: выберите 1, 2 или 3 (MK3)"),
    ("Perk round 2: press 1, 2 or 3", "Раунд перков 2: нажмите 1, 2 или 3"),
    ("3 vs 3: you + 2 allied AI. Eliminate the enemy team; no respawns.", "3 на 3: вы и союзные ИИ (2). Уничтожьте команду врага; без возрождений."),
    ("5 vs 5 AI vs AI: 10 AI pilots. Team elimination; no respawns.", "5 на 5, ИИ против ИИ: пилотов ИИ — 10. Уничтожение команды; без возрождений."),
    ("3 vs 3: you + 2 allied AI. Each robot earns credits and shops independently; all 6 respawn.",
     "3 на 3: вы и союзные ИИ (2). Каждый робот сам зарабатывает кредиты и закупается; возрождаются все 6."),
    ("Salvage war: earn credits near the centre, shop under the blue domes (B). First to 5 kills wins.",
     "Бой за утиль: зарабатывайте кредиты у центра, закупайтесь под синими куполами (B). Побеждает тот, кто первым дойдёт до 5 убийств."),
    ("WHITEOUT  45 s  sight 20 m", "ПУРГА  45 с  видимость 20 м"),
    ("WHITEOUT  45 s", "ПУРГА  45 с"),
    ("WHITEOUT in 30 s  from the west", "ПУРГА через 30 с  идёт с запада"),
    ("Clearing  -12 C  fresh snow", "Проясняется  -12 °C  свежий снег"),
    ("Sandstorm / sight 35m", "Песчаная буря / видимость 35 м"),
    ("Buy / 120 cr", "Купить / 120 кр."),
    ("Buy L / 45 cr", "Купить Л / 45 кр."),
    ("Assemble R / 410 cr", "Собрать П / 410 кр."),
    ("Need 75 cr", "Требуется 75 кр."),
    ("Need 346 cr", "Требуется 346 кр."),
    ("Result MK2 / 3.5 t", "Итог: MK2 / 3.5 т"),
    ("Recipe 1 / 3  >", "Рецепт 1 / 3  >"),
    ("Sockets  2 / 5", "Слоты: 2/5"),
    ("Best 120m / 2.5t", "Опт. дальность: 120 м / 2.5 т"),
    ("Best 28m / 3.5t", "Опт. дальность: 28 м / 3.5 т"),
    ("RECIPES  7 / 48", "РЕЦЕПТЫ  7 / 48"),
    ("60 fps", "60 кадр/с"),
    ("28 m", "28 м"),
    ("3.5 t", "3.5 т"),
    ("48 t", "48 т"),
    ("4.5 / 12.0 t", "4.5 / 12.0 т"),
    ("2.4 /s", "2.4 выстр./с"),
    ("48 t   |   6.5 m/s", "48 т   |   6.5 м/с"),
    ("12s", "12 с"),
    ("+10/s", "+10/с"),
    ("-1.5/s", "-1.5/с"),
    ("4141 cr +10/s", "4141 кр. +10 кр./с"),
    ("120 m  /  best use 80 m", "120 м  /  опт. дальность 80 м"),
    ("HP 64%", "Прочность: 64%"),
    ("HP 100%", "Прочность: 100%"),
    ("GUNS  2 / 4", "ОРУДИЯ  2 / 4"),
    # A prefix that ends in a space is not found before a Latin letter, so these notices have keys that end in the colon.
    ("Bought: Rotary cannon", "Куплено: Роторная пушка"),
    ("Bought: Rotary cannon (120 credits)", "Куплено: Роторная пушка (120 кр.)"),
    ("Bought ingredient: Rotary cannon (120 credits)", "Куплен компонент: Роторная пушка (120 кр.)"),
    ("Hover pod is now MK2", "Подвесные подушки теперь MK2"),
    ("Brawler arm is now MK2", "Рука рамы «Боец» теперь MK2"),
    ("Rotary cannon is now MK2", "Роторная пушка теперь MK2"),
    ("Guard 4s", "Защита 4 с"),
    ("Damage and HP +40%, 10% lighter, guns MK3, modules MK2", "Урон и прочность +40%, на 10% легче, орудия MK3, модули MK2"),
    ("Connection lost: Timed out", "Соединение потеряно: Timed out"),
    ("Joining 203.0.113.8 ...", "Подключение к 203.0.113.8 ..."),
    ("Scout / team rank #2\nDamage dealt: 1250\nKills: 3 / Deaths: 1\nRank: damage, kills, then fewer deaths.",
     "Scout / место в команде №2\nНанесённый урон: 1250\nУбийства: 3 / Потери: 1\nМесто: урон, убийства, затем меньше потерь."),
    # Shop, hangar, codex and the weapon tooltip. Numbers, prices and MK stay as printed.
    # A gear sentence translates a name that is a catalog entry. A person's name does not.
    ("Machine gun joined", "Machine gun подключился"),
    ("Machine gun + Flamethrower = Incendiary MG (tier I), 45 dps in the right hand, one MK lower",
     "Пулемёт + Огнемёт = Зажигательный пулемёт (уровень I), 45 ед. урона/с в правой руке, на один MK ниже"),
    ("Other hand kept: Machine gun", "Оружие в другой руке сохранено: пулемёт"),
    ("Tier II: Shredder", "Уровень II: Измельчитель"),
    ("Fit in empty Left arm", "Установить в свободный слот: левая рука"),
    ("Fits EMPTY Right arm", "Свободный слот: правая рука"),
    ("REPLACES Machine gun", "ЗАМЕНЯЕТ: пулемёт"),
    ("Assemble: Shredder (LMB)", "Собрать: Измельчитель (LMB)"),
    ("Assemble: Shredder (RMB)", "Собрать: Измельчитель (RMB)"),
    ("Replace Left arm: Machine gun", "Заменить Левая рука: Пулемёт"),
    ("New in the codex: Shredder (tier II)", "Новое в кодексе: Измельчитель (уровень II)"),
    ("Reward: Reaper emblem", "Награда: эмблема «Жнец»"),
    ("Reward earned: Sun lance emblem", "Награда получена: эмблема «Солнечное копьё»"),
    ("Trade-in: Machine gun / -40 cr", "Зачёт: Пулемёт / -40 кр."),
    ("Reuses: Machine gun", "Снова используется: Пулемёт"),
    ("Not yours yet: Unknown slot", "Пока недоступно: неизвестный слот"),
    ("Not yours yet: Does not fit here", "Пока недоступно: сюда не встаёт"),
    ("Unknown slot", "Неизвестный слот"),
    ("Damage 12.0 x6 / hit | Penetration 3.0", "Урон 12.0 x6 / попадание | Пробитие 3.0"),
    ("Damage 12.0 / hit | Penetration 3.0", "Урон 12.0 / попадание | Пробитие 3.0"),
    ("Fire 2.50/s x3 burst | Nominal DPS 90.0", "Скорострельность 2.50 выстр./с x3 в очереди | 90.0 ед. урона/с"),
    ("Fire 2.50/s | Nominal DPS 90.0", "Скорострельность 2.50 выстр./с | 90.0 ед. урона/с"),
    ("Heat 45% | Ready to fire", "Нагрев 45% | Готов стрелять"),
    ("HEAT 45% | Ready to fire", "HEAT 45% | Готов стрелять"),
    ("Heat 45% | Destroyed", "Нагрев 45% | Уничтожено"),
    ("Heat 45% | Core cooling for next shot", "Нагрев 45% | Ядро остывает перед следующим выстрелом"),
    ("Heat 45% | Cooling for next shot: 1.25 s", "Нагрев 45% | Остывание перед следующим выстрелом: 1.25 с"),
    ("Heat 0% | Recovering 0.40 s", "Нагрев 0% | Восстановление 0.40 с"),
    ("Best use 40 m | Unlimited reach", "Опт. дальность 40 м | Дальность не ограничена"),
    ("Best use 40 m | Unlimited reach | 80 m/s", "Опт. дальность 40 м | Дальность не ограничена | 80 м/с"),
    ("Fuel jet reach 30 m", "Дальность струи 30 м"),
    ("Fuel jet reach 30 m | 80 m/s", "Дальность струи 30 м | 80 м/с"),
    ("Blast core 2.0 m | light splash to 6.0 m", "Ядро взрыва 2.0 м | лёгкие брызги до 6.0 м"),
    ("Kinetic   |   90 dps   |   40 m", "Кинетический урон   |   90 ед. урона/с   |   40 м"),
    ("not yet", "Не собрано"),
    ("Sun lance emblem", "Эмблема «Солнечное копьё»"),
    ("Base DPS", "Базовый урон/с"),
    ("Nominal DPS", "Номинальный урон/с"),
    ("Machine gun  MK2 / FUSION  II", "Пулемёт  MK2 / СЛИЯНИЕ  II"),
    # Weapon lab (DUEL-008): an angle button and the stored status after a recorded run.
    ("30 deg", "30°"),
    ("Recorded: plate -12.5 | structure -3.0 | 7 rounds | mark aspect 1.25x",
     "Записано: плита -12.5 | основа -3.0 | выстрелов: 7 | соотношение сторон следа 1.25"),
]


def main():
    table, repeated = load_catalog(CATALOG.read_text(encoding="utf-8"))
    prepared = prepare(table)
    errors = []
    for key in repeated:
        errors.append(f"duplicate key: {key!r}")

    def check(label, got, wanted):
        if got != wanted:
            errors.append(f"{label}\n  got {got!r}\n  want {wanted!r}")

    for key, value in table.items():
        if not str(value).strip():
            errors.append(f"empty value: {key!r}")
            continue
        if tokens(key) != tokens(value):
            errors.append(f"format mismatch: {tokens(key)} -> {tokens(value)} | {key}")

    if tokens("60% faster") != []:
        errors.append("a prose percent must not become a format token")
    if tokens("%d%%") != ["%d", "%%"]:
        errors.append("%% must stay an escaped percent beside %d")
    if tokens("% f") != []:
        errors.append("a space after % is prose, not a printf flag")

    perk = "An extra module at MK%d for this battle only. Click a card or press 1, 2 or 3. No pick: your pilot starts with +%d%% health."
    weeks = "New ones every Monday. An unfinished contract stays open for %d weeks. They count in any offline match against bots."
    war = "MK%d module for the rest of the war, no socket needed. Skip: +%d credits"
    for number in (0, 1, 2, 5, 12, 1000000):
        perk_en = perk % (number, number)
        check("perk search", translate(table, prepared, perk_en), table[perk] % (number, number))
        check("perk format", format_display(table, perk, [str(number), str(number)]), table[perk] % (number, number))
        check("weeks search", translate(table, prepared, weeks % number), table[weeks] % number)
        check("goal search", translate(table, prepared, "Goal %d" % number), "Цель %d" % number)
        check("goal format", format_display(table, "Goal %d", [str(number)]), "Цель %d" % number)
        check("hire", translate(table, prepared, "Hire  %d" % number), "Нанять  %d" % number)
        check("credits", translate(table, prepared, "%d credits" % number), "%d кр." % number)
        check("weeks ago", translate(table, prepared, "from %d weeks ago" % number), "%d нед. назад" % number)
        check("allies", translate(table, prepared, "You and %d AI allies" % number), "Союзники под управлением ИИ: %d." % number)
        check("english mode", translate(table, prepared, perk_en, "en"), perk_en)
    check("negative goal", translate(table, prepared, "Goal -2"), "Цель -2")
    check("negative format", format_display(table, "Goal %d", ["-2"]), "Цель -2")
    check("war module", translate(table, prepared, war % (2, 40)), "Модуль MK2 до конца войны, не занимает слот. Отказ от выбора: +40 кр.")
    check("skip credits", translate(table, prepared, "No perk taken: +%d credits" % 40), "Перк не выбран: +40 кр.")
    check("plus credits", translate(table, prepared, "+%d credits" % 5), "+5 кр.")

    for name in ("Scout", "Goal", "Red", "Machine gun", "", "Go\u2060al", "Ann: Bob"):
        check(f"joined search {name!r}", translate(table, prepared, f"{name} joined"), f"{name} подключился")
        check(f"joined format {name!r}", format_display(table, "%s joined", [name]), f"{name} подключился")
    check("left", translate(table, prepared, "Scout left: the AI takes their robot"), "Scout вышел: его робота забирает ИИ")
    # A capture point's name is a name of the game: the stored English line is
    # drawn with the Russian name (DUEL-003.3.4). An unknown name is copied.
    check("captured", translate(table, prepared, "Red captured West relay"), "Красные захватили точку «Западный маяк»")
    check("captured, feminine name", translate(table, prepared, "Blue captured Water tower"), "Синие захватили точку «Водонапорная башня»")
    check("lost", translate(table, prepared, "Blue team lost Inner ring"), "Синие потеряли точку «Внутреннее кольцо»")
    check("lost, unknown point", translate(table, prepared, "Red team lost Point 9"), "Красные потеряли точку «Point 9»")
    for zone in CAPTURE_POINTS:
        if zone not in table:
            errors.append(f"capture point {zone!r} has no translation")
        check(f"captured {zone!r}", translate(table, prepared, f"Red captured {zone}"), f"Красные захватили точку «{table.get(zone, zone)}»")
    for side, shown in (("Red squad", "Отряд красных атакует"), ("The enemy group", "Группа врага атакует"),
                        ("Your hired robots", "Ваши нанятые роботы атакуют")):
        check(f"squad {side!r}", translate(table, prepared, f"{side} attacks together (3 robots)"), f"{shown} единым строем (роботов: 3)")
    for team, shown in (("Red", "красных"), ("Blue", "синих")):
        check(f"team plan {team}", translate(table, prepared, f"{team} team moves up"), f"Команда {shown} выдвигается вперёд")
    for merc, shown in MERC_NAMES.items():
        check(f"merc {merc!r}", translate(table, prepared, merc), shown)
        for prefix, word in (("Your", "Ваш"), ("Enemy", "Вражеский"), ("Red", "Красный"), ("Blue", "Синий")):
            check(f"merc label {prefix} {merc}", translate(table, prepared, f"{prefix} {merc}"), f"{word} {shown}")
    check("reactor", translate(table, prepared, "Scout: Reactor breach"), "Scout: пробой реактора")
    check("reactor name with separator", translate(table, prepared, "Ann: Bob: Reactor breach"), "Ann: Bob: пробой реактора")
    check("kill feed", translate(table, prepared, "Scout > Red"), "Scout > Red")
    check("contract open", translate(table, prepared, "CONTRACT 01   |   OPEN"), "КОНТРАКТ 01   |   ОТКРЫТО")
    check("contract cleared", translate(table, prepared, "CONTRACT 12   |   CLEARED"), "КОНТРАКТ 12   |   ПРОЙДЕНО")
    check("speed tenth", translate(table, prepared, "1.2x SPEED"), "1.2x СКОРОСТЬ")
    check("speed whole", translate(table, prepared, "12x SPEED"), "12x СКОРОСТЬ")
    check("scientific", translate({"%.2g units": "ЧИСЛО %.2g"}, prepare({"%.2g units": "ЧИСЛО %.2g"}), "1.5e+10 units"), "ЧИСЛО 1.5e+10")
    check("wallet zero", translate(table, prepared, "0 cr +0/s"), "0 кр. +0 кр./с")
    check("wallet", translate(table, prepared, "12 cr +5/s"), "12 кр. +5 кр./с")
    check("elimination", translate(table, prepared, "Elimination: the first side to 5 kills wins. Robots respawn. 12 minute limit."),
          "Уничтожение: первая сторона до 5 убийств побеждает. Роботы возрождаются. Лимит 12 мин.")
    check("ip", translate(table, prepared, "Friends join by IP: 203.0.113.8  (UDP port 7777)"),
          "Друзья заходят по IP: 203.0.113.8  (порт UDP 7777)")
    check("hired", translate(table, prepared, "You hired Scrapper (300 credits)"), "Вы наняли робота «Утильщик» (300 кр.)")
    check("hired by the red side", translate(table, prepared, "Red side hired Hound (250 credits)"), "Красные наняли робота «Пёс» (250 кр.)")
    check("hired, unknown call sign", translate(table, prepared, "You hired Zed (12 credits)"), "Вы наняли робота «Zed» (12 кр.)")
    check("hired format", format_display(table, "You hired %s (%d credits)", ["Drifter", "1"]), "Вы наняли робота «Бродяга» (1 кр.)")
    lab = "%.0f deg | path %.2f cm, armour %.1f | %d cuts, %d rejected | removed %.2f kg | backer %.0f HP | cut %.1f / collision %.1f ms"
    check("lab dynamic line", format_display(table, lab, ["75", "8.00", "20.0", "3", "0", "0.42", "1950", "1.3", "0.8"]),
          "75° | путь 8.00 см, броня 20.0 | вырезов 3, отклонено 0 | снято 0.42 кг | прочность основы 1950 | вырез 1.3 / коллизия 0.8 мс")
    check("lab suite line", format_display(table, "%s   case %d / %d   |   %s", ["0.25x", "3", "20", "Ручная стрельба"]),
          "0.25x   испытание 3 / 20   |   Ручная стрельба")
    check("lab english", format_display(table, "Ready | %d rounds fired", ["4"], "en"), "Ready | 4 rounds fired")

    for source, wanted in STATIC_CASES.items():
        check(f"static {source!r}", translate(table, prepared, source), wanted)
    for source, wanted in DYNAMIC_CASES:
        check(f"dynamic {source!r}", translate(table, prepared, source), wanted)
    for key, value in table.items():
        if key.startswith("Elimination") and not value.startswith("Уничтожение"):
            errors.append(f"mode name: {key!r} must start with 'Уничтожение', got {value!r}")
    for source, wanted in CASE_CASES.items():
        check(f"case {source!r}", translate(table, prepared, source), wanted)
    if not any({"Damage", "damage"} <= set(group) for group in case_groups(table)):
        errors.append("the catalog is expected to hold keys that differ only by case")
    for name in PEOPLE:
        check(f"person {name!r}", show_name(table, prepared, name, True), name)
    for label, wanted in LABEL_CASES.items():
        check(f"label {label!r}", show_name(table, prepared, label, False), wanted)
    for pattern, args, wanted in NAME_FORMATS:
        check(f"name format {pattern!r}", format_display(table, pattern, args), wanted)
    check("watch duel line", translate_line(table, prepared, "Blue Veteran (Bastion) vs Red Ace (Bastion)", [], ["Blue Veteran", "Red Ace"]),
          "Синий ветеран (Бастион) — Красный ас (Бастион)")
    # Without the names of the match a typed name in a log sentence is still copied.
    check("duel line, names unknown", translate(table, prepared, "Major (Scout frame) vs General (Raider frame)"),
          "Major (Рама «Разведчик») — General (Рама «Рейдер»)")
    check("perk, name unknown", translate(table, prepared, "Major took the perk: Coolant pump"), "Major: выбран перк «Насос охлаждения»")
    check("part, name unknown", translate(table, prepared, "Major: machine gun destroyed"), "Major: орудие «Пулемёт» уничтожено")
    check("purchase, name unknown", translate(table, prepared, "Major bought Machine gun, repairs"), "Major: куплено — Пулемёт, ремонт")
    for word, wanted in WORD_CASES.items():
        check(f"word {word!r}", translate(table, prepared, word), wanted)
    for source, wanted in LINE_CASES.items():
        check(f"line {source!r}", translate_line(table, prepared, source, PEOPLE, LABELS), wanted)
        check(f"english line {source!r}", translate_line(table, prepared, source, PEOPLE, LABELS, "en"), source)
    check("a person may be called like a robot of the game",
          translate_line(table, prepared, "Red 2: core destroyed", ["Red 2"], []), "Red 2: ядро уничтожено")
    check("a sentence of the game is not a line about a player",
          translate_line(table, prepared, "Time up: 5 kills to 3", ["Time"], []), "Время вышло: счёт убийств 5:3")
    check("a short name is not found inside a longer one",
          translate_line(table, prepared, "Иванов: core destroyed", ["Иван"], []), "Иванов: ядро уничтожено")
    check("a name may hold a private-use character",
          translate_line(table, prepared, "Major\ue000: core destroyed", ["Major\ue000"], []), "Major\ue000: ядро уничтожено")
    for source, wanted in TOOLTIP_CASES.items():
        if wanted is None:
            wanted = translate(table, prepared, source)
        check(f"tooltip {source!r}", translate_tooltip(table, prepared, source, PEOPLE, LABELS), wanted)
    if led_by_name(table, prepared, "Majority secured", PEOPLE, LABELS) or not led_by_name(table, prepared, "Red 9 respawned"):
        errors.append("led_by_name must find a whole name or a team tag, not the start of a longer word")
    check("without the names of the match a catalog word is translated",
          translate_line(table, prepared, "Recruit: Pilot knocked out"), "Рекрут: Пилот выведен из строя")
    sources = {path.name: path.read_text(encoding="utf-8") for path in sorted(SOURCE_DIR.glob("*.cpp"))}
    errors.extend(person_sentence_errors(table, prepared, sources, person_tails_of(sources.get("RobotLocale.cpp", ""))))
    check("a kill line whose victim is called like a sentence",
          translate_line(table, prepared, "Red 2 > Bob joined", ["Bob joined"], LABELS), "Красный 2 > Bob joined")
    check("a robot of the game still respawns under its label",
          translate_line(table, prepared, "Red 2 respawned", [], LABELS), "Красный 2: возрождение")
    if not person_sentence_errors(table, prepared, sources, PERSON_TAILS[:2]):
        errors.append("a sentence about a person missing from the code must be reported")
    errors.extend(bare_name_errors(sources))
    careless = {
        "A.cpp": "\tText(Who->GetPlayerName(), X, Y, Ink);\n\tMenuText(Row.Host, C0, Ty, MInk, 20.f);\n"
                 "\tText(FRobotDisplay::Ready(Who->GetPlayerName()), X, Y, Ink);\n\tMenuText(FRobotDisplay::Ready(Row.Host), C0, Ty, MInk, 20.f);\n",
    }
    if len(bare_name_errors(careless)) != 2:
        errors.append("a person's name drawn through the catalog must be reported")
    errors.extend(raw_zone_errors(sources))
    if len(raw_zone_errors({"A.cpp": 'Text(FRobotLocale::Format(TEXT("%s  /  %s"),*War->PointLetter(Here),*Z.Name),X,Y);\n'
                                     'Text(FRobotLocale::Format(TEXT("%s  /  %s"),*War->PointLetter(Here),*FRobotLocale::Tr(Z.Name)),X,Y);\n'})) != 1:
        errors.append("a capture point's name spliced in untranslated must be reported")
    errors.extend(map_name_errors(table))
    gear = gear_names()
    if len(gear) < 100:
        errors.append("the data file is expected to name the gear of the game")
    errors.extend(style_errors(table, gear))
    errors.extend(gear_twin_errors(table, gear))
    gear_keys = gear_template_keys()
    if len(gear_keys) < 10:
        errors.append("gear templates: RobotLocale.cpp lists too few sentences whose %s is a name of the game")
    if "%s joined" in gear_keys or "%s left: the AI takes their robot" in gear_keys or "%s was removed by the host" in gear_keys:
        errors.append("gear templates: a sentence about a person must not translate its %s")
    for key in gear_keys:
        if key not in table:
            errors.append(f"gear templates: {key!r} is not a catalog key")
    codex = sources.get("RobotCodexHUD.cpp", "")
    contracts = sources.get("RobotContractsHUD.cpp", "")
    if "MenuWrapLines(W->Desc," in codex or "MenuWrapLines(W->Name," in codex or "MenuWrapLines(FRobotLocale::Tr(W->Desc)" not in codex or "MenuWrapLines(FRobotLocale::Tr(W->Name)" not in codex:
        errors.append("codex: the gun's name and description must be translated before the lines are split")
    if "MenuWrapLines(Sel.Desc," in contracts or "MenuWrapLines(FRobotLocale::Tr(Sel.Desc)" not in contracts:
        errors.append("contracts: a description must be translated before the lines are split")
    reason = translate(table, prepared, "Mastery 3 (Veteran) with this frame")
    check("a hangar reason is translated, then placed in the sentence",
          format_display(table, "Not yours yet: %s", [reason]), "Пока недоступно: " + reason)
    hangar = sources.get("RobotHangarHUD.cpp", "")
    if "HangarNote = Why" not in hangar or "FRobotDisplay::Ready(HangarNote)" in hangar:
        errors.append("hangar: store the English reason and translate it when drawing")
    if 'Format(TEXT("Not yours yet: %s"), *FRobotLocale::Tr(HangarNote))' not in hangar:
        errors.append("hangar: draw the stored English reason through the sentence, so a language switch retranslates it")
    locale_cpp = sources.get("RobotLocale.cpp", "")
    if "StartsWith(Lit)" in locale_cpp and "StartsWith(Lit, ESearchCase::CaseSensitive)" not in locale_cpp:
        errors.append("templates: a literal match must be case-sensitive, as in the Python model")
    if "Contains(Item.Anchor)" in locale_cpp and "Contains(Item.Anchor, ESearchCase::CaseSensitive)" not in locale_cpp:
        errors.append("templates: an anchor match must be case-sensitive, as in the Python model")
    lower = gear_lower_keys()
    if "Other hand kept: %s" not in lower or "%s joined" in lower:
        errors.append("gear lower-case: a name after a colon is lowered; a person's name is not")
    check("a number in a gear sentence is not looked up",
          translate(table, prepared, "Machine gun + Flamethrower = Incendiary MG (tier I), 45 dps in the right hand, one MK lower"),
          "Пулемёт + Огнемёт = Зажигательный пулемёт (уровень I), 45 ед. урона/с в правой руке, на один MK ниже")
    check("english shop sentence stays english", translate(table, prepared, "Tier II: Shredder", "en"), "Tier II: Shredder")
    check("english format does not translate a gear name",
          format_display(table, "Tier %s: %s", ["II", "Shredder"], "en"), "Tier II: Shredder")
    check("format translates a gear name and keeps the tier",
          format_display(table, "Tier %s: %s", ["II", "Shredder"]), "Уровень II: Измельчитель")
    check("compare-card dps unit",
          format_display(table, "%s   %.0f dps, core %.0f", [table["Machine gun"], "90", "12"]),
          "Пулемёт   90 ед. урона/с, ядро 12")
    twins = dict(table)
    twins["Bulwark"] = twins["Bastion"]
    if len(gear_twin_errors(twins, gear)) != 1:
        errors.append("two things of the game under one Russian name must be reported")
    spoiled = dict(table)
    spoiled.update({"%.0f m": "%.0f m", "Sockets  %d / %d": "Гнёзда  %d / %d", "FIT TO MOUNT": "Установить", "Payload": "масса", "Hover pods": "подвесные подушки"})
    if len(style_errors(spoiled, gear)) != 7:
        errors.append("a Latin unit, a retired word and a wrong case must each be reported")
    for source, wanted in MAP_SENTENCES.items():
        check(f"map sentence {source!r}", translate(table, prepared, source), wanted)
    retired = dict(table)
    retired["Frostpeak Pass"] = "Перевал Фростпик"
    lower = dict(table)
    lower["Frostpeak relay"] = "Маяк ледяного перевала"
    if len(map_name_errors(retired)) != 3 or len(map_name_errors(lower)) != 1:
        errors.append("a retired or lower-case map name must be reported")
    both, repeated_sample = load_catalog('{"a": "1", "b": "2", "a": "3"}')
    if repeated_sample != ["a"] or both != {"a": "3", "b": "2"}:
        errors.append("a key written twice must be reported")

    tip = "%s - %s\n%s%s"
    check("adjacent format", format_display(table, tip, ["A", "West", "Blue", ""]), table[tip] % ("A", "West", "Blue", ""))
    check("adjacent search is ambiguous", translate({"%s%s": "%s/%s"}, prepare({"%s%s": "%s/%s"}), "AB"), "AB")

    right = {"%s: %s": "%s / %s"}
    check("rightmost separator keeps the name", apply_template(prepare(right), "Ann: Bob: msg"), "Ann: Bob / msg")

    broken = dict(table)
    broken[perk] = "без чисел"
    check("broken translation", translate(broken, prepare(broken), perk % (2, 5)), perk % (2, 5))
    missing = dict(table)
    del missing["Goal %d"]
    check("missing template falls back to the word", translate(missing, prepare(missing), "Goal 12"), "Цель 12")
    del missing["Goal"]
    check("missing template and word", translate(missing, prepare(missing), "Goal 12"), "Goal 12")
    check("unknown sentence", translate(table, prepared, "zz 4 no-such"), "zz 4 no-such")
    check("overlong", translate(table, prepared, "x" * 801), "x" * 801)
    check("empty", translate(table, prepared, ""), "")

    # DUEL-007. The elision loop in Text() is a binary search: Hi falls, so it cannot spin.
    def elision_steps(length, fits):
        lo, hi, steps = 0, length, 0
        while lo < hi:
            steps += 1
            if steps > length + 2:
                return steps
            mid = (lo + hi + 1) // 2
            if fits(mid):
                lo = mid
            else:
                hi = mid - 1
        return steps

    for length in (0, 1, 2, 17, 200):
        for limit in (0, 1, length // 2, length):
            steps = elision_steps(length, lambda mid, limit=limit: mid <= limit)
            if steps > length.bit_length() + 2:
                errors.append(f"text elision search did not finish: length {length} limit {limit} steps {steps}")
    hud = sources.get("RobotDuelHUD.cpp", "")
    if "while(Lo<Hi)" not in hud.replace(" ", ""):
        errors.append("hud: the elision search must stay the bounded binary search while(Lo<Hi)")
    if "Step < 12" not in hud and "Step<12" not in hud.replace(" ", ""):
        errors.append("minimap: a label may move toward the centre for at most 12 steps")
    weapon = sources.get("RobotWeaponRange.cpp", "")
    if "while" in weapon.split("void ARobotWeaponRange::Draw", 1)[-1].split("void ARobotWeaponRange::EndPlay", 1)[0]:
        errors.append("weapon lab draw must not add an open while loop")
    if "auto MenuMeasure" in sources.get("RobotHangarHUD.cpp", ""):
        errors.append("hangar: measure with MenuMeasure, do not keep a second copy of it")
    captions = {
        "SHOP": "МАГАЗИН",
        "Shop mark": "МАГ.",
        "Single": "Одиночный",
        "Lab single": "Одиночный",
        "Lab oblique": "Наискось",
        "Lab next": "Следующий",
        "Lab shot": "В очереди",
        "Lab resume": "Продолжить",
        "Kinetic": "Кинетический урон",
        "Kinetic chip": "Кинетика",
        "Click to wear": "Надеть",
    }
    for key, value in captions.items():
        check(f"duel-007 caption {key}", table.get(key), value)
    check("WORKSHOP is not the shop mark", translate(table, prepared, "WORKSHOP"), table["WORKSHOP"])
    check("a sentence is not rewritten by the shop mark",
          translate(table, prepared, "Shops are under the blue domes (nearest %d m)"),
          table["Shops are under the blue domes (nearest %d m)"])

    # DUEL-003.4.1: lines built by contracts, mastery, weather and the module status.
    # A %s there is a name of the game and is shown in Russian; numbers are copied.
    composed = {
        "Contract 3 cleared: Wing work": "Контракт 3 выполнен: Работа крыла",
        "Contract 12 not cleared: Legend breaker. It stays open.": "Контракт 12 не выполнен: Сокрушитель легенды. Он остаётся открытым.",
        "Contract 1: Shakedown. Your robot is on basic gear.": "Контракт 1: Обкатка. Ваш робот на базовом снаряжении.",
        "Next contract: Yard rights": "Следующий контракт: Права на Свалку",
        "Weekly: Win 3 matches   2 / 3": "Неделя: Выиграть 3 матча   2 / 3",
        "Weekly contract done: Win 3 matches": "Недельный контракт выполнен: Выиграть 3 матча",
        "Arena   |   1 vs 1 Duel   |   Rookie bots": "Арена   |   1 на 1, Дуэль   |   Боты: Новичок",
        "Arena   |   3 vs 3 Team elimination   |   Ace bots   |   enemy gear Rare +5":
            "Арена   |   3 на 3, Уничтожение команды   |   Боты: Ас   |   Снаряжение врага: Редкий +5",
        "Machine gun mastery 3: Veteran": "Пулемёт: мастерство 3 — Ветеран",
        "Aegis mastery +1240   (level 2, 9000 / 20000)": "Эгида: мастерство +1240   (уровень 2, 9000 / 20000)",
        "Aegis mastery +1240   (level 5, top)": "Эгида: мастерство +1240   (уровень 5, максимум)",
        "Unranked": "Без уровня",
        "Level 6": "Уровень 6",
        "Overcast  -12 C  breeze": "Пасмурно  -12 °C  ветер",
        "Clear  -3 C  gale  |  whiteout 4:05": "Ясно  -3 °C  сильный ветер  |  пурга через 4:05",
        "Sunset 18:40 / squall": "Закат 18:40 / шквал",
        "Morning 07:30 / sea breeze": "Утро 07:30 / морской бриз",
        "Laser x2": "Лазерные x2",
        "Smoke 4s": "Дым через 4 с",
        "Drone rebuild 40% / 12s (2 queued)": "Сборка дрона 40% / 12 с (в очереди: 2)",
        "Online 3 vs 3 / Frostpeak Pass: 2 humans, 4 AI": "Сеть 3 на 3 / Ледяной перевал: людей 2, ИИ 4",
        "TIER II   |   Fire line": "УРОВЕНЬ II   |   Огненная ветвь",
        "Fire line complete: Phoenix emblem": "Огненная ветвь завершена: Эмблема «Феникс»",
        "Arc line complete": "Дуговая ветвь завершена",
        "Epic +5 (bots only)": "Эпик +5 (только у ботов)",
    }
    for source, wanted in composed.items():
        check(f"duel-003.4.1 {source!r}", translate(table, prepared, source), wanted)
        check(f"duel-003.4.1 english {source!r}", translate(table, prepared, source, "en"), source)
    # a name a person typed is not a catalog entry and stays as typed
    check("duel-003.4.1 typed name", translate(table, prepared, "Unlocked: My own paint"), "Открыто: My own paint")
    # the module pieces are translated one by one; a sentence around a weather word is not rewritten
    check("duel-003.4.1 sentence keeps its words", translate(table, prepared, "Clear the contracts before it"), "Clear the contracts before it")

    if errors:
        print("\n".join(errors))
        return 1
    print(f"Dynamic locale checks passed: {len(table)} catalog entries, format tokens agree, sample sentences keep their numbers and names.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
