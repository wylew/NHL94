# Smoother animation

The skating stride is 4 drawings per direction, each held for about 10 ticks. That's about 6 pictures a second in a game that moves players 60 times a second. This branch adds drawings in between.

In a 10 second test, skating players went from 6.6 to 28.9 drawings a second.

## Rules

- **The game is never changed.** Speed, timing, control and hits are untouched. Only what we draw changes.
- **No new colors and no blending.** Pixels from the original drawings are moved, not mixed.
- **Every original drawing is still shown**, at the moment the game picks it. New ones only fill the wait for the next. Turns are the exception: up to 4 ticks of in-between are shown first.
- **When in doubt, show the original.** A new drawing that comes apart is thrown out.

## How it works

1. `smooth.py` reads the game's animation clock, so it knows the next drawing and when it's due.
2. `tween.py` finds where each pixel goes in the next drawing, pushing nearby pixels to move together.
3. It moves the whole player part of the way, starting from whichever original is closer.
4. It tidies specks, mends small gaps in the stick, and checks that the player is still in one piece.

## The animation table

An object's `+$58` is an offset from `$5B1C`. An entry has 8 words (offset to each facing's list), a flags word (bit 0: repeats), then pairs of words: drawing, ticks. Negative ticks mark the end of the list. `+$5A` is the byte position in the list, `+$5C` the ticks left and `+$54` the facing. If the object is flipped (`+$04` bit 11), the facing is mirrored.

## Known limits

- Fast stick moves (slap shots, goal celebrations) and some falls mostly fall back to the originals. The stick moves too far between drawings to follow. These need hand-drawn frames.
- Shadows don't move between drawings; they switch halfway.
- Players who are standing still or gliding hold one drawing, as in the original.
- Making a drawing takes about 0.06 seconds in Python. They're kept once made, but a playable version should prepare them ahead of time.

## See it

```
python scripts/animation_clip.py path/to/nhl94.bin                # side by side, full then half speed
python scripts/widescreen_clip.py path/to/nhl94.bin --smooth
```
