"""Check Russian format templates without Unreal.

The rules match FRobotLocale: translate the template, then splice the already
rendered arguments. A translation whose % tokens differ, or that does not
match the rendered English, is rejected and the English sentence is kept.
Names captured by %s are copied through and are not looked up in the catalog.
"""
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
CATALOG = ROOT / "Content" / "Data" / "Localization" / "ru.json"
CONVERSIONS = set("diouxXfFeEgGaAcspn")
# Intentional printf tokens only. A prose percent, as in "60% faster", is not a token:
# the character after % must begin a flag, a width, a precision or a conversion.
SPECIFIER = re.compile(r"%(?:%|[-+0#]*\d*(?:\.\d+)?[diouxXfFeEgGaAcspn])")


def try_specifier(text, i):
    """A printf token starting at i, or None when the % is a literal percent in prose."""
    if i + 1 < len(text) and text[i + 1] == "%":
        return ("esc", "%%", i + 2)
    start = i
    j = i + 1
    while j < len(text) and text[j] in "-+ #0":
        j += 1
    if j < len(text) and text[j] == "*":
        j += 1
    else:
        while j < len(text) and text[j].isdigit():
            j += 1
    if j < len(text) and text[j] == ".":
        j += 1
        if j < len(text) and text[j] == "*":
            j += 1
        else:
            while j < len(text) and text[j].isdigit():
                j += 1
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


def specifiers(text):
    found = []
    i = 0
    while i < len(text):
        if text[i] != "%":
            i += 1
            continue
        match = SPECIFIER.match(text, i)
        if not match:
            i += 1
            continue
        found.append(match.group(0))
        i = match.end()
    return found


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


def match(toks, ti, text, pi, caps):
    if ti == len(toks):
        return pi == len(text)
    kind, value = toks[ti]
    if kind != "arg":
        lit = "%" if kind == "esc" else value
        if not text.startswith(lit, pi):
            return False
        return match(toks, ti + 1, text, pi + len(lit), caps)
    if value.endswith("s"):
        if ti + 1 == len(toks):
            caps.append(text[pi:])
            return True
        nkind, nvalue = toks[ti + 1]
        if nkind != "arg":
            lit = "%" if nkind == "esc" else nvalue
            start = pi
            while True:
                at = text.find(lit, start)
                if at < 0:
                    return False
                saved = len(caps)
                caps.append(text[pi:at])
                if match(toks, ti + 2, text, at + len(lit), caps):
                    return True
                del caps[saved:]
                start = at + 1
        for end in range(pi, len(text) + 1):
            saved = len(caps)
            caps.append(text[pi:end])
            if match(toks, ti + 1, text, end, caps):
                return True
            del caps[saved:]
        return False
    end = number_end(text, pi, value[-1])
    if end is None:
        return False
    caps.append(text[pi:end])
    return match(toks, ti + 1, text, end, caps)


def splice(pattern, rendered, translated):
    src = tokenize(pattern)
    dst = tokenize(translated)
    if tokens(pattern) != tokens(translated):
        return None
    caps = []
    if not match(src, 0, rendered, 0, caps):
        return None
    out = []
    arg = 0
    for kind, value in dst:
        if kind != "arg":
            out.append("%" if kind == "esc" else value)
        else:
            if arg >= len(caps):
                return None
            out.append(caps[arg])
            arg += 1
    if arg != len(caps):
        return None
    return "".join(out)


def present(table, pattern, rendered, language="ru"):
    """What the player reads after Format, Tr and stripping the literal mark."""
    if language != "ru":
        return rendered
    translated = table.get(pattern, pattern)
    body = splice(pattern, rendered, translated)
    if body is None:
        body = rendered
    return body


