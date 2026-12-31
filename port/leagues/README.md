# Leagues

The PWHL in the launcher is the original cartridge playing with other teams. As the game starts, its team tables are swapped in memory for ones made from the spreadsheets in `pwhl/`. Your ROM file isn't changed, and the PWHL has saves of its own.

So far it's Detroit and Seattle, for single games and shootouts. The rosters are from December 31, 2026.

## Changing it

Edit the spreadsheets, then either:

- **Without building anything (Linux):** put your copies in `NHL94-files/data/pwhl/roster/`. Files that aren't there come from the app. If one has a mistake, the app's own are used, and `data/pwhl/game.log` says which line to fix.
- **For everyone:** change them here and build the app.

| File | What's in it |
|---|---|
| `teams.csv` | Names, arena, team rating, name banner. The first two are on the setup screen at the start, and the first is home |
| `colors.csv` | Home and away jerseys, as `RRGGBB` |
| `goalies.csv`, `players.csv` | Number, name, hand, weight, and ratings from 0 to 6 |
| `lines.csv` | The eight sets of lines, by jersey number |

A team needs 1 to 4 goalies, 9 to 15 forwards and 6 to 15 defense, 26 players at most. There's room for 28 teams. Accents are fine here, and are left off in the game. Names over 19 letters are shortened to an initial.

`python3 tools/check_league.py your-rom.bin` reads everything back out of the finished tables and compares it. Run it after any change.

## Where the numbers come from

`roster_source.csv`, `stats.csv` and `goalie_stats.csv` were copied from the league's website. `python3 tools/pwhl_ratings.py` turns them into `players.csv`, `goalies.csv` and `lines.csv`, and **replaces** those three. It prints the team ratings, which go into `teams.csv` by hand.

- Skating isn't in the stats, so agility and speed are guesses from scoring and ice time.
- The league doesn't publish weights, so those are guesses from height.
- Two goalies have stats so far. The others start a little below average.
- Jersey colors come from descriptions, and are close rather than exact.

## Not done yet

- The other ten teams, logos and photos. For now there's a puck with each team's letters, and the cartridge's blank photos.
- Playoffs. The game's bracket needs 16 teams, so those play modes are skipped.
- The scores from around the league are made up by the game. With two teams, they sometimes play themselves.
- The title screen and the player sprites are the cartridge's.
- The [converted build](../README.md#the-converted-build) can't play it, because its addresses are fixed when it's built.

## How it works

`game/nhl94_league.c` writes new tables after the cartridge's 1 MB, in the memory the game sees, and points the game's code at them. The banners' lettering is cut from the cartridge's own. A few numbers in the code change too, such as how many teams there are. Each is explained in `fix_code()`.

Where the tables are and what's in them comes from the NHL '94 community, above all abdulahmad's [NHL94Genesis](https://github.com/abdulahmad/NHL94Genesis) and [C port](https://github.com/abdulahmad/NHL94Genesis-C-Port). The code here is our own.

This is a fan project with no connection to the PWHL or its teams. Please don't add their logos or photos to this repo.
