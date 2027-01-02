"""Builds a league into your own cartridge ROM in memory, reads every team back out the way the game does, and compares it with the
spreadsheets. Also checks the header of the ROM file that Save PWHL ROM makes. Then checks that spreadsheets with mistakes are refused with a reason, and leave the ROM as it was.

  python3 tools/check_league.py /path/to/nhl94.bin [leagues/pwhl]        (needs a C compiler)"""
import csv, os, struct, subprocess, sys, tempfile, unicodedata

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM, DIR = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else f"{HERE}/leagues/pwhl")
FILES = ["teams", "colors", "goalies", "players", "lines"]
MAIN = r'''
#include "nhl94_league.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t rom[0x400000], was[0x400000];
int main(int n, char **a)
{
    if (n < 8) return 9;
    const char *text[5]; char why[300]; FILE *f = fopen(a[1], "rb"); if (!f || !fread(rom, 1, sizeof rom, f)) return 9;
    fclose(f); memcpy(was, rom, sizeof rom);
    for (int i = 0; i < 5; i++) { char *s = calloc(1, 1 << 18); f = fopen(a[2 + i], "rb"); if (!f) return 9; if (!fread(s, 1, (1 << 18) - 1, f)) s[0] = 0; fclose(f); text[i] = s; }
    int teams = nhl94_league_apply(rom, text, NULL, why, sizeof why);
    if (!teams) { printf("%s\n", why); return memcmp(rom, was, sizeof rom) ? 8 : 1; }
    nhl94_league_finish(rom);
    f = fopen(a[7], "wb"); fwrite(rom, 1, LEAGUE_ROM_SIZE, f); return fclose(f);
}'''


def rows(name):
    with open(f"{DIR}/{name}.csv", encoding="utf-8") as f:
        return list(csv.DictReader(line for line in f if line.strip() and line[0] != "#"))


def plain(s):
    s = unicodedata.normalize("NFD", s).encode("ascii", "ignore").decode()
    return s if len(s) <= 19 else f"{s[0]}. {s.split(' ', 1)[1]}"


