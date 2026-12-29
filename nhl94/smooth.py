"""Shows in-between drawings, timed by the game's own animation clock. The game never knows.

Three things get extra drawings:
  - each animation (a stride, a shot, a fall), between one original drawing and the next
  - turns, between one facing and the next
  - shots that jump: letting go early skips straight from the wind-up to the follow-through
"""
import functools
import struct

import numpy as np

from .rom import FLIP_X
from .scene import Scene, palette, s16
from .tween import between, holds_together

ANIMATIONS = 0x5B1C     # an object's +$58 is an offset from here: 8 facings, flags, then (drawing, ticks) pairs
STRIDES = {0x5D0, 0xA92}  # one-shot animations that the game restarts for as long as the player skates
LONGEST = 12            # spread a change over at most this many ticks, so held poses stay held
SHOTS = {0x718, 0x78A, 0x7FC, 0x92E}
TURN_TICKS = 4          # turns and jumps can't be seen coming, so the extra drawings follow them


class SmoothScene(Scene):
    def __init__(self, rom, steps=5, turns=True):
        super().__init__(rom)
        self.steps, self.turns = steps, turns
        self.tween = functools.lru_cache(20000)(self._tween)
        self.colors, self.last, self.tick = None, {}, 0

    def draw(self, ram, vram):
        if self.colors is None:
            self.colors = palette(ram)      # only used to judge which pixels look alike
        self.tick += 1
        return super().draw(ram, vram)

    def _tween(self, frame, attr, to_frame, to_attr, step, steps):
        """The in-between drawing, or the closest earlier one that is good enough. Step 0 is the original."""
        a, b = self.sprite(frame, attr), self.sprite(to_frame, to_attr)
        for k in range(step, 0, -1):
            new = between(a, b, k / steps, self.colors)
            if holds_together(new, a, b):
                return new
        return a

    def _word(self, a):
        return struct.unpack_from(">h", self.rom.data, a)[0]

    def next_drawing(self, ram, a, frame, attr):
        """(next drawing, how far along we are from 0 to 1), or None when the game hasn't settled on one."""
        kind = s16(ram, a + 0x58)
        if not kind:
            return None
        entry = ANIMATIONS + kind
        facing = ram[a + 0x55] & 7
        if attr & FLIP_X:
            facing = -facing & 7
        first = entry + self._word(entry + facing * 2)
        here = first + s16(ram, a + 0x5A)
        now, ticks = self._word(here), self._word(here + 2)
        if (now & 0x7FF) != (frame & 0x7FF):
            return None
        if ticks < 0:
            if here == first or not (self._word(entry + 16) & 1 or kind in STRIDES):
                return None
            following = self._word(first)
        else:
            following = self._word(here + 4)
        ticks = abs(ticks)
        left = max(0, s16(ram, a + 0x5C)) + 1
        return following, max(0.0, 1 - left / min(ticks + 1, LONGEST))

    def player_image(self, ram, a, frame, attr):
        coming = self.next_drawing(ram, a, frame, attr)
        facing, kind = ram[a + 0x55] & 7, s16(ram, a + 0x58)
        old = self.last.get(a)
        turned = old and old["facing"] != facing and old["kind"] == kind and (facing - old["facing"]) & 7 in (1, 7)
        jumped = old and old["facing"] == facing and (kind in SHOTS or old["kind"] in SHOTS) \
            and frame & 0x7FF != (old["expected"] or 0) & 0x7FF
        if self.turns and (turned or jumped) and old["tick"] >= self.tick - 2 and frame != old["frame"]:
            turn = {"from": (old["frame"], old["attr"]), "at": self.tick}
        else:
            turn = old["turn"] if old else None
            if turn and (self.tick - turn["at"] >= TURN_TICKS or old["frame"] != frame):
                turn = None
        self.last[a] = {"facing": facing, "kind": kind, "frame": frame, "attr": attr, "tick": self.tick, "turn": turn,
                        "expected": coming[0] if coming else None}
        if turn:
            step = 1 + (self.tick - turn["at"]) * 2 // TURN_TICKS      # two drawings, two ticks each
            image = self.tween(*turn["from"], frame, attr, step, 3)
            if image is not self.sprite(*turn["from"]):     # never hold back a turn: show the new facing instead
                return image
        if coming:
            step = int(coming[1] * self.steps)
            if step and coming[0] > 0:
                return self.tween(frame, attr, coming[0], attr, step, self.steps)
        return self.sprite(frame, attr)
