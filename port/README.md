# NHL '94, playable

NHL Hockey '94 (Sega Genesis) as a native Linux program: widescreen, smoother animation, and the original game underneath.

The build script converts the code in **your own ROM** into a program on your computer. The game's rules, physics and AI are the original code. Only the drawing is new, and it never writes to the game's memory: `tools/check_unchanged.py` plays the same match with it off and on and compares.

No ROM, and nothing made from one, is in this repo. The finished program contains converted game code, so don't share your build. Others can make their own.

## Build and play

```
sudo apt install git cmake ninja-build gcc g++ libsdl2-dev python3
./build_linux.sh /path/to/your/nhl94.bin
./build/NHL94Recomp game/nhl94.bin --no-launcher
```

The ROM must be the common USA/Europe release: CRC32 `9438F5DD`, SHA-1 `7b1489ab501258133bf03e5f0892b77d04312580`.

SDL controllers work: D-pad, B = A, A = B, X = C, Start. LB/RB quick save and load. Esc quits the game.

## Settings

Press `` ` ``, or hold Back and press Y. The game freezes while the menu is open, and changes show right away. Esc goes back. Settings are saved in `nhl94_dev.ini`, in the folder you run from.

| Setting | Starts as | |
|---|---|---|
| Widescreen | 16:9 | Off, 16:9, full rink, 21:9 |
| HUD at edges | On | Clock and score move to the corners |
| Unlimited sprites | On | No flicker when many players line up |
| Anim in-between | Drawn | Drawn: new drawings between the originals. Dither: dissolves between poses, needs Smooth motion |
| Smooth motion | Off | In-between frames for 120 Hz and faster screens |
| Extra stands | Game crowd | The game's own crowd art, or the earlier styles |
| Box floors (Assets) | Gray | Benches and penalty boxes. Original shows the ice color there, as the cartridge does |
| Rink style, player sprites, rink theme, center logo | Original | Optional art changes, under Assets |

## How the drawing works

- `game/nhl94_video.c` draws each line of a rink scene from the console's video memory, wider than the original.
- `game/nhl94_actors.c` copies the game's memory at the moment the game builds its sprite list, then works out which hardware sprites each player should have made. If they are all on screen, that player can be redrawn in place with a smoother picture. Players the game left out for being too far to the side are drawn from the ROM's art. Anything that doesn't match exactly is left alone.
- `game/nhl94_screens.c` widens everything else: title, setup, matchups, scoreboard, stats. The game has no hidden art there, so each screen is continued from its own background, which is recognized by its map in the ROM.
- `game/nhl94_tween.c` makes the in-between drawings while you play. It is a C version of `../nhl94/tween.py` and `stick.py`; see `../docs/animation.md`.

## How the conversion finds code

The converter follows the game's code from its start, and needs help with functions that are only reached through data. The `.discovery.toml` files in `game/` list those. They are generated from the ROM by `inline_args.py`, `pointer_tables.py` and `indirect_targets.py` in `tools/`. If the log ever says `interior-label miss`, a function is missing from these lists.

## Known limits

- A new movement shows its original drawings for the first few hundredths of a second, until the in-betweens are made.
- Screens we don't recognize keep black sides. Playoff and season screens, shootouts and the trophy scene haven't been checked.
- Not tested yet: a full game, shootouts, season and playoff modes, battery saves, more than one player.
- Set `NHL94_RENDER_TEST=1` with widescreen off to compare the drawing with the console's own picture.

## Credits and licence

The engine is [segagenesisrecomp](https://github.com/mstan/segagenesisrecomp) by Matthew Stanley, downloaded by the build script at a fixed version. It is under the PolyForm Noncommercial License, so this port is for **noncommercial use only**. See `ENGINE-LICENSE.md` and `ENGINE-PERMISSIONS.md`. The two `.patch` files are changes to that engine and fall under the same terms:

- `m68k-core-nhl94.patch` teaches the converter about this game's wait loops, inline arguments and stack handling.
- `runner-nhl94.patch` lets the sound chip answer in time, and adds hooks for the high-resolution picture and for freezing the game.
