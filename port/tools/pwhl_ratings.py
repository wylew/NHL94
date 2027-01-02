"""Works out the players' ratings and first lines from the league's stats, and writes players.csv, goalies.csv and lines.csv, and the
team ratings in teams.csv.

  python3 tools/pwhl_ratings.py [leagues/pwhl]

It replaces the first three, so edits made to them by hand are lost. Ratings are 0 to 6, spread the way the cartridge's
are: about 3 on average, and a 6 is rare. Skating isn't in the stats, so agility and speed are guesses from scoring and
ice time. Players with few games are pulled towards the average. Weights aren't published: they are guesses from height."""
import csv, os, sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = sys.argv[1] if len(sys.argv) > 1 else f"{HERE}/leagues/pwhl"
WEIGHT = {"2025-26": 0.6, "2026-27": 1.0}       # this season's games count for more
SETTLE = 120.0                                  # minutes of average play mixed into everyone


def read(name):
    with open(f"{DIR}/{name}", encoding="utf-8") as f:
        return list(csv.DictReader(line for line in f if line.strip() and line[0] != "#"))


def write(name, note, columns, rows):
    with open(f"{DIR}/{name}", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"# {note}\n")
        w = csv.writer(f, lineterminator="\n")
        w.writerow(columns)
        w.writerows(rows)


def pounds(height):
    feet, inches = map(int, height.split("-"))
    return round(23.5 * (feet * 12 + inches) ** 2 / 703)


people, stats = read("roster_source.csv"), read("stats.csv")
COUNTS = ("goals", "assists", "shots", "hits", "blocks", "pim")
for p in people:
    p["min"], p["games"] = 0.0, 0.0
    p.update({c: 0.0 for c in COUNTS})
    p["group"] = p["pos"] if p["pos"] in "GD" else "F"
    for s in stats:
        if s["id"] == p["id"]:
            k, games = WEIGHT[s["season"]], int(s["games"])
            p["min"] += k * float(s["minutes"])
            p["games"] += k * games
            for c in COUNTS:
                p[c] += k * float(s[c])

skaters = [p for p in people if p["group"] != "G"]
for group in "FD":
    pool = [p for p in skaters if p["group"] == group]
    total = sum(p["min"] for p in pool)
    usual = {c: sum(p[c] for p in pool) / total for c in COUNTS}
    for p in pool:      # an hour of play
        p["r"] = {c: 60 * (p[c] + SETTLE * usual[c]) / (p["min"] + SETTLE) for c in COUNTS}
        p["r"]["ice"] = p["min"] / p["games"] if p["games"] else 6.0
        p["r"]["aim"] = (p["goals"] + 40 * usual["goals"] / usual["shots"]) / (p["shots"] + 40)
        p["r"]["shooter"] = p["r"]["shots"] / (p["r"]["shots"] + 5 * p["r"]["assists"])
        p["r"]["points"] = p["r"]["goals"] + p["r"]["assists"]
    for k in list(pool[0]["r"]):
        v = [p["r"][k] for p in pool]
        mean = sum(v) / len(v)
        spread = (sum((x - mean) ** 2 for x in v) / len(v)) ** 0.5 or 1.0
        for p in pool:
            p.setdefault("z", {})[k] = (p["r"][k] - mean) / spread


def rate(z, base=2.9):
    return max(1, min(6, round(base + 1.5 * z)))


for p in skaters:
    z, d = p["z"], p["group"] == "D"
    skill = 0.55 * z["points"] + 0.45 * z["ice"]
    p["rating"] = [
        rate(skill, 2.8), rate(0.8 * skill, 2.6 if d else 2.9),                                 # agility, speed
        rate(0.7 * z["points"] + 0.3 * z["ice"], 2.2 if d else 2.9),                            # offensive awareness
        rate(0.35 * z["blocks"] + 0.65 * z["ice"], 3.1 if d else 2.9),                          # defensive awareness
        rate(0.8 * z["shots"] + 0.2 * z["goals"], 2.6), rate(z["hits"], 2.9 if d else 2.5),     # shot power, checking
        rate(0.6 * z["assists"] + 0.4 * z["ice"], 2.7), rate(z["aim"], 1.3 if d else 2.9),      # stick handling, shot accuracy
        rate(z["ice"], 3.1), rate(z["shooter"], 2.6), rate(z["assists"], 2.6),                  # endurance, shoot or pass, passing
        rate(0.6 * z["pim"] + 0.4 * z["hits"], 2.6)]                                            # aggressiveness
    p["worth"] = z["ice"] + 0.7 * z["points"]

