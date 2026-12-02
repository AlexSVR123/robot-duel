"""Check Russian format templates without Unreal.

Two paths, matching FRobotLocale:

* format_display is Format: the caller already rendered each argument, and
  those pieces are spliced into the catalog translation. Adjacent %s and a
  name that contains a separator are not parsed out of the English sentence.
* translate is Tr: it searches the prepared catalog for a template. %s copies
  its capture and does not translate it. Two argument tokens with nothing
  between them are ambiguous and do not match. A %s before a literal tries
  the rightmost separator first. Strings longer than 800 characters are left
  alone. The C++ cache holds at most 256 entries; this script has no cache.

A translation whose % tokens differ is ignored. English mode returns the
English sentence. Names are copied through.
"""
from pathlib import Path
import json
import sys

ROOT = Path(__file__).resolve().parents[1]
CATALOG = ROOT / "Content" / "Data" / "Localization" / "ru.json"
CONVERSIONS = set("diouxXfFeEgGaAcspn")
SEARCH_MAX = 800
MATCH_TRIES = 64
SPLIT_CAP = 32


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
        while len(ats) < 256:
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


def apply_template(prepared, source):
    if len(source) > SEARCH_MAX:
        return None
    for _key, _value, src, dst, literal, anchor in prepared:
        if literal > len(source):
            continue
        if anchor and anchor not in source:
            continue
        caps = []
        tries = [0]
        if not match(src, 0, source, 0, caps, tries):
            continue
        body = fill_caps(dst, caps)
        if body is not None:
            return body
    return None


def translate(table, prepared, source, language="ru"):
    """Tr: exact entry, then a prepared template, then the kill-feed exception."""
    if language != "ru" or not source:
        return source
    if source in table:
        return table[source]
    found = apply_template(prepared, source)
    if found is not None:
        return found
    caps = []
    tries = [0]
    if match(tokenize("%s > %s"), 0, source, 0, caps, tries):
        return source
    return source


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
    body = fill(translated, args)
    return english if body is None else body


def main():
    table = json.loads(CATALOG.read_text(encoding="utf-8"))
    prepared = prepare(table)
    errors = []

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
    check("captured", translate(table, prepared, "Red captured West relay"), "Красные захватили West relay")
    check("lost", translate(table, prepared, "Blue team lost Inner ring"), "Синие потеряли Inner ring")
    check("reactor", translate(table, prepared, "Scout: Reactor breach"), "Scout: пробой реактора")
    check("reactor name with separator", translate(table, prepared, "Ann: Bob: Reactor breach"), "Ann: Bob: пробой реактора")
    check("kill feed", translate(table, prepared, "Scout > Red"), "Scout > Red")
    check("contract open", translate(table, prepared, "CONTRACT 01   |   OPEN"), "КОНТРАКТ 01   |   ОТКРЫТО")
    check("contract cleared", translate(table, prepared, "CONTRACT 12   |   CLEARED"), "КОНТРАКТ 12   |   ПРОЙДЕНО")
    check("speed tenth", translate(table, prepared, "1.2x SPEED"), "1.2x СКОРОСТЬ")
    check("speed whole", translate(table, prepared, "12x SPEED"), "12x СКОРОСТЬ")
    check("scientific", translate({"%.2g units": "ЧИСЛО %.2g"}, prepare({"%.2g units": "ЧИСЛО %.2g"}), "1.5e+10 units"), "ЧИСЛО 1.5e+10")
    check("wallet zero", translate(table, prepared, "0 cr +0/s"), "0 кр. +0/с")
    check("wallet", translate(table, prepared, "12 cr +5/s"), "12 кр. +5/с")
    check("elimination", translate(table, prepared, "Elimination: the first side to 5 kills wins. Robots respawn. 12 minute limit."),
          "Выбывание: первая сторона до 5 убийств побеждает. Роботы возрождаются. Лимит 12 мин.")
    check("ip", translate(table, prepared, "Friends join by IP: 203.0.113.8  (UDP port 7777)"),
          "Друзья заходят по IP: 203.0.113.8  (порт UDP 7777)")
    check("hired", translate(table, prepared, "You hired Scout (12 credits)"), "Вы наняли Scout (12 кр.)")
    check("hired format keeps the name", format_display(table, "You hired %s (%d credits)", ["Goal", "1"]), "Вы наняли Goal (1 кр.)")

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
    check("missing template", translate(missing, prepare(missing), "Goal 12"), "Goal 12")
    check("unknown sentence", translate(table, prepared, "zz 4 no-such"), "zz 4 no-such")
    check("overlong", translate(table, prepared, "x" * 801), "x" * 801)
    check("empty", translate(table, prepared, ""), "")

    if errors:
        print("\n".join(errors))
        return 1
    print(f"Dynamic locale checks passed: {len(table)} catalog entries, format tokens agree, sample sentences keep their numbers and names.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
