"""Experience per match: hand-built matches run through the shipped formulas.

    python3 Tools/xp_sim.py                    # tables and checks with the numbers in RobotDuelData.json
    python3 Tools/xp_sim.py --set matchScore.perPointSecond=0.8 --set rewards.perScore=2.5
    python3 Tools/xp_sim.py --markdown         # the same as Markdown tables, for docs/EXPERIENCE.md

It mirrors FRobotMatchScore (score, activity, places and awards, RobotMatchScore.cpp) and
FRobotRewards::Experience (RobotRewards.cpp). The column "Old" is the formula the game used
before issue #161 (the OLD constants below), kept for comparison. A change to either C++ file
belongs here too; docs/EXPERIENCE.md says what the checks at the end are for.

--set takes a path under "rules" in the data file and a number; it changes nothing on disk.
The script only reads files and exits with 1 when a check fails. The game is not run: the
rosters are written by hand, so the numbers show proportions, not what a real match pays.
"""
from pathlib import Path
import argparse
import json
import sys

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "Content" / "Data" / "RobotDuelData.json"

# The formula before issue #161: arena result + damage + parts; large maps: result by the minute + kills,
# captures and a quarter of the war credits earned (most of them passive income in a zone).
OLD = dict(win=350, loss=120, perDamage=0.4, perPart=30,
           salvageWar=dict(win=150, loss=50, maxMinutes=20, kill=150, capture=100, credit=0.25),
           sectorControl=dict(win=150, loss=50, maxMinutes=20, kill=100, capture=250, credit=0.25))
# War credits for the old formula: 0.5 per damage and about 600 per kill (kill bonus 300 + a bounty of a quarter of
# ~1200 of gear), plus passive income while up and out of the shop (sector control: 2/s + 2.5/s per point held).
CREDITS = dict(perDamage=0.5, perKill=600, sectorBase=2.0, sectorPerPoint=2.5)


def rules(overrides):
    data = json.loads(DATA.read_text(encoding="utf-8"))["rules"]
    for item in overrides:
        path, _, value = item.partition("=")
        node = data
        keys = path.split(".")
        for key in keys[:-1]:
            node = node.setdefault(key, {})
        node[keys[-1]] = float(value)
    return data


def pilot(name, team, **k):
    line = dict(name=name, team=team, dmg=0, k=0, a=0, parts=0, d=0, cap=0, pt=0, contest=0, alive=0, combat=0,
                dist=0, pursuit=0, near=0, pressure=0, loot=0, shots=0, hits=0, streak=0, chain=0, first=False,
                last=0, held=0, rate=0, shop=0.1, act=None)
    line.update(k)
    return line


# ---- FRobotMatchScore ----

ACTIVITY_KEYS = [("killParticipation", "kp"), ("damageShare", "share"), ("distance", "dist"), ("pursuit", "pursuit"),
                 ("survival", "alive"), ("combat", "combat"), ("nearPoints", "near"), ("pointPressure", "pressure"),
                 ("loot", "loot")]


def activities(R, lines, mode):
    team_kills, team_damage = {}, {}
    for L in lines:
        team_kills[L["team"]] = team_kills.get(L["team"], 0) + max(0, L["k"])
        team_damage[L["team"]] = team_damage.get(L["team"], 0) + max(0, L["dmg"])
    value = dict(
        kp=lambda L: max(0, L["k"] + L["a"]) / team_kills[L["team"]] if team_kills[L["team"]] else 0,
        share=lambda L: max(0, L["dmg"]) / team_damage[L["team"]] if team_damage[L["team"]] else 0,
        dist=lambda L: L["dist"], pursuit=lambda L: L["pursuit"], alive=lambda L: L["alive"],
        combat=lambda L: min(1, L["combat"] / L["alive"]) if L["alive"] else 0,
        near=lambda L: L["near"], pressure=lambda L: L["pressure"], loot=lambda L: L["loot"])
    weights = R["matchScore"].get("activity", {})
    parts = [p for p in ACTIVITY_KEYS[:6]]
    if mode["points"]:
        parts += ACTIVITY_KEYS[6:8]
    if mode["loot"]:
        parts += ACTIVITY_KEYS[8:]
    total = [0.0] * len(lines)
    weight = [0.0] * len(lines)
    for data_key, key in parts:
        w = weights.get(data_key, 0)
        if not w > 0:
            continue
        values = [max(0, value[key](L)) for L in lines]
        best = max(values)
        if best <= 0:
            continue
        for i, v in enumerate(values):
            total[i] += w * v / best
            weight[i] += w
    return [min(1, max(0, total[i] / weight[i])) if weight[i] else 0 for i in range(len(lines))]


