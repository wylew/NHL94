# NHL '94 (Genesis): skating and movement notes

ROM: 1,048,576 bytes, SHA-1 `7b1489ab501258133bf03e5f0892b77d04312580`, header `GM T-50656 -00`.

Read from the disassembly, then checked against about 50,000 logged player updates from the ROM running in an emulator. The model gave the exact velocity in about 89% of them. About half of the rest were frames sampled mid-update; the others include wall contact, body contact and speed bursts. Entries marked *(inferred)* are my reading of what a field means.

## Routines

| Address | What it does |
|---|---|
| `$10750` | Entry for steering and skating. Takes a direction in d0 (0-7 clockwise from up, 8 = glide, 9 = stop) |
| `$10B76`-`$10D74` | Skating push: acceleration, speed cap, energy drain |
| `$10D76` | Speed cap table: 16 longs, each the top speed squared |
| `$10DB6`-`$10E62` | Stopping: takes 150 per axis off the velocity on each call |
| `$10E64` | Direction table: 8 pairs of x, y words |
| `$ABFA`-`$ACBA` | Glide friction, position update, gravity and bounce |
| `$BB62`-`$BBB2` | Speed burst (C without the puck): one shove along the facing |
| `$1575A` / `$1577A` | Read / write a player's energy |
| `$1073A` | Set animation (d1 = animation) |
| `$11086` | Random number step: seed x `$BB40E62D` + 1, seed at `$D066` |

## Object fields (base register a3)

| Offset | Field |
|---|---|
| `+$00` | X position, 16.16 fixed point |
| `+$14` | Y position, 16.16 (along the rink's length) |
| `+$18` | Height, 16.16 |
| `+$28`, `+$2A`, `+$2C` | X, Y and vertical velocity (words) |
| `+$34` | Position; 0 = goalie (confirmed) |
| `+$52` | Object index; compared with `$B7AA`, the puck carrier *(inferred)* |
| `+$54` | Facing, 0-7, with a 16-bit fraction at `+$56` |
| `+$58` | Current animation |
| `+$62` bit 4 | Skating backwards *(inferred: it flips the push by 180 degrees)* |
| `+$66` | Roster slot, used to look up energy |
| `+$67` | Weight *(inferred: it reduces acceleration)* |
| `+$68` | Agility *(inferred: it adds acceleration)* |
| `+$69` | Speed *(inferred: it picks the top speed)* |

## The skating model

The game runs this about 60 times a second. `ticks` was 1 in 92% of logged updates and 2 in the rest. This covers skaters, not goalies, and leaves out wall contact and backward skating.

```
DIR = [(0,200), (141,141), (200,0), (141,-141),      # y is up the rink
       (0,-200), (-141,-141), (-200,0), (-141,141)]

# 1. Friction, then movement ($ABFA)
v -= (v >> 6) or 1            # each axis; >> 9 when +$62 bit 0 is set
pos += v * 17 * ticks         # 22 on PAL; 16.16 fixed point

# 2. Steering ($10794). turn = (dpad - facing) & 7
turn 0:      push along the facing
turn 1-3, 5-7:
             facing += or -= max(384, 768 - (|v|^2 >> 16)) * 16 / 65536
             then push along the NEW facing (not the D-pad direction)
turn 4:      moving forward: stop, 150 per axis per pass
             otherwise: rotate one step per pass
no input:    glide

# 3. Push ($10B76)
power = (64 - (weight >> 2) + agility + 2) >> 1
new   = v + ((DIR[facing] * power) >> 5) * ticks
cap   = 5500 + 275 * i,  i = (((speed + 2) >> 1) * energy) >> 12, at most 15
if |new|^2 <= cap^2: v = new  # otherwise the push is dropped

# Speed burst ($BB62), 26 frames, no steering or pushes during it
energy -= 204                 # full energy is 4096
v += DIR[facing] * (energy >> 7)
```

The two `+ 2` bonuses apply when `$C2FE` bit 1 or `$C2FC` bit 6 is set. One was set in every update I logged. An odd speed value uses a cap halfway (in squared terms) between two table entries.

## What this means for feel

- **The D-pad turns you; it doesn't push you.** A 45 degree turn takes about 5 frames from a standstill and 11 at speed, and you keep pushing along the way you face.
- **Top speed** runs from about 1.43 to 2.50 pixels per frame on NTSC.
- **A push over the cap is thrown away.** You coast until friction brings you under it.
- **Friction is applied once per pass and isn't scaled by `ticks`.**
- **Tiredness lowers top speed and burst strength, not acceleration.**
- **Typical ratings** in the logged game: weight 32-112 (steps of 8), agility and speed 13-30, most near 20.

## Corrections to the first version

The first version said pushes follow the D-pad, and left out turning, the pass rate, the burst and the rating bonus. It also had friction after the push.
