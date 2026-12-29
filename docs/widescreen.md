# NHL '94 (Genesis): widescreen notes

ROM SHA-1 `7b1489ab501258133bf03e5f0892b77d04312580`. RAM addresses are the low 16 bits (`$B04A` = `$FFB04A`).

## Why sprites disappear

`$16920` turns world positions into screen positions and drops anything more than `$90` (144) pixels from the camera on either axis.

| Address | Instruction | Test |
|---|---|---|
| `$1693E` | `cmp.w #$90,d0` / `bgt` | too far right |
| `$16946` | `cmp.w #$ff70,d0` / `blt` | too far left |
| `$16958` | `cmp.w #$90,d1` / `bgt` | too far up |
| `$16960` | `cmp.w #$ff70,d1` / `blt` | too far down |

Loosening these isn't enough by itself: sprites still go through the Genesis sprite list and its limits. Drawing them yourself avoids that. The game keeps moving and animating players that are off its screen.

## Why the stands are missing

The rink and stands are one stored picture, 48 x 85 tiles (384 x 680 pixels). `$15F34` copies in only the rows near the camera, to a 32-row area of video memory. Draw the picture straight from the ROM instead.

- Header `$5605A`; tile count at `$56062`; tiles from `$56064`, 32 bytes each
- Map at `$599A4`: width word, height word, then one word per tile (bits 0-10 tile, 11 flip X, 12 flip Y, 13-14 palette)
- Ignore map rows 85-112; they aren't part of the rink
- World (0, 0) is picture pixel (192, 368); world y runs up
- Tiles 430-453 are the center ice logo, replaced per home team. Read them from video memory
- `$C2F4` bit 4 switches to a second rink at `$B5180` (not tested)

## Drawing players, puck and nets

16 objects of `$80` bytes from `$B04A`. Draw order is the 16 bytes at `$B88A` (value x 64 = offset); the first is on top.

| Offset | Meaning |
|---|---|
| `+$00`, `+$14`, `+$18` | x, y, height (skip if height is negative) |
| `+$04` | flip and palette bits. If bit 0 is set, any piece whose palette has bit 14 set also gets bit 13: that puts one team in its own jersey colors |
| `+$06` | frame: low 11 bits number, top bits flips |

- Screen position: x, and `-(y + height + height/2)`
- Frame table: `$5DE7A` + long at `$5DE7E`; one word offset per frame, and the next word marks the end
- Each piece is 8 bytes: dx, dy, tile, then flips/palette (high byte) and size (low byte)
- Player tiles: `$5DE84` + tile x 32
- Markers (star, number, arrow): 7 objects of `$1C` bytes from `$BDB4`, same frame table, but take tiles from video memory at `+$12` plus the bytes at `+$0A`, last piece first

Colors: 64 words at `$BD28`. Camera: x `$BD1C`, y `$BD18`.

## Picture sizes that scale cleanly to 1080p

| Size | Scale | Stands |
|---|---|---|
| 384 x 216 | 5x | All original art |
| 480 x 270 | 4x | 48 extra pixels of crowd per side |

## Accuracy

`scripts/check_accuracy.py` compares our drawing with the emulator's picture. Over 20 moments of play, the median was 99.0% of pixels identical above the score boxes, and two were 100%. The low ones (20-91%) are mostly moments with something we don't draw yet, such as the faceoff window or the pause fade.

Not drawn yet: animated crowd, faceoff window, penalty and goal overlays, the darkened pause picture, menus. The clock and score boxes are copied from the original picture.