def score(R, L, mode, active):
    S = R["matchScore"]
    t = max(0, L["dmg"]) * S["perDamage"] + L["k"] * S["perKill"] + L["a"] * S["perAssist"] + L["parts"] * S["perPart"]
    t += L["cap"] * S["perCapture"]
    contest = min(max(0, L["contest"]), max(0, L["pt"]))
    t += (max(0, L["pt"]) - contest) * S["perPointSecond"] + contest * S["perContestSecond"]
    if mode["loot"]:
        t += L["loot"] * S.get("perLoot", 0)
    t += min(1, max(0, active)) * S["perActivity"]
    if mode["respawns"]:
        t += L["d"] * S["perDeath"]
    return max(0, t)


def three(values, default):
    return values[:3] if values and len(values) >= 3 else default


def tier_of(value, thresholds):
    tier = 0
    for i, x in enumerate(thresholds[:3]):
        if value >= x - 1e-6:
            tier = i + 1
    return tier


def awards(R, lines, scores, i, place, mode):
    A = R["matchAwards"]
    L = lines[i]
    n = len(lines)
    out = []
    if n >= max(1, A["minPilots"]):
        avg_score = sum(scores) / n
        avg_kills = sum(x["k"] for x in lines) / n
        avg_damage = sum(x["dmg"] for x in lines) / n
        best = lambda key: max(x[key] for x in lines)
        top = lambda key: L[key] > 0 and L[key] >= best(key) - 0.001
        ratios = three(A.get("tierRatios"), [1.5, 2, 3])
        ratio_tier = lambda v, avg: tier_of(v, [r * avg for r in ratios]) if avg > 0 else 0
        if place == 1 and scores[i] > 0:
            out.append("MVP")
        if L["d"] == 0 and scores[i] > 0 and scores[i] >= A["immortalShare"] * avg_score:
            out.append("Immortal")
        if top("k") and L["k"] >= A["assassinMinKills"] and ratio_tier(L["k"], avg_kills):
            out.append("Assassin %d" % ratio_tier(L["k"], avg_kills))
        if top("dmg") and ratio_tier(L["dmg"], avg_damage):
            out.append("Wrecker %d" % ratio_tier(L["dmg"], avg_damage))
        if top("parts") and L["parts"] >= A["surgeonMinParts"]:
            out.append("Surgeon")
        guardian = three(A.get("guardianSeconds"), [120, 240, 360])
        if mode["points"] and top("pt") and tier_of(L["pt"], guardian):
            out.append("Guardian %d" % tier_of(L["pt"], guardian))
        if mode["points"] and top("cap") and L["cap"] >= A["conquerorMinCaptures"]:
            out.append("Conqueror")
        if top("a") and L["a"] >= A["wingmanMinAssists"]:
            out.append("Wingman")
        aim = lambda x: x["hits"] / x["shots"] if x["shots"] >= max(1, A["marksmanMinShots"]) and x["dmg"] >= avg_damage else -1
        if aim(L) >= A["marksmanMinAccuracy"] and aim(L) >= max(aim(x) for x in lines) - 0.0001:
            out.append("Marksman")
        if L["first"]:
            out.append("First strike")
    if tier_of(L["streak"], three(A.get("streaks"), [3, 5, 7])):
        out.append("Streak %d" % tier_of(L["streak"], three(A.get("streaks"), [3, 5, 7])))
    if tier_of(L["chain"], three(A.get("chains"), [2, 3, 4])):
        out.append("Multi-kill %d" % tier_of(L["chain"], three(A.get("chains"), [2, 3, 4])))
    if L["last"] > 0:
        out.append("Last one standing")
    if L["held"] > 0:
        out.append("Held the line")
    return out


