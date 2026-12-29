# NHL '94 widescreen

Draws the original NHL Hockey '94 (Sega Genesis) in 16:9 on modern screens.

The original game runs untouched in an emulator. Each frame, this code reads the game's memory and draws the match itself, using the art in your own ROM. That gives a full-width rink with stands on both sides, no players vanishing off screen, and sharp whole-number scaling to 1080p.

**You need your own ROM.** None is included, and neither is anything made from it. It must have SHA-1 `7b1489ab501258133bf03e5f0892b77d04312580`.

**To play it, see [`port/`](port/README.md)**: a native Linux build with the widescreen and smoother animation built in. The Python code below is the workshop where the drawing was worked out, and it records videos.

## Status

The Python tools are a proof of concept. They record scripted matches to video. The crowd animation, faceoff window, goal and penalty graphics and menus aren't drawn.

## Try it

Needs Python 3 and ffmpeg.

```
pip install -r requirements.txt
python scripts/widescreen_clip.py path/to/nhl94.bin               # 384 x 216, all original art
python scripts/widescreen_clip.py path/to/nhl94.bin --view far    # 480 x 270, more ice
python scripts/animation_clip.py path/to/nhl94.bin                # original and smoothed animation side by side
python scripts/check_accuracy.py path/to/nhl94.bin                # compare with the emulator's picture
```

Videos are saved in `out/`, which git ignores.

## What's here

| Path | What it does |
|---|---|
| `nhl94/rom.py` | Reads tiles, player frames and the rink from the ROM |
| `nhl94/scene.py` | Draws a match from the game's memory at any size |
| `nhl94/tween.py` | Makes in-between animation drawings from the original pixels |
| `nhl94/stick.py` | Swings the stick between drawings |
| `nhl94/smooth.py` | Shows them in time with the game's animation clock |
| `nhl94/game.py` | Runs the game and exposes its memory |
| `docs/widescreen.md` | Addresses and formats, for porting this elsewhere |
| `docs/animation.md` | How the smoother animation works, and its limits |
| `docs/skating.md` | How skating, momentum and speed bursts work |
| `docs/physics94.js` | The movement and shooting rules as runnable code |
