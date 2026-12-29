"""Runs the original game in an emulator and exposes its memory. The game itself is never modified."""
import os
import random
import shutil
import tempfile

import numpy as np

BUTTONS = ["B", "A", "MODE", "START", "UP", "DOWN", "LEFT", "RIGHT", "C", "Y", "X", "Z"]
VRAM_IN_STATE = 74789       # offset of video memory in this core's save states (GENPLUS-GX 1.7.5)


def swap(raw):
    b = bytearray(raw)
    b[0::2], b[1::2] = b[1::2], b[0::2]
    return bytes(b)


class Game:
    def __init__(self, rom_path):
        from stable_retro import RetroEmulator
        from stable_retro.data import GameData
        self._dir = tempfile.TemporaryDirectory()
        path = os.path.join(self._dir.name, "game.md")      # the core picks the console from the extension
        shutil.copy(rom_path, path)
        self.emulator, self.memory = RetroEmulator(path), GameData()
        self.emulator.configure_data(self.memory)
        self.step()

    def step(self, keys=(), frames=1):
        mask = np.array([b in keys for b in BUTTONS], np.uint8)
        for _ in range(frames):
            self.emulator.set_button_mask(mask, 0)
            self.emulator.step()

    def ram(self):
        self.memory.update_ram()
        return swap(self.memory.memory.blocks[0xFF0000])

    def vram(self):
        return swap(self.emulator.get_state()[VRAM_IN_STATE:VRAM_IN_STATE + 65536])

    def screen(self):
        return self.emulator.get_screen()[:, :256]

    def start_match(self):
        for _ in range(13):
            self.step((), 50)
            self.step(("START",), 6)
        self.step((), 200)


def scripted_input(seed=3):
    """Endless repeatable button presses, so a clip can be made again exactly."""
    rng, hold, keys = random.Random(seed), 0, []
    ways = [[], ["UP"], ["DOWN"], ["LEFT"], ["RIGHT"], ["UP", "LEFT"], ["UP", "RIGHT"], ["DOWN", "LEFT"], ["DOWN", "RIGHT"]]
    while True:
        if hold <= 0:
            hold, keys = rng.randint(15, 110), rng.choice(ways)
            if rng.random() < 0.25:
                keys = keys + [rng.choice(["C", "B"])]
        hold -= 1
        yield tuple(k for k in keys if k not in ("C", "B") or hold % 20 > 14)