# ---- FRobotRewards::Experience, and the formula before it ----

def experience(R, mode, won, seconds, row_score, place, pilots, award_count):
    """The lines of the experience screen, in order: (label, experience)."""
    W = R["rewards"]
    lines = []
    if mode["kind"] == "arena":
        lines.append(("Victory" if won else "Defeat", W["win"] if won else W["loss"]))
        per_score = W.get("perScore", 2)
    else:
        war = W["sectorControl" if mode["kind"] == "sector" else "salvageWar"]
        minutes = min(max(0, seconds / 60), max(0, war["maxMinutes"]))
        lines.append(("Victory" if won else "Defeat", (war["winPerMinute"] if won else war["lossPerMinute"]) * minutes))
        per_score = war.get("perScore", 3)
    base = max(0, row_score) * max(0, per_score)
    lines.append(("Match score", base))
    rec = W.get("recognition", {})
    if pilots >= max(1, rec.get("minPilots", 4)):
        share = {1: rec.get("first", 0.15), 2: rec.get("second", 0.10), 3: rec.get("third", 0.05)}.get(place, 0)
        lines.append(({1: "1st place", 2: "2nd place", 3: "3rd place"}.get(place, ""), base * share))
        lines.append(("Match awards", base * rec.get("perAward", 0.03) * min(max(0, award_count), max(0, int(rec.get("maxAwards", 4))))))
    return [(label, max(0, round(value))) for label, value in lines if round(value) > 0]


def old_experience(L, mode, won, seconds, held):
    if mode["kind"] == "arena":
        return (OLD["win"] if won else OLD["loss"]) + L["dmg"] * OLD["perDamage"] + L["parts"] * OLD["perPart"]
    O = OLD["sectorControl" if mode["kind"] == "sector" else "salvageWar"]
    minutes = min(seconds / 60, O["maxMinutes"])
    rate = L["rate"] if L["rate"] else CREDITS["sectorBase"] + CREDITS["sectorPerPoint"] * held
    credits = L["alive"] * (1 - L["shop"]) * rate + L["dmg"] * CREDITS["perDamage"] + L["k"] * CREDITS["perKill"]
    return (O["win"] if won else O["loss"]) * minutes + L["k"] * O["kill"] + L["cap"] * O["capture"] + credits * O["credit"]


def run(R, match):
    lines, mode, seconds = match["lines"], match["mode"], match["seconds"]
    active = activities(R, lines, mode)
    # a replayed real match pins each pilot's activity as the screen showed it (its parts were not recorded)
    active = [L["act"] if L["act"] is not None else a for L, a in zip(lines, active)]
    scores = [score(R, L, mode, a) for L, a in zip(lines, active)]
    order = sorted(range(len(lines)), key=lambda i: (-round(scores[i], 2), -lines[i]["k"], -lines[i]["dmg"], lines[i]["d"], i))
    place = {i: p + 1 for p, i in enumerate(order)}
    rows = []
    for i, L in enumerate(lines):
        won = L["team"] == match["winner"]
        got = awards(R, lines, scores, i, place[i], mode)
        xp = experience(R, mode, won, seconds, scores[i], place[i], len(lines), len(got))
        rows.append(dict(name=L["name"], team=L["team"], won=won, place=place[i], score=round(scores[i]),
                         activity=round(active[i] * 100), awards=got, xp=sum(v for _, v in xp), lines=xp,
                         old=round(old_experience(L, mode, won, seconds, match.get("held", {}).get(L["team"], 0)))))
    rows.sort(key=lambda r: r["place"])
    return rows


