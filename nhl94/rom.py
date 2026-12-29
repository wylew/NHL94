"""Reads NHL '94 (Genesis) art straight from the ROM: tiles, player frames and the rink picture."""
import functools
import hashlib
import struct

import numpy as np

SHA1 = "7b1489ab501258133bf03e5f0892b77d04312580"
RINK = 0x5605A      # header; the tile count is at +8 and tiles start at +10
FRAMES = 0x5DE7A    # header; tiles start at +10
RINK_ROWS = 85      # map rows below this are not part of the rink
FLIP_X, FLIP_Y = 0x800, 0x1000


class Rom:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.data = f.read()
        found = hashlib.sha1(self.data).hexdigest()
        if found != SHA1:
            raise SystemExit(f"{path} is not the ROM these addresses are for.\nexpected SHA-1 {SHA1}\nfound          {found}")
        self.rink_map = RINK + self.u32(RINK + 4)
        self.rink_w = self.u16(self.rink_map)
        self.rink_tiles = self.u16(RINK + 8)
        self.frame_table = FRAMES + self.u32(FRAMES + 4)
        self.pieces = functools.lru_cache(None)(self._pieces)

    def u16(self, a):
        return struct.unpack_from(">H", self.data, a)[0]

    def u32(self, a):
        return struct.unpack_from(">I", self.data, a)[0]

    def tile(self, a):
        return decode_tile(self.data[a:a + 32])

    def _pieces(self, frame):
        """A frame's hardware sprites as (dx, dy, tile, flips and size)."""
        frame &= 0x7FF
        if not frame:
            return ()
        start, end = self.u16(self.frame_table + frame * 2), self.u16(self.frame_table + frame * 2 + 2)
        return tuple(struct.unpack_from(">hhHH", self.data, self.frame_table + a) for a in range(start, end, 8))

    def rink(self, vram=None):
        """The whole rink and stands, 384 x 680, as palette indexes. Pass video memory to get the team's center ice logo."""
        out = np.zeros((RINK_ROWS * 8, self.rink_w * 8), np.uint8)
        for y in range(RINK_ROWS):
            for x in range(self.rink_w):
                word = self.u16(self.rink_map + 4 + 2 * (y * self.rink_w + x))
                n = word & 0x7FF
                if vram is not None:
                    t = decode_tile(vram[n * 32:n * 32 + 32])
                else:
                    t = self.tile(RINK + 10 + n * 32)
                out[y * 8:y * 8 + 8, x * 8:x * 8 + 8] = flip(t, word) + ((word >> 13) & 3) * 16
        return out


def decode_tile(raw):
    b = np.frombuffer(raw, np.uint8)
    return np.stack([b >> 4, b & 15], 1).reshape(8, 8)


def flip(im, bits):
    if bits & FLIP_X:
        im = im[:, ::-1]
    if bits & FLIP_Y:
        im = im[::-1]
    return im
