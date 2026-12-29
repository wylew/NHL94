"""Draws a live match from the game's memory, at any size, with no off-screen limit."""
import functools
import struct

import numpy as np

from .rom import FLIP_X, FLIP_Y, FRAMES, decode_tile, flip

OBJECTS, OBJECT_SIZE = 0xB04A, 0x80
ORDER = 0xB88A                          # 16 bytes; value * 64 is an object's offset, the first is on top
MARKERS, MARKER_SIZE = 0xBDB4, 0x1C     # star, number and arrow
CAMERA_X, CAMERA_Y = 0xBD1C, 0xBD18
COLORS = 0xBD28
CENTER_X, CENTER_Y = 192, 368           # where world (0, 0) sits in the rink picture
LEVELS = np.array([0, 32, 68, 96, 136, 168, 200, 232], np.uint8)   # measured from the emulator
CELL, ORIGIN = 160, 80                  # canvas for one composed player, and the object's position in it
EXTRA = 144                             # crowd added on each side of the original picture


def s16(ram, a):
    return struct.unpack_from(">h", ram, a)[0]


def palette(ram):
    c = np.frombuffer(ram[COLORS:COLORS + 128], ">u2").astype(int)
    return LEVELS[np.stack([(c >> 1) & 7, (c >> 5) & 7, (c >> 9) & 7], 1)]


def widen(rink):
    """Adds repeated crowd art on both sides, for views wider than the original 384 pixels."""
    crowd = rink[496:640, 0:24]
    strips = []
    for k in range(EXTRA // 24):
        s = crowd[:, ::-1] if k % 2 == 0 else crowd
        strips.append(np.roll(np.tile(s, (6, 1)), k * 56 % 144, 0)[:rink.shape[0]])
    right = np.hstack(strips)
    return np.hstack([right[:, ::-1], rink, right])


def compose(pieces, bits, second_team, get_tile, canvas, x0, y0):
    """Draws a frame's pieces. `bits` are the object's flips and palette, already combined with the frame's.
    `second_team` moves the jersey colors to the other team's palette."""
    for q in range(len(pieces) - 1, -1, -1):
        dx, dy, tile, spec = pieces[q]
        cols, rows = ((spec >> 2) & 3) + 1, (spec & 3) + 1
        look = (spec ^ bits) & 0xF800
        if second_team and look & 0x4000:
            look |= 0x2000
        im = np.zeros((rows * 8, cols * 8), np.uint8)
        for i in range(cols):
            for j in range(rows):
                im[j * 8:j * 8 + 8, i * 8:i * 8 + 8] = get_tile(q, tile, i * rows + j)
        im = flip(im, look)
        x = x0 + (-dx - cols * 8 if bits & FLIP_X else dx)
        y = y0 + (-dy - rows * 8 if bits & FLIP_Y else dy)
        paste(canvas, im, x, y, ((look >> 13) & 3) * 16)


def paste(canvas, im, x, y, color_base=0):
    ya, xa = max(0, y), max(0, x)
    yb, xb = min(canvas.shape[0], y + im.shape[0]), min(canvas.shape[1], x + im.shape[1])
    if ya >= yb or xa >= xb:
        return
    s = im[ya - y:yb - y, xa - x:xb - x]
    d = canvas[ya:yb, xa:xb]
    d[s > 0] = s[s > 0] + color_base


class Scene:
    def __init__(self, rom):
        self.rom = rom
        self.sprite = functools.lru_cache(4096)(self._sprite)
        self.background = None

    def _sprite(self, frame, attr):
        rom = self.rom
        canvas = np.zeros((CELL, CELL), np.uint8)
        compose(rom.pieces(frame), attr ^ (frame & 0xF800), attr & 1,
                lambda q, tile, n: rom.tile(FRAMES + 10 + (tile + n) * 32), canvas, ORIGIN, ORIGIN)
        return canvas

    def player_image(self, ram, address, frame, attr):
        """Which picture to show for an object. Override this to change animation without touching the game."""
        return self.sprite(frame, attr)

    def draw(self, ram, vram):
        """The whole rink with everyone on it, as palette indexes."""
        if self.background is None:
            self.background = widen(self.rom.rink(vram))
        canvas = self.background.copy()
        for k in range(6, -1, -1):
            self._marker(canvas, ram, vram, MARKERS + k * MARKER_SIZE)
        for k in range(15, -1, -1):
            a = OBJECTS + ram[ORDER + k] * 64
            place = self._place(ram, a)
            if place:
                x, y, frame, attr = place
                paste(canvas, self.player_image(ram, a, frame, attr), x - ORIGIN, y - ORIGIN)
        return canvas

    @staticmethod
    def _place(ram, a):
        x, y, z, attr, frame = (s16(ram, a + k) for k in (0, 0x14, 0x18, 4, 6))
        if z < 0 or frame <= 0:
            return None
        return EXTRA + CENTER_X + x, CENTER_Y - y - z - (z >> 1), frame, attr & 0xFFFF

    def _marker(self, canvas, ram, vram, a):
        place = self._place(ram, a)
        if not place:
            return
        x, y, frame, attr = place
        pieces, base = self.rom.pieces(frame), s16(ram, a + 0x12)

        def from_vram(q, _tile, n):   # the game builds these tiles in video memory
            t = (base + ram[a + 0xA + len(pieces) - 1 - q] + n) & 0x7FF
            return decode_tile(vram[t * 32:t * 32 + 32])
        compose(pieces, attr ^ (frame & 0xF800), attr & 1, from_vram, canvas, x, y)


def view(picture, ram, width, height):
    """Cuts a width x height window: always the full rink side to side, following the game's camera up and down."""
    x = EXTRA + CENTER_X - width // 2
    y = int(np.clip(CENTER_Y - s16(ram, CAMERA_Y) - height // 2, 0, picture.shape[0] - height))
    return picture[y:y + height, x:x + width].copy()


def score_boxes(image, screen):
    """Copies the clock and score from the original screen."""
    h, w = image.shape[:2]
    for x0, x1, x in ((4, 69, 8), (188, 245, w - 65)):
        image[h - 41:h - 8, x:x + x1 - x0] = screen[188:221, x0:x1]
    return image