ARENA = dict(kind="arena", respawns=False, points=False, loot=False)
SECTOR = dict(kind="sector", respawns=True, points=True, loot=False)
SALVAGE = dict(kind="salvage", respawns=True, points=False, loot=True)

MATCHES = [
    dict(id="arena_close", title="Arena 3v3, a hard-won win (4 min)", mode=ARENA, seconds=240, winner=0, lines=[
        pilot("Carry (won)", 0, dmg=1800, k=2, a=1, parts=6, alive=240, combat=150, dist=520, pursuit=60),
        pilot("Support (won)", 0, dmg=1100, k=1, a=2, parts=3, d=1, alive=200, combat=120, dist=430, pursuit=40),
        pilot("Passive (won, hung back)", 0, dmg=300, parts=1, alive=240, combat=30, dist=180, pursuit=5),
        pilot("Carry (lost)", 1, dmg=1800, k=1, parts=6, d=1, alive=230, combat=160, dist=480, pursuit=50),
        pilot("Average (lost)", 1, dmg=800, a=1, parts=2, d=1, alive=190, combat=90, dist=360, pursuit=25),
        pilot("First out (lost)", 1, dmg=150, d=1, alive=70, combat=25, dist=150, pursuit=10)]),
    dict(id="arena_runner", title="The same win, but the passive pilot runs about for activity", mode=ARENA, seconds=240, winner=0, lines=[
        pilot("Carry (won)", 0, dmg=1800, k=2, a=1, parts=6, alive=240, combat=150, dist=520, pursuit=60),
        pilot("Support (won)", 0, dmg=1100, k=1, a=2, parts=3, d=1, alive=200, combat=120, dist=430, pursuit=40),
        pilot("Runner (won, little damage)", 0, dmg=300, parts=1, alive=240, combat=60, dist=1100, pursuit=150),
        pilot("Carry (lost)", 1, dmg=1800, k=1, parts=6, d=1, alive=230, combat=160, dist=480, pursuit=50),
        pilot("Average (lost)", 1, dmg=800, a=1, parts=2, d=1, alive=190, combat=90, dist=360, pursuit=25),
        pilot("First out (lost)", 1, dmg=150, d=1, alive=70, combat=25, dist=150, pursuit=10)]),
    dict(id="arena_stomp", title="Arena 3v3, a stomp (3 min)", mode=ARENA, seconds=180, winner=0, lines=[
        pilot("Best (won)", 0, dmg=1500, k=2, parts=6, alive=180, combat=100, dist=380, pursuit=60),
        pilot("Second (won)", 0, dmg=1300, k=1, a=1, parts=5, alive=180, combat=100, dist=360, pursuit=50),
        pilot("Third (won)", 0, dmg=900, a=2, parts=3, alive=180, combat=80, dist=340, pursuit=40),
        pilot("Best (lost)", 1, dmg=700, parts=2, d=1, alive=170, combat=90, dist=300, pursuit=20),
        pilot("Average (lost)", 1, dmg=350, parts=1, d=1, alive=130, combat=60, dist=260, pursuit=10),
        pilot("Worst (lost)", 1, dmg=100, d=1, alive=80, combat=30, dist=200, pursuit=5)]),
    dict(id="lobby_strong", title="Player X among strong pilots (arena 3v3, win, 5 min)", mode=ARENA, seconds=300, winner=0, lines=[
        pilot("Player X", 0, dmg=1200, k=1, a=1, parts=4, alive=300, combat=150, dist=400, pursuit=40),
        pilot("Strong ally 1", 0, dmg=2000, k=1, a=1, parts=7, alive=300, combat=200, dist=550, pursuit=70),
        pilot("Strong ally 2", 0, dmg=1700, k=1, a=1, parts=6, d=1, alive=260, combat=180, dist=500, pursuit=60),
        pilot("Strong enemy 1", 1, dmg=2100, k=1, parts=7, d=1, alive=290, combat=210, dist=560, pursuit=70),
        pilot("Strong enemy 2", 1, dmg=1600, a=1, parts=5, d=1, alive=270, combat=170, dist=480, pursuit=50),
        pilot("Strong enemy 3", 1, dmg=1200, parts=4, d=1, alive=240, combat=140, dist=420, pursuit=40)]),
    dict(id="lobby_weak", title="Player X among weak pilots (arena 3v3, win, 5 min)", mode=ARENA, seconds=300, winner=0, lines=[
        pilot("Player X", 0, dmg=1200, k=1, a=1, parts=4, alive=300, combat=150, dist=400, pursuit=40),
        pilot("Weak ally 1", 0, dmg=500, k=1, parts=2, d=1, alive=220, combat=80, dist=300, pursuit=20),
        pilot("Weak ally 2", 0, dmg=400, k=1, parts=1, alive=300, combat=60, dist=250, pursuit=15),
        pilot("Weak enemy 1", 1, dmg=900, k=1, parts=3, d=1, alive=260, combat=110, dist=330, pursuit=30),
        pilot("Weak enemy 2", 1, dmg=400, d=1, alive=200, combat=60, dist=260, pursuit=10),
        pilot("Weak enemy 3", 1, dmg=200, d=1, alive=150, combat=40, dist=200, pursuit=5)]),
    dict(id="duel_close", title="Duel, an even fight (2.5 min)", mode=ARENA, seconds=150, winner=0, lines=[
        pilot("Winner", 0, dmg=1300, k=1, parts=5, alive=150, combat=120, dist=300, pursuit=50),
        pilot("Loser", 1, dmg=1150, parts=4, d=1, alive=150, combat=120, dist=320, pursuit=45)]),
    dict(id="duel_stomp", title="Duel, a stomp (1 min)", mode=ARENA, seconds=70, winner=0, lines=[
        pilot("Winner", 0, dmg=1250, k=1, parts=6, alive=70, combat=60, dist=120, pursuit=30),
        pilot("Loser", 1, dmg=200, d=1, alive=70, combat=40, dist=90, pursuit=5)]),
    # Fighting at the scale of a real match (issue #172: the Village match below had 4,266-8,054 damage and 44 deaths
    # in 10.5 minutes); time on points and captures as a point holder, a fragger and the rest would spend them.
    dict(id="sector", title="Sector Control 3v3 (12 min)", mode=SECTOR, seconds=720, winner=0, held={0: 1.8, 1: 1.0}, lines=[
        pilot("Point holder (won)", 0, dmg=3800, k=3, a=6, parts=10, d=4, cap=6, pt=300, contest=110, alive=600, combat=300, dist=1800, pursuit=80, near=520, pressure=320),
        pilot("Fragger (won)", 0, dmg=9500, k=13, a=4, parts=26, d=6, cap=1, pt=70, contest=30, alive=570, combat=420, dist=2900, pursuit=260, near=220, pressure=170, streak=4),
        pilot("Passive at base (won)", 0, dmg=1500, k=1, a=2, parts=3, d=3, pt=30, alive=660, combat=110, dist=800, pursuit=25, near=100, pressure=25, shop=0.4),
        pilot("Point holder (lost)", 1, dmg=3300, k=3, a=3, parts=8, d=6, cap=4, pt=240, contest=130, alive=560, combat=280, dist=1600, pursuit=60, near=450, pressure=280),
        pilot("Sniper (lost)", 1, dmg=8200, k=8, a=3, parts=20, d=4, alive=640, combat=330, dist=700, pursuit=20, near=130, pressure=230),
        pilot("Charges in and dies (lost)", 1, dmg=2800, k=1, a=3, parts=5, d=9, pt=40, contest=40, alive=470, combat=230, dist=2200, pursuit=190, near=260, pressure=70)]),
    # A real match, read off the owner's results screen (issue #172): Sector Control on Village, 3v3, 10:32, Red won on
    # reserves. Damage, K/A/D, time on points, captures for the top three and activity are as shown; the rest
    # (captures below third, parts, contested seconds) is backed out of the scores the screen showed under the
    # weights of the time (perCapture 40, perPointSecond 0.8, perContestSecond 1.5).
    dict(id="village", title="Village, Sector Control 3v3, a real match (10:32, Red won)", mode=SECTOR, seconds=632, winner=1, held={0: 1.0, 1: 1.6}, lines=[
        pilot("Blue 3", 0, dmg=6542, k=14, a=2, d=4, cap=3, pt=89, contest=22, parts=12, act=0.92, alive=550, streak=4),
        pilot("Owner (you)", 0, dmg=8054, k=7, a=7, d=8, cap=1, pt=47, contest=20, parts=23, act=0.83, alive=470),
        pilot("Red 1", 1, dmg=7063, k=5, a=0, d=8, cap=6, pt=176, contest=20, parts=8, act=0.77, alive=470),
        pilot("Red 2", 1, dmg=7076, k=8, a=1, d=12, cap=2, pt=168, contest=19, parts=4, act=0.79, alive=400),
        pilot("Red 3", 1, dmg=4870, k=7, a=2, d=4, cap=2, pt=137, contest=14, parts=10, act=0.75, alive=550),
        pilot("Blue 2", 0, dmg=4266, k=3, a=4, d=8, cap=1, pt=121, contest=26, parts=11, act=0.65, alive=470)]),
    dict(id="salvage", title="Salvage War 3v3 (10 min)", mode=SALVAGE, seconds=600, winner=0, lines=[
        pilot("Fragger (won)", 0, dmg=3800, k=6, a=1, parts=11, d=2, alive=560, combat=330, dist=2200, pursuit=200, loot=3, rate=7, streak=3),
        pilot("Salvage collector (won)", 0, dmg=900, k=1, a=2, parts=2, d=1, alive=580, combat=120, dist=3400, pursuit=60, loot=12, rate=6),
        pilot("Sits in the core (won)", 0, dmg=700, k=1, parts=2, d=1, alive=590, combat=90, dist=500, pursuit=10, loot=1, rate=15),
        pilot("Carry (lost)", 1, dmg=3300, k=3, a=1, parts=9, d=3, alive=540, combat=300, dist=2100, pursuit=180, loot=4, rate=6),
        pilot("Average (lost)", 1, dmg=1500, k=1, a=1, parts=4, d=2, alive=560, combat=200, dist=1700, pursuit=90, loot=5, rate=5),
        pilot("Weak (lost)", 1, dmg=500, d=3, alive=500, combat=120, dist=1500, pursuit=70, loot=2, rate=4)]),
]


