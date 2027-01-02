# NHL '94

The original NHL Hockey '94 (Sega Genesis) on modern screens: widescreen, smoother animation, and controller support, on Linux and Android.

It's still the original game. Its rules, physics and AI run from **your own ROM**, and only the drawing is new. The app comes without any games in it.

![The opening faceoff, with both benches and the crowd in view](docs/screenshots/faceoff.png)

| | |
|---|---|
| ![Players around the net](docs/screenshots/attack.png) | ![A goal by Robitaille, assisted by Gretzky and Sandstrom](docs/screenshots/goal.png) |
| ![The scoreboard and the ice resurfacer before the game](docs/screenshots/scoreboard.png) | ![The game setup screen](docs/screenshots/setup.png) |

*NHL Hockey '94 running at 1920 x 1080 with Widescreen set to 16:9.*

## What's new

- **Widescreen:** 16:9, 21:9 or the full width of the rink. You see more ice, benches and crowd, and nothing is stretched. The menus and the scoreboard fill the screen too.
- **Smoother animation:** newly drawn in-between frames for the skaters. There's also an optional mode for 120 Hz and faster screens.
- **No flicker:** the console could only draw so many players side by side. That limit is gone.
- **The PWHL:** all twelve teams of 2026-27, with rosters, logos, photos and the Walter Cup playoffs, played from your NHL '94 ROM. It can also be [saved as a ROM](port/leagues/README.md#a-rom-for-handhelds-and-other-emulators) for handhelds.
- **Controllers:** everything works with one, including the launcher and the settings. Plug in a second to play together or head to head. Android has buttons on the screen as well.
- **The same game underneath:** nothing new ever writes to the game's memory, so it plays exactly as it did.

Widescreen, the new animation and the flicker fix can each be turned off in the settings, even in the middle of a match.

## Get it

| | Download | Needs |
|---|---|---|
| **Linux** | [AppImage](https://github.com/wylew/NHL94/releases/latest) | A 64-bit PC |
| **Android** | [APK](https://github.com/wylew/NHL94/releases/latest) | A 64-bit ARM phone or handheld, Android 7 or later |

Both are on the [latest release](https://github.com/wylew/NHL94/releases/latest), under Assets.

- **Linux:** put the AppImage in a folder of its own, allow it to run (in its Properties, or `chmod +x`), and open it. Your ROMs, saves and settings go in `NHL94-files` next to it.
- **Android:** open the `.apk` on your device, or add `https://github.com/wylew/NHL94` to Obtainium. See [updating](port/README.md#android) before you build up saves.

Then pick your ROM and play. These two work:

| ROM | Size | CRC32 |
|---|---|---|
| NHL Hockey '94, USA and Europe | 1 MB | `9438F5DD` |
| NHL 2026 - 94 Edition v5.1W, a community hack with current teams and rosters | 3 MB | `A9A06B92` |

[Controls, settings and everything else](port/README.md)

## What's here

| Path | What it is |
|---|---|
| [`port/`](port/README.md) | The apps, and how they work |
| `docs/` | The screenshots, and notes on the game: [animation](docs/animation.md), [skating and momentum](docs/skating.md), [memory and formats](docs/widescreen.md) |
| `nhl94/`, `scripts/` | The Python workshop where the drawing was worked out. It records scripted matches to video |

To use the workshop, with Python 3, ffmpeg and the original '94 ROM:

```
pip install -r requirements.txt
python scripts/widescreen_clip.py path/to/nhl94.bin               # 384 x 216, all original art
python scripts/widescreen_clip.py path/to/nhl94.bin --view far    # 480 x 270, more ice
python scripts/animation_clip.py path/to/nhl94.bin                # original and smoothed animation side by side
python scripts/check_accuracy.py path/to/nhl94.bin                # compare with the emulator's picture
```

Videos are saved in `out/`, which git ignores.

## Credits and license

A fan project, with no connection to the NHL, EA or Sega. The game shown in the screenshots, its art and the team logos belong to their owners. The apps run on [segagenesisrecomp](https://github.com/mstan/segagenesisrecomp) by Matthew Stanley, which is for **noncommercial use only**. See its [license](port/ENGINE-LICENSE.md) and [permissions](port/ENGINE-PERMISSIONS.md). The NHL 2026 edition is the work of its own authors in the NHL '94 community, and isn't included.