with tempfile.TemporaryDirectory() as d:
    open(f"{d}/main.c", "w").write(MAIN)
    subprocess.run(["cc", "-O1", "-g", "-Wall", "-Wextra", "-fsanitize=address,undefined", f"-I{HERE}/game", f"{d}/main.c", f"{HERE}/game/nhl94_league.c", f"{HERE}/game/nhl94_picture.c", f"{HERE}/game/nhl94_hair.c", "-o", f"{d}/build"], check=True)

    def build(changed=None, text=None):
        paths = []
        for f in FILES:
            paths.append(f"{DIR}/{f}.csv")
            if f == changed:
                paths[-1] = f"{d}/changed.csv"
                open(paths[-1], "w", encoding="utf-8").write(text)
        r = subprocess.run([f"{d}/build", ROM, *paths, f"{d}/out.bin"], capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
        return r.returncode, (r.stdout + r.stderr).strip()

    code, why = build()
    assert code == 0 and not why, why
    rom = open(f"{d}/out.bin", "rb").read()
    w = lambda a: struct.unpack_from(">H", rom, a)[0]
    u = lambda a: struct.unpack_from(">I", rom, a)[0]

    def string(a):
        n = w(a)
        return rom[a + 2:a + n].rstrip(b"\0").decode(), a + n

    goalies, players, lines, seen = rows("goalies"), rows("players"), rows("lines"), 0
    G = {"agility": 1, "speed": 2, "def_awareness": 4, "puck_control": 5, "stick_right": 10, "stick_left": 11, "glove_right": 12, "glove_left": 13}
    S = {"agility": 1, "speed": 2, "off_awareness": 3, "def_awareness": 4, "shot_power": 5, "checking": 6, "stick_handling": 8, "shot_accuracy": 9,
         "endurance": 10, "shoot_or_pass": 11, "pass_accuracy": 12, "aggressiveness": 13}
    for t, team in enumerate(rows("teams")):
        b = u(0x30E + 4 * t)
        at, got = b + w(b + 4), []
        for _ in range(4):
            s, at = string(at)
            got.append(s)
        assert got == [plain(team["city"]), team["team"], plain(team["nickname"]), team["arena"]], got
        club = [p for p in goalies if p["team"] == team["team"]]
        club += [p for k in "FD" for p in players if p["team"] == team["team"] and p["pos"] == k]
        at = b + w(b)
        for p in club:
            name, at = string(at)
            number, r = rom[at] >> 4, [int(c, 16) for c in rom[at + 1:at + 8].hex()]
            assert (name, number * 10 + (rom[at] & 15)) == (plain(p["name"]), int(p["number"])), (name, p)
            assert abs(100 + 8 * r[0] - int(p["weight"])) <= 4 and r[7] == (p["hand"] == "R"), (name, r)
            for k, i in (G if "start" in p else S).items():
                assert r[i] == int(p[k]), (name, k)
            at += 8
            seen += 1
        assert w(at) == 2
        assert rom[b + w(b + 8) + 3] >> 4 == sum(p.get("pos") == "F" for p in club)
        assert [int(c, 16) for c in rom[b + w(b + 10):b + w(b + 10) + 2].hex()][:sum("start" in p for p in club)] == [int(p["start"]) for p in club if "start" in p]
        for k, line in enumerate(["OFF", "SC1", "SC2", "CHK", "PP1", "PP2", "PK1", "PK2"]):
            want = next(x for x in lines if x["team"] == team["team"] and x["line"] == line)
            got = [club[i - 1]["number"] for i in rom[b + w(b + 6) + 8 * k:b + w(b + 6) + 8 * k + 7]]
            assert got == [want[c] for c in ("G", "LD", "RD", "LW", "C", "RW", "X")], (team["team"], line)
    side = {i: team.get("conference") for i, team in enumerate(rows("teams"))}
    if sorted(set(side.values())) != [""] and None not in side.values():
        seats, ever = u(0x17D26), set()
        for k in range(32):
            row, best = rom[seats + k * 16:seats + k * 16 + 16], rom[seats + 512 + k * 8:seats + 520 + k * 8]
            assert row[::2] == row[1::2] and sorted(row[::2]) == sorted(set(best)) and len(set(best)) == 8, "eight teams in a draw"
            for half in (row[:8:2], row[8::2]):
                assert len({side[t] for t in half}) == 1, "a conference on each side"
                place = [sorted(half, key=best.index).index(t) + 1 for t in half]
                assert place in ([1, 3, 2, 4], [1, 4, 2, 3]), "first place plays third or fourth"
            ever |= set(row)
        assert len(ever) == len(side), "every team is in some draw"
        print("  32 playoff draws, with every team in some of them")
    total = sum(u(a) for a in range(0, 0xFFAC0, 4) if a != 0x18C) & 0xFFFFFFFF
    assert total == u(0xFFADC), "the cartridge's own sum"
    assert len(rom) == u(0x1A4) + 1 == 0x200000 and rom[0x120:0x12F] == rom[0x150:0x15F] == b"PWHL Hockey '94", "the saved ROM's header"
    assert sum(struct.unpack(f">{(len(rom) - 0x200) // 2}H", rom[0x200:])) & 0xFFFF == w(0x18E), "the saved ROM's own sum"
    print(f"{t + 1} teams, {seen} players, their lines and ratings all read back as written")

    def edit(name, old, new, count=1):
        s = open(f"{DIR}/{name}.csv", encoding="utf-8").read()
        assert old in s, old
        return name, s.replace(old, new, count)
    first = players[0]
    for what, (name, text) in {
        "a rating of 9": edit("players", f',{first["weight"]},{first["agility"]},', f',{first["weight"]},9,'),
        "two with one number": edit("players", f'{first["team"]},{first["number"]},', f'{first["team"]},{players[1]["number"]},'),
        "a team that isn't there": edit("players", first["team"] + ",", "XXX,"),
        "a line with a stranger": edit("lines", "," + lines[0]["C"] + ",", ",99,"),
        "no goalies": ("goalies", "team,number,name\n"), "nothing at all": ("teams", ""),
        "a color that isn't one": edit("colors", "222222", "black"),
        "a banner color it lacks": edit("teams", ",maroon", ",pink"),
        "not a spreadsheet": ("players", "\x01\x02,,,\"\"\"\n" * 500),
    }.items():
        code, why = build(name, text)
        assert code == 1 and why and "runtime error" not in why and "Sanitizer" not in why, (what, code, why)
        print(f"  refused {what}: {why}")