def checks(results):
    """(check, target text, value, passed)."""
    xp = lambda match, name, key="xp": next(r[key] for r in results[match] if r["name"] == name)
    out = []
    inversions = 0
    for rows in results.values():
        for team in (0, 1):
            mine = [r for r in rows if r["team"] == team]
            inversions += sum(1 for a in mine for b in mine if a["place"] < b["place"] and a["xp"] < b["xp"])
    out.append(("Teammates where the lower place got more experience", "0", inversions, inversions == 0))
    for title, match, a, b in [
            ("Best loser / passive winner, arena", "arena_close", "Carry (lost)", "Passive (won, hung back)"),
            ("Sniper of the losers / passive winner, sector control", "sector", "Sniper (lost)", "Passive at base (won)"),
            ("Point holder of the losers / passive winner, sector control", "sector", "Point holder (lost)", "Passive at base (won)"),
            ("Best loser / pilot sitting in the core (won), salvage war", "salvage", "Carry (lost)", "Sits in the core (won)")]:
        v = xp(match, a) / xp(match, b)
        out.append((title, "> 1", round(v, 2), v > 1))
    v = xp("arena_close", "Carry (won)") / xp("arena_close", "Carry (lost)")
    out.append(("Nearly the same play, won / lost (arena carries)", "1.3 to 1.6", round(v, 2), 1.3 <= v <= 1.6))
    v = xp("duel_close", "Winner") / xp("duel_close", "Loser")
    out.append(("Even duel, winner / loser", "1.3 to 1.8", round(v, 2), 1.3 <= v <= 1.8))
    v = xp("lobby_weak", "Player X") / xp("lobby_strong", "Player X")
    out.append(("Player X, the same play: weak lobby / strong lobby", "0.85 to 1.2", round(v, 2), 0.85 <= v <= 1.2))
    v = xp("arena_runner", "Runner (won, little damage)") - xp("arena_close", "Passive (won, hung back)")
    out.append(("Running about for activity: extra experience for the passive pilot", "under 60", v, v < 60))
    v = xp("sector", "Point holder (won)") / xp("sector", "Fragger (won)")
    out.append(("Point holder / fragger of the winners, sector control", "0.8 or more", round(v, 2), v >= 0.8))
    v = xp("salvage", "Salvage collector (won)") / xp("salvage", "Sits in the core (won)")
    out.append(("Salvage collector / pilot sitting in the core, both won", "> 1", round(v, 2), v > 1))
    # issue #172, the real Village match: the same play won instead of lost, and beacon work against fighting
    v = xp("village_won", "Owner (you)") / xp("village", "Owner (you)")
    out.append(("The same play, won / lost (Village, real match)", "1.3 to 1.6", round(v, 2), 1.3 <= v <= 1.6))
    v = xp("village", "Owner (you)", "place") - xp("village", "Red 1", "place")
    out.append(("Village: Red 1 (6 captures) places above the owner (most damage, 1 capture)", "> 0", v, v > 0))
    return out


