# Leagues

The PWHL in the launcher is the original cartridge playing with other teams. As the game starts, its team tables are swapped in memory for ones made from the spreadsheets in `pwhl/`. Your ROM file isn't changed, and the PWHL has saves of its own.

It has all twelve teams of 2026-27 and nobody else, for single games, playoffs and shootouts. The rosters are from December 31, 2026, injured players included.

## Changing it

Edit the spreadsheets, then either:

- **Without building anything (Linux):** put your copies in `NHL94-files/data/pwhl/roster/`. Files that aren't there come from the app. If one has a mistake, the app's own are used, and `data/pwhl/game.log` says which line to fix.
- **For everyone:** change them here and build the app.

| File | What's in it |
|---|---|
| `teams.csv` | Names, arena, conference, team rating, banner colors. The banners show the nickname, and the menus the city, as the game has always done. The first two are on the setup screen at the start, and the first is home |
| `colors.csv` | Home and away jerseys, as `RRGGBB` |
| `goalies.csv`, `players.csv` | Number, name, hand, weight, and ratings from 0 to 6 |
| `lines.csv` | The eight sets of lines, by jersey number |

A team needs 1 to 4 goalies, 9 to 15 forwards and 6 to 15 defense, 26 players at most. There's room for 28 teams. Accents are fine here, and are left off in the game. Names over 19 letters are shortened to an initial.

`python3 tools/check_league.py your-rom.bin` reads everything back out of the finished tables and compares it. Run it after any change.

## Logos and photos

They belong to the league and the people in them, so they aren't in the app or in this repo. You don't have to do anything for them, though: the first time there's an NHL '94 ROM, the launcher gets everyone's from the league's own services, or Wikipedia if the league has no photo of someone. It finds each face and makes them all the same size, and the game shrinks them to 48 x 48 as it starts: logos in the console's colors, photos in eight grays like the ones of 1993. The logos come first, on any connection, and PWHL waits up to 20 seconds for them when you start it. Any that are missing are tried again each time the launcher opens. On Android the photos wait for Wi-Fi. It's the only thing the app uses the internet for.

- **Android:** the photos wait for Wi-Fi. To get them again, or without Wi-Fi, choose Get PWHL Photos under ROM Files.
- **Linux:** it uses `curl`, which nearly every system has. To get them again, delete `data/pwhl/roster/pictures.done`.
- **On a computer without the game:** `tools/get_pictures.py` makes a zip for the phone, and a page with everyone on it. It needs OpenCV.
- **By hand:** put them in `data/pwhl/roster/`, inside `NHL94-files` on Linux or `Android/data/io.github.wylew.nhl94/files` on Android. A zip of your own works on Android too, if the files are named like this:

| File | What it is |
|---|---|
| `logos/SEA.png` | The logo, by the letters in `teams.csv`, for the setup and matchup screens and centre ice. A plain background is taken away |
| `logos/SEA-ice.png` | 48 x 32, for centre ice instead of the logo. The ice only has the home jersey's colors |
| `photos/SEA-25.jpg` | The photo of Seattle's number 25. A plain light background becomes a gray one |
| `logos/PWHL.png` | The league's logo, for the title screen's badge |
| `title.png` | Another [title painting](#the-title-screen) than the app's |

`.png` and `.jpg` both work. To touch one up, save it at exactly 48 x 48 and it's used dot for dot. Without a logo, a team has a puck with its letters, and without a photo, a player has the cartridge's blank one. Photos go by jersey number, so rename them if a player changes teams or numbers.

## The playoffs

They follow the [PWHL's format for 2026-27](https://www.thepwhl.com/en/news/2026/october/02/pwhl-announces-2026-27-regular-season-schedule): the top four of each conference, a best-of-three first round where first place picks third or fourth, then best-of-five conference finals and Walter Cup Finals. The team that finished higher is at home for games 1 and 3 of a best of three, and for 1, 2 and 5 of a best of five.

- **New Playoffs/Series** is that. **New Playoffs** is one game a round. **Continue Playoffs** picks up where you left off.
- There's no season to play first, so who finished where is drawn, out of 32 draws made from the team ratings. Your team is always in.
- They need two conferences of at least four teams each in `teams.csv`. Without that, the play modes for them are skipped.

How it's done: the cartridge's playoffs have 16 teams in four rounds, so these start in its second. See `put_playoffs()` in `game/nhl94_league.c`.

## A ROM for handhelds and other emulators

**Save PWHL ROM**, under ROM Files in the launcher, makes `PWHL 94.bin`. It's an ordinary 2 MB Genesis ROM, so it runs on things these apps don't, such as a Miyoo Mini Plus or a TrimUI Brick.

- **Linux:** it's put in `NHL94-files`. **Android:** you choose where.
- It's made from your NHL '94 ROM, with the logos and photos you have at that moment. If they're still on their way, it waits for them. Choose it a second time to save without waiting.
- When the rosters change, update the app and save it again.
- It doesn't have what the apps draw: widescreen, smoother animation, and hair in different colors. All of it is the stick's color.
- It holds the whole game and the league's pictures, so keep it to yourself. Others can make their own from their cartridge.

It was tried in PicoDrive and Genesis Plus GX.

## The title screen

The lettering says PWHL HOCKEY, with the 94 in the corner. The H, L and HOCKEY are cut from your cartridge, and the P and W are drawn to match. A plain PWHL badge replaces the NHL's shield, unless you add the league's logo as `logos/PWHL.png`. The painting is `pwhl/title.png`, made from the project owner's photo and built into the app. To use another, put a `title.png` in your roster folder:

- 225 high and 256 to 1024 wide, in steps of 16. The middle 256 are the game's own screen, and the rest shows in widescreen. 560 is enough for any phone.
- The bottom row isn't shown. Its first 48 dots are the colors: three lines of 16, the first of each unused. Each 8 x 8 tile can only use one line.
- The second line also colors the badge and the credits. Keep white as its 2nd color and black as its 14th.
- Leave room for the lettering, at rows 112 to 160, and the credits below it.

## Ponytails and cages

The skaters are the cartridge's drawings, with a ponytail and a silver cage painted on as the game starts. Goalies have the ponytail and keep their masks. Hair is blonde, brown or black, picked from the player's name so it's always the same. To choose it yourself, add a `hair` column to `players.csv` or `goalies.csv`.

The sideways camera view shows everyone as blonde, because the original game draws that one.

## Where the numbers come from

`roster_source.csv` is who's on each team, from the league's website. The rest is worked out from it:

1. `tools/pwhl_stats.py` fills in names, numbers and stats, and points out players who look to have changed teams. Move them in `roster_source.csv` by hand. Check the news first: in December 2026 the data was days behind on short contracts.
2. `tools/pwhl_ratings.py` turns the stats into `players.csv`, `goalies.csv` and `lines.csv`, **replacing** them, and fills in the team ratings in `teams.csv`.

This season counts for more than last season, and players with few games are pulled towards the average.

- Skating isn't in the stats, so agility and speed are guesses from scoring and ice time.
- The league doesn't publish weights, so those are guesses from height.
- Goalies without league games start a little below average.
- Jersey colors come from the teams' color codes and descriptions. Which stripe is where is a guess.

The stats are from the [SportsDataverse](https://github.com/sportsdataverse/fastRhockey-pwhl-data), under the [Creative Commons Attribution 4.0](https://creativecommons.org/licenses/by/4.0/) license. We added them up by season.

## Not done yet

- The cup on the bracket is still the cartridge's drawing of the Stanley Cup.
- In the playoffs the computer makes first place's choice of opponent, and takes the lower rated team.
- The scores from around the league are made up by the game.
- The credits still say "Based on NHLPA 93", because that's who made what.
- The [converted build](../README.md#the-converted-build) can't play it, because its addresses are fixed when it's built.

## How it works

`game/nhl94_league.c` writes new tables after the cartridge's 1 MB, in the memory the game sees, and points the game's code at them. The banners' lettering is cut from the cartridge's own. A few numbers in the code change too, such as how many teams there are. Each is explained in `fix_code()`. `game/nhl94_pwhl.c` is what both the game and the launcher call: one plays the result, and the other saves it as a file.

Where the tables are and what's in them comes from the NHL '94 community, above all abdulahmad's [NHL94Genesis](https://github.com/abdulahmad/NHL94Genesis) and [C port](https://github.com/abdulahmad/NHL94Genesis-C-Port). The code here is our own.

This is a fan project with no connection to the PWHL or its teams. Please don't add their logos or photos to this repo. `third_party/stb_image.h`, which reads the pictures, is by Sean Barrett and in the public domain.