def main():
    table = json.loads(CATALOG.read_text(encoding="utf-8"))
    errors = []
    for key, value in table.items():
        if not str(value).strip():
            errors.append(f"empty value: {key!r}")
            continue
        left, right = specifiers(key), specifiers(value)
        if left != right:
            errors.append(f"format mismatch: {left} -> {right} | {key}")

    def expect(pattern, rendered, wanted, language="ru"):
        got = present(table, pattern, rendered, language)
        if got != wanted:
            errors.append(f"{pattern!r} rendered {rendered!r}\n  got {got!r}\n  want {wanted!r}")

    perk = "An extra module at MK%d for this battle only. Click a card or press 1, 2 or 3. No pick: your pilot starts with +%d%% health."
    weeks = "New ones every Monday. An unfinished contract stays open for %d weeks. They count in any offline match against bots."
    perk_ru = table[perk]
    weeks_ru = table[weeks]
    for number in (0, 1, 2, 5, 12, 1000000):
        expect(perk, perk % (number, number), perk_ru % (number, number))
        expect(weeks, weeks % number, weeks_ru % number)
        expect("Goal %d", "Goal %d" % number, "Цель %d" % number)
        expect("Hire  %d", "Hire  %d" % number, "Нанять  %d" % number)
        expect("%d credits", "%d credits" % number, "%d кредитов" % number)
        expect("from %d weeks ago", "from %d weeks ago" % number, "%d нед. назад" % number)
        expect("You and %d AI allies", "You and %d AI allies" % number, "Вы и %d союзников под управлением ИИ" % number)
        expect(perk, perk % (number, number), perk % (number, number), "en")

    expect("%s joined", "Scout joined", "Scout подключился")
    expect("%s joined", "Goal joined", "Goal подключился")
    expect("%s joined", "Red joined", "Red подключился")
    expect("%s joined", "Machine gun joined", "Machine gun подключился")
    expect("%s left: the AI takes their robot", "Scout left: the AI takes their robot", "Scout вышел: его робота забирает ИИ")
    expect("Red captured %s", "Red captured West relay", "Красные захватили West relay")
    expect("Blue team lost %s", "Blue team lost Inner ring", "Синие потеряли Inner ring")
    expect("%s: Reactor breach", "Scout: Reactor breach", "Scout: пробой реактора")
    expect("%s > %s", "Scout > Red", "Scout > Red")
    expect("CONTRACT %02d   |   OPEN", "CONTRACT 01   |   OPEN", "КОНТРАКТ 01   |   ОТКРЫТО")
    expect("CONTRACT %02d   |   CLEARED", "CONTRACT 12   |   CLEARED", "КОНТРАКТ 12   |   ПРОЙДЕНО")
    expect("%.2gx SPEED", "1.2x SPEED", "1.2x СКОРОСТЬ")
    expect("%.2gx SPEED", "12x SPEED", "12x СКОРОСТЬ")
    expect("%d cr +%.0f/s", "0 cr +0/s", "0 кр. +0/с")
    expect("%d cr +%.0f/s", "12 cr +5/s", "12 кр. +5/с")
    expect("Elimination: the first side to %d kills wins. Robots respawn. %d minute limit.",
           "Elimination: the first side to 5 kills wins. Robots respawn. 12 minute limit.",
           "Выбывание: первая сторона до 5 убийств побеждает. Роботы возрождаются. Лимит 12 мин.")
    expect("Friends join by IP: %s  (UDP port 7777)", "Friends join by IP: 203.0.113.8  (UDP port 7777)",
           "Друзья заходят по IP: 203.0.113.8  (порт UDP 7777)")
    expect("You hired %s (%d credits)", "You hired Scout (12 credits)", "Вы наняли Scout (12 кредитов)")

    broken = dict(table)
    broken[perk] = "без чисел"
    if present(broken, perk, perk % (2, 5)) != perk % (2, 5):
        errors.append("a translation that drops format tokens must fall back to English")
    missing = dict(table)
    del missing["Goal %d"]
    if present(missing, "Goal %d", "Goal 12") != "Goal 12":
        errors.append("a missing template must fall back to English")

    if errors:
        print("\n".join(errors))
        return 1
    print(f"Dynamic locale checks passed: {len(table)} catalog entries, format tokens agree, sample sentences keep their numbers and names.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
