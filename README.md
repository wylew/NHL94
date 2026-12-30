# NHL '94

The original NHL Hockey '94 (Sega Genesis) on modern screens: widescreen, smoother animation, and controller support, on Linux and Android.

It's still the original game. Its rules, physics and AI run from **your own ROM**, and only the drawing is new. The app comes without any games in it.

## Get it

| | Download | Needs |
|---|---|---|
| **Linux** | [AppImage](https://github.com/wylew/NHL94/actions/workflows/appimage.yml?query=branch%3Amain) | A 64-bit PC |
| **Android** | [APK](https://github.com/wylew/NHL94/actions/workflows/android.yml?query=branch%3Amain) | A 64-bit ARM phone or handheld, Android 7 or later |

Sign in to GitHub, open the newest run with a green check, and the download is at the bottom under Artifacts. Unzip it first.

- **Linux:** put the AppImage in a folder of its own, allow it to run (in its Properties, or `chmod +x`), and open it. Your ROMs, saves and settings go in `NHL94-files` next to it.
- **Android:** open the `.apk` on your device. See [updating](port/README.md#android) before you build up saves.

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
| `docs/` | Notes on the game: [animation](docs/animation.md), [skating and momentum](docs/skating.md), [memory and formats](docs/widescreen.md) |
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

A fan project, with no connection to the NHL, EA or Sega. The apps run on [segagenesisrecomp](https://github.com/mstan/segagenesisrecomp) by Matthew Stanley, which is for **noncommercial use only**. See its [license](port/ENGINE-LICENSE.md) and [permissions](port/ENGINE-PERMISSIONS.md). The NHL 2026 edition is the work of its own authors in the NHL '94 community, and isn't included.