goalie_stats = read("goalie_stats.csv")
usual = sum(int(s["saves"]) for s in goalie_stats) / sum(int(s["shots_against"]) for s in goalie_stats)
for p in people:
    if p["group"] == "G":
        mine = [s for s in goalie_stats if s["id"] == p["id"]]
        faced, saved = (sum(WEIGHT[s["season"]] * int(s[c]) for s in mine) for c in ("shots_against", "saves"))
        level = 3.0 + ((saved + 250 * usual) / (faced + 250) - usual) * 150 + (0.4 if faced > 100 else -0.6)
        a, b = max(1, min(6, round(level))), max(1, min(6, round(level - 0.4)))
        p["worth"] = 3 * level + sum(int(s["games"]) for s in mine if s["season"] == "2026-27") + 0.15 * sum(int(s["games"]) for s in mine if s["season"] != "2026-27")
        p["rating"] = [a, 3, a, 2, a, b, a, b]                      # agility speed def_awareness puck_control, saves: stick right left, glove right left

players, goalies, lines = [], [], []
for team in dict.fromkeys(p["team"] for p in people):
    club = [p for p in people if p["team"] == team]
    g = sorted((p for p in club if p["group"] == "G"), key=lambda p: -p["worth"])
    f = sorted((p for p in club if p["group"] == "F"), key=lambda p: -p["worth"])
    d = sorted((p for p in club if p["group"] == "D"), key=lambda p: -p["worth"])
    for i, p in enumerate(g):
        goalies.append([team, p["number"], p["name"], p["hand"], pounds(p["height"]), 13 if i == 0 else 3 if i == 1 else 1] + p["rating"])
    players += [[team, p["number"], p["name"], p["group"], p["hand"], pounds(p["height"])] + p["rating"] for p in f + d]

    # Three lines: the three best centers and the six best others, wings on their own sides where it can
    trios = []
    centers = [p for p in f if p["pos"] == "C"][:3]
    wings = [p for p in f if p not in centers]
    for c in sorted(centers, key=lambda p: -p["worth"]):
        a = wings.pop(0)
        want = "R" if a["pos"] == "LW" else "L"
        b = next((w for w in wings if w["pos"] == want + "W"), wings[0])
        wings.remove(b)
        trios.append((a, c, b) if a["pos"] == "LW" or b["pos"] == "RW" else (b, c, a))
    pairs = [tuple(sorted(d[i:i + 2], key=lambda p: p["hand"] == "R")) for i in (0, 2, 4)]
    spare = max((p for p in f if id(p) not in {id(q) for q in trios[0]}), key=lambda p: p["worth"])

    def row(name, pair, trio, extra):
        lines.append([team, name, g[0]["number"]] + [p["number"] for p in (*pair, *trio, extra)])
    row("OFF", pairs[0], trios[0], spare)
    row("SC1", pairs[0], trios[0], spare)
    row("SC2", pairs[1], trios[1], trios[0][1])
    row("CHK", pairs[2], trios[2], trios[0][1])
    row("PP1", pairs[0], trios[0], spare)
    row("PP2", pairs[1], trios[1], trios[0][1])
    row("PK1", pairs[0], trios[0], spare)
    row("PK2", pairs[1], trios[1], trios[0][1])

write("goalies.csv", "start: how often she starts, 1 to 15. Ratings 0 to 6. weight in pounds (a guess, the league doesn't publish it).",
      ["team", "number", "name", "hand", "weight", "start", "agility", "speed", "def_awareness", "puck_control",
       "stick_right", "stick_left", "glove_right", "glove_left"], goalies)
write("players.csv", "pos: F or D. Ratings 0 to 6. weight in pounds (a guess, the league doesn't publish it).",
      ["team", "number", "name", "pos", "hand", "weight", "agility", "speed", "off_awareness", "def_awareness", "shot_power", "checking",
       "stick_handling", "shot_accuracy", "endurance", "shoot_or_pass", "pass_accuracy", "aggressiveness"], players)
write("lines.csv", "By jersey number. OFF: line changes off. SC1 SC2 CHK: the three lines. PP, PK: power play, penalty kill. X: the extra attacker.",
      ["team", "line", "G", "LD", "RD", "LW", "C", "RW", "X"], lines)
score = {}
for team in dict.fromkeys(p["team"] for p in people):
    best = [sum(p["rating"][:9]) / 9 for p in sorted((q for q in skaters if q["team"] == team), key=lambda q: -q["worth"])[:9]]
    keep = max((p for p in people if p["team"] == team and p["group"] == "G"), key=lambda p: p["worth"])["rating"][0]
    score[team] = sum(best) / len(best), keep
low, high = (f(0.7 * a + 0.3 * b for a, b in score.values()) for f in (min, max))
with open(f"{DIR}/teams.csv", encoding="utf-8") as f:
    rows = f.read().split("\n")
for i, row in enumerate(rows):
    cell = row.split(",")
    if cell[0] in score:                                            # from 55 to 85, best to worst
        a, b = score[cell[0]]
        cell[5:8] = [str(round(55 + 30 * (0.7 * a + 0.3 * b - low) / (high - low))), str(max(1, min(6, round(a * 2 - 4)))), str(max(1, min(6, round(6 - b * 0.8))))]
        rows[i] = ",".join(cell)
        print(cell[0], "rating", cell[5])
with open(f"{DIR}/teams.csv", "w", encoding="utf-8", newline="\n") as f:
    f.write("\n".join(rows))
