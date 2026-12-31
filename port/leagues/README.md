# Leagues

The PWHL in the launcher is the original cartridge playing with other teams. As the game starts, its team tables are swapped in memory for ones made from the spreadsheets in `pwhl/`. Your ROM file isn't changed, and the PWHL has saves of its own.

So far it's Detroit and Seattle, for single games and shootouts. The rosters are from December 31, 2026.

## Changing it

Edit the spreadsheets, then either:

- **Without building anything (Linux):** put your copies in `NHL94-files/data/pwhl/roster/`. Files that aren't there come from the app. If one has a mistake, the app's own are used, and `data/pwhl/game.log` says which line to fix.
- **For everyone:** change them here and build the app.

| File | What's in it |
|---|---|
| `teams.csv` | Names, arena, team rating, banner colors. The banners show the nickname, and the menus the city, as the game has always done. The first two are on the setup screen at the start, and the first is home |
| `colors.csv` | Home and away jerseys, as `RRGGBB` |
| `goalies.csv`, `players.csv` | Number, name, hand, weight, and ratings from 0 to 6 |
| `lines.csv` | The eight sets of lines, by jersey number |

A team needs 1 to 4 goalies, 9 to 15 forwards and 6 to 15 defense, 26 players at most. There's room for 28 teams. Accents are fine here, and are left off in the game. Names over 19 letters are shortened to an initial.

`python3 tools/check_league.py your-rom.bin` reads everything back out of the finished tables and compares it. Run it after any change.

## Logos

The logos belong to the league, so they aren't in the app or in this repo. You add your own copies, and the game shrinks them to 48 x 48 and the console's colors as it starts.

- **Linux:** open the launcher once, then run `tools/get_logos.sh /path/to/NHL94-files`. It downloads them from the league's website.
- **By hand, or on Android:** save them as `DET.png` and `SEA.png` in `data/pwhl/roster/logos/`. That's inside `NHL94-files` on Linux, and `Android/data/io.github.wylew.nhl94/files` on Android, where you may need a computer and a USB cable to reach it.

They show on the setup and matchup screens and at centre ice. A `.jpg` works too, and a plain background is taken away. Without a logo, a team has a puck with its letters.

To touch one up, save it at exactly 48 x 48 and it's used dot for dot. `SEA-ice.png`, 48 x 32, is used at centre ice instead of the logo. The ice only has the home jersey's colors.

## Where the numbers come from

`roster_source.csv`, `stats.csv` and `goalie_stats.csv` were copied from the league's website. `python3 tools/pwhl_ratings.py` turns them into `players.csv`, `goalies.csv` and `lines.csv`, and **replaces** those three. It prints the team ratings, which go into `teams.csv` by hand.

- Skating isn't in the stats, so agility and speed are guesses from scoring and ice time.
- The league doesn't publish weights, so those are guesses from height.
- Two goalies have stats so far. The others start a little below average.
- Jersey colors come from descriptions, and are close rather than exact.

## Not done yet

- The other ten teams, and photos. For now they're the cartridge's blank ones.
- Playoffs. The game's bracket needs 16 teams, so those play modes are skipped.
- The scores from around the league are made up by the game. With two teams, they sometimes play themselves.
- The title screen and the player sprites are the cartridge's.
- The [converted build](../README.md#the-converted-build) can't play it, because its addresses are fixed when it's built.

## How it works

`game/nhl94_league.c` writes new tables after the cartridge's 1 MB, in the memory the game sees, and points the game's code at them. The banners' lettering is cut from the cartridge's own. A few numbers in the code change too, such as how many teams there are. Each is explained in `fix_code()`.

Where the tables are and what's in them comes from the NHL '94 community, above all abdulahmad's [NHL94Genesis](https://github.com/abdulahmad/NHL94Genesis) and [C port](https://github.com/abdulahmad/NHL94Genesis-C-Port). The code here is our own.

This is a fan project with no connection to the PWHL or its teams. Please don't add their logos or photos to this repo. `third_party/stb_image.h`, which reads the pictures, is by Sean Barrett and in the public domain.
