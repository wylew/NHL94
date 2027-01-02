"""Copies names, numbers and stats for everyone in roster_source.csv from the SportsDataverse's PWHL data, and lists players who
have dressed for a team lately but aren't on it in roster_source.csv, or are on it and have since dressed for another.

  git clone --depth 1 https://github.com/sportsdataverse/fastRhockey-pwhl-data
  python3 tools/pwhl_stats.py fastRhockey-pwhl-data [leagues/pwhl]        (needs pandas and pyarrow)

The data is under the Creative Commons Attribution 4.0 license. After it, run pwhl_ratings.py."""
import csv, os, sys
import pandas as pd

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA, DIR = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else f"{HERE}/leagues/pwhl"
SEASONS = {2026: "2025-26", 2027: "2026-27"}
NOW = max(SEASONS)


def table(name, season):
    d = pd.read_parquet(f"{DATA}/pwhl/{name}/parquet/{'pwhl_schedule' if name == 'schedules' else name}_{season}.parquet")
    return d.astype({c: int for c in ("game_id", "player_id", "team_id") if c in d})


def dump(name, columns, rows):
    with open(f"{DIR}/{name}", "w", encoding="utf-8", newline="\n") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(columns)
        w.writerows(rows)


people = list(csv.DictReader(open(f"{DIR}/roster_source.csv", encoding="utf-8")))
ids = {int(p["id"]) for p in people}
days = table("schedules", NOW)
days = {g: i for i, g in enumerate(days.assign(day=pd.to_datetime(days.game_date.str[5:].map(lambda d: f"{d} {NOW if d[:3] in ('Jan', 'Feb', 'Mar', 'Apr', 'May') else NOW - 1}"))).sort_values(["day", "game_id"]).game_id)}
dressed = table("game_rosters", NOW)
last = dressed.assign(day=dressed.game_id.map(days)).sort_values("day").groupby("player_id").tail(1).set_index("player_id")
for p in people:
    i = int(p["id"])
    if i in last.index:
        r = last.loc[i]
        p["name"] = f"{r.first_name} {r.last_name}"
        if r.team_abbr == p["team"]:
            p["number"] = int(r.jersey_number)
        else:
            print(f"{p['name']} is on {p['team']} here, but last dressed for {r.team_abbr}")
for i, r in last.iterrows():
    if i not in ids:
        print(f"{r.first_name} {r.last_name} ({i}, {r.position}) last dressed for {r.team_abbr}, and isn't here")
dump("roster_source.csv", list(people[0]), [list(p.values()) for p in people])

skaters, goalies = [], []
for season, label in sorted(SEASONS.items(), reverse=True):
    games = table("schedules", season)
    games = set(games[games.game_type == "regular"].game_id)
    s = table("skater_box", season)
    s = s[s.game_id.isin(games) & s.player_id.isin(ids) & (s.time_on_ice > 0)]
    for i, d in s.groupby("player_id"):
        skaters.append([i, label, len(d)] + [int(d[c].sum()) for c in ("goals", "assists", "shots", "hits", "blocked_shots", "penalty_minutes")] + [round(d.time_on_ice.sum(), 1)])
    g = table("goalie_box", season)
    g = g[g.game_id.isin(games) & g.player_id.isin(ids) & (g.time_on_ice > 0)]
    for i, d in g.groupby("player_id"):
        goalies.append([i, label, len(d), int(d.shots_against.sum()), int(d.saves.sum())])
dump("stats.csv", ["id", "season", "games", "goals", "assists", "shots", "hits", "blocks", "pim", "minutes"], skaters)
dump("goalie_stats.csv", ["id", "season", "games", "shots_against", "saves"], goalies)
print(len(people), "players,", len(skaters), "skater seasons,", len(goalies), "goalie seasons")
