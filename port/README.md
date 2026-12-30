# NHL '94: the apps

NHL Hockey '94 (Sega Genesis) with widescreen and smoother animation, for Linux and Android.

The game's rules, physics and AI are the original code, from **your own ROM**. Only the drawing is new, and it never writes to the game's memory: `tools/check_unchanged.py` plays the same match with it off and on and compares.

No ROM, and nothing made from one, is in this repo.

## Linux: the AppImage

One file for any 64-bit PC, with nothing to install or build. It has no game code in it, and runs your ROM directly on the engine's 68000 interpreter.

- **Get it** from the [front page](../README.md#get-it).
- Your ROMs, saves and settings go in `NHL94-files`, a folder next to it. Keep the two together, and replace only the AppImage to update.
- **Coming from the converted build:** copy `port/data` into `NHL94-files` to bring your ROMs, saves and settings. Quick saves made with LB there don't carry over.
- **Building it yourself:** `appimage/build_appimage.sh`.

## Android

The same thing for phones and handhelds: the launcher, the drawing and the settings are shared. It asks for your ROM on the device and checks it. It needs a 64-bit ARM phone or handheld with Android 7 or later.

- **Get it** from the [front page](../README.md#get-it), unzip it, and open the `.apk` on your device.
- **Controls:** buttons on the screen, or any controller. The buttons hide when you use a controller, and come back when you touch the screen. The phone's Back button opens and closes the settings menu.
- **Updating:** builds are signed with a throwaway key, so Android makes you uninstall the old one first, which deletes your saves. To avoid that, make a key once and add it to the repository's secrets, as `NHL94_KEYSTORE_BASE64` and `NHL94_KEYSTORE_PASSWORD`:

  ```
  keytool -genkeypair -keystore own.keystore -alias nhl94 -keyalg RSA -keysize 3072 -validity 10000 -dname CN=NHL94
  base64 -w0 own.keystore
  ```

  Keep `own.keystore` and its password somewhere safe, and never commit them.
- **Building it yourself:** with the Android SDK and Gradle installed, `./prepare_engine.sh && android/get_sdl.sh && cd android && gradle assembleRelease`.
- `player/` is what runs a ROM directly. It also builds on Linux: `./prepare_engine.sh && cmake -S player -B build/player && cmake --build build/player`.
- `android/try_it.sh` walks through the app in an emulator, using a test ROM of our own from `tools/test_rom.py`.

## Supported ROMs

| ROM | Size | CRC32 |
|---|---|---|
| NHL Hockey '94, USA and Europe | 1 MB | `9438F5DD` |
| NHL 2026 - 94 Edition v5.1W, a community hack with current teams and rosters | 3 MB | `A9A06B92` |

To add another to the apps, add its size and CRC32 to `GAMES` in `launcher/launcher.c`, then test it: a hack that moves the game's code may need more work. The converted build needs [more](#how-the-conversion-finds-code).

## Controls

| | Controller | Keyboard |
|---|---|---|
| Skate | D-pad | Arrow keys |
| A, B, C | B, A, X | Z, X, C |
| Start | Start | Enter |
| **Settings menu** (freezes the game) | Select (View, Share, -) | `` ` `` (above Tab) |
| Save and go back | LB, RB | Shift+F1, F1 |
| Rewind, save list | Select+R3, Select+RB | F8, F7 |

Quick saves (LB) keep working after you close the game, except in the [converted build](#the-converted-build). The game's own saves always do.

The launcher works with a controller too, and shows which button does what along the bottom. If it shows the wrong brand's buttons, start it from a terminal with `NHL94_BUTTONS=xbox`, `playstation` or `nintendo` in front.

In the settings menu, the D-pad or left stick moves, A changes and B goes back. **Quit to launcher** is at the bottom of it, and asks you to press twice. F11 is fullscreen, holding Tab speeds the game up, and Esc quits.

## Settings

The same settings are in the launcher and in the game's own menu. They are saved per game, in `data/<game>/nhl94_dev.ini` inside `NHL94-files`.

| In the launcher | In the game | Starts as | |
|---|---|---|---|
| Widescreen | Widescreen | 16:9 | Off, 16:9, full rink, 21:9 |
| Animation | Anim in-between | Drawn | New drawings between the originals. Dither needs a high refresh rate |
| High refresh rate | Smooth motion | Off | In-between frames for 120 Hz and faster screens |
| Score at the edges | HUD at edges | On | Clock and score move to the corners |
| No flicker | Unlimited sprites | On | Lifts the console's limit on players in a row |
| Rink, Players | Rink style, Player sprites | Original | Optional HD art, made for the original game |
| Bench floors | Box floors | Gray | Original shows the ice color there, as the cartridge does |

## How the drawing works

- `game/nhl94_video.c` draws each line of a rink scene from the console's video memory, wider than the original.
- `game/nhl94_actors.c` copies the game's memory at the moment the game builds its sprite list, then works out which hardware sprites each player should have made. If they are all on screen, that player can be redrawn in place with a smoother picture. Players the game left out for being too far to the side are drawn from the ROM's art. Anything that doesn't match exactly is left alone.
- `game/nhl94_screens.c` widens everything else: title, setup, matchups, scoreboard, stats. The game has no hidden art there, so each screen is continued from its own background, which is recognized by its map in the ROM. Photos in ROM hacks are mirrored and fade out.
- `game/nhl94_tween.c` makes the in-between drawings while you play. It is a C version of `../nhl94/tween.py` and `stick.py`; see `../docs/animation.md`.

Addresses that ROM hacks move are read out of the game's own instructions.

## The converted build

The other way to run it on Linux: a launcher converts the code in your ROM into a program for your computer. It uses a little less processor time than the AppImage, but takes two minutes to build, needs build tools, and its quick saves only last until you close the game. The finished programs contain converted game code, so don't share them.

Open **`NHL94-Launcher.sh`**, by double-clicking it or from a terminal. Pick your ROM, wait about two minutes the first time, and play.

The build tools it needs, if they're missing:

- **Bazzite, Silverblue and similar**: nothing to do. It moves itself into a distrobox called `nhl94`, and offers to make one if you don't have it.
- **Fedora**: `sudo dnf install git cmake ninja-build gcc gcc-c++ SDL2-devel python3`
- **Ubuntu, Debian**: `sudo apt install git cmake ninja-build gcc g++ libsdl2-dev python3`

Everything stays in this folder. `data/` holds your ROMs, saves, settings and the finished games. `build/` and `engine/` can be deleted; they are made again when needed.

## How the conversion finds code

The converter follows the game's code from its start, and needs help with functions that are only reached through data. The `.discovery.toml` files in `versions/<rom>/` list those. They are generated from the ROM by `inline_args.py`, `pointer_tables.py` and `indirect_targets.py` in `tools/`. If the log ever says `interior-label miss`, a function is missing from these lists.

To add a ROM to the converted build: add it to `roms.py` and to `launcher/launcher.c`, make a folder in `versions/` with a `game.toml` and the three generated lists, and if the ROM is bigger than 1 MB, list where its code is in `code_ranges.txt`. Otherwise the converter tries to read its artwork as code.

## Known limits

- A new movement shows its original drawings for the first few hundredths of a second, until the in-betweens are made.
- Screens we don't recognize keep black sides. Playoff and season screens, shootouts and the trophy scene haven't been checked.
- Not tested yet: a full game, season and playoff modes, more than one player.
- Set `NHL94_RENDER_TEST=1` with widescreen off to compare the drawing with the console's own picture.

## Credits and license

The engine is [segagenesisrecomp](https://github.com/mstan/segagenesisrecomp) by Matthew Stanley, downloaded by the build script at a fixed version. It is under the PolyForm Noncommercial License, so this port is for **noncommercial use only**. See `ENGINE-LICENSE.md` and `ENGINE-PERMISSIONS.md`. The two `.patch` files are changes to that engine and fall under the same terms:

- `m68k-core-nhl94.patch` teaches the converter about this game's wait loops, inline arguments and stack handling.
- `runner-nhl94.patch` lets the sound chip answer in time, and adds hooks for the high-resolution picture and for freezing the game.

The NHL 2026 edition is the work of its own authors in the NHL '94 community. It isn't included here.

## One thumb (an experiment, branch `one-thumb`)

In the Android app, Settings > Touch controls > One thumb turns the phone upright, with the picture at the top and room for a thumb under it.
It's meant for phones with a touch-sensitive keyboard, where the thumb never covers the screen, but works on any phone.

| | On glass, or touching the keys | Pressing keys |
|---|---|---|
| Skate | Slide. The center follows the thumb | |
| Pass, switch player (B) | Tap | Space |
| Shoot, burst, check (C) | Flick and lift. It aims, and a faster flick winds up longer | Any letter, held as long as you like |
| Menus | Slide to move, tap to choose | Any letter or Enter chooses |

Two thumbs has the left one skate, and gives the right one two large buttons.
`Thumb.java` turns movements into buttons and has no Android in it: `tools/thumb/ThumbTest.java` tests it, and can write a gesture as an input script to try on a real match.
How a keyboard reports touches differs between makers. Settings > Keyboard check shows what a phone sends, and can share it as text.