def per_minute(results):
    out = []
    for match in ("arena_close", "sector", "village", "salvage"):
        rows = results[match]
        minutes = next(m["seconds"] for m in MATCHES if m["id"] == match) / 60
        new = sum(r["xp"] for r in rows) / len(rows) / minutes
        old = sum(r["old"] for r in rows) / len(rows) / minutes
        out.append((match, round(old), round(new)))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--set", action="append", default=[], metavar="PATH=NUMBER",
                        help="a number under rules in the data file, e.g. matchScore.perPointSecond=0.8")
    parser.add_argument("--markdown", action="store_true", help="Markdown tables")
    args = parser.parse_args()
    R = rules(args.set)
    results = {m["id"]: run(R, m) for m in MATCHES}
    village = next(m for m in MATCHES if m["id"] == "village")
    results["village_won"] = run(R, dict(village, winner=1 - village["winner"]))  # for a check; not printed
    for m in MATCHES:
        rows = results[m["id"]]
        if args.markdown:
            print("\n### " + m["title"] + "\n")
            print("| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |")
            print("| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |")
            for r in rows:
                parts = ", ".join("%s %d" % line for line in r["lines"])
                print("| %s | %d | %d | %d%% | %d | %d | %s | %s |" % (r["name"], r["place"], r["score"], r["activity"], r["old"], r["xp"], parts, ", ".join(r["awards"])))
        else:
            print("\n## " + m["title"])
            print("%-30s %5s %5s %4s %6s %6s  %s" % ("Pilot", "Place", "Score", "Act", "Old", "New", "Awards"))
            for r in rows:
                print("%-30s %5d %5d %3d%% %6d %6d  %s" % (r["name"], r["place"], r["score"], r["activity"], r["old"], r["xp"], ", ".join(r["awards"])))
    print("\n## Experience per pilot-minute (old / new)\n")
    if args.markdown:
        print("| Match | Old | New |")
        print("| --- | ---: | ---: |")
    for match, old, new in per_minute(results):
        print(("| %s | %d | %d |" if args.markdown else "%-12s %5d -> %5d") % (match, old, new))
    print("\n## Checks\n")
    if args.markdown:
        print("| Check | Target | Value | |")
        print("| --- | --- | ---: | --- |")
    failed = 0
    for title, target, value, ok in checks(results):
        failed += 0 if ok else 1
        print(("| %s | %s | %s | %s |" if args.markdown else "%-70s %-12s %8s  %s") % (title, target, value, "ok" if ok else "FAIL"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
