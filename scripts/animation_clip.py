"""Original and smoothed animation side by side, following the puck: once at full speed, then at half speed. Needs ffmpeg."""
import argparse
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from nhl94.game import Game, scripted_input
from nhl94.rom import Rom
from nhl94.scene import CENTER_X, CENTER_Y, EXTRA, OBJECTS, Scene, palette, s16
from nhl94.smooth import SmoothScene
from scripts.widescreen_clip import encoder

PUCK = OBJECTS + 14 * 0x80


class Counter:
    """Counts how often players' drawings change, skaters in a stride only."""
    def __init__(self, scene):
        self.changes, self.ticks, self.last, inner = 0, 0, {}, scene.player_image

        def counted(ram, a, frame, attr):
            image = inner(ram, a, frame, attr)
            if s16(ram, a + 0x58) == 0x5D0:
                self.ticks += 1
                self.changes += a in self.last and self.last[a] is not image
            self.last[a] = image
            return image
        scene.player_image = counted

    def rate(self):
        return 60 * self.changes / max(1, self.ticks)


def title(text):
    im = Image.new("RGB", (960, 60), (12, 16, 24))
    ImageDraw.Draw(im).text((24, 14), text, fill="white", font=ImageFont.load_default(28))
    return np.array(im)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("rom")
    p.add_argument("--start", type=int, default=6000)
    p.add_argument("--frames", type=int, default=600)
    p.add_argument("--out", default="out/animation.mp4")
    a = p.parse_args()
    os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)
    rom, game, keys = Rom(a.rom), Game(a.rom), scripted_input()
    scenes = Scene(rom), SmoothScene(rom)
    counts = [Counter(s) for s in scenes]
    game.start_match()
    video, kept, cx, cy = encoder(a.out), [], None, None
    for f in range(a.start + a.frames):
        game.step(next(keys))
        if f < a.start:
            continue
        ram, vram = game.ram(), game.vram()
        x, y = EXTRA + CENTER_X + s16(ram, PUCK), CENTER_Y - s16(ram, PUCK + 0x14)
        cx, cy = (x, y) if cx is None else (cx + (x - cx) * 0.06, cy + (y - cy) * 0.06)
        left = int(np.clip(round(cx) - 80, 0, 384 + 2 * EXTRA - 160))
        top = int(np.clip(round(cy) - 85, 0, 510))
        both = [palette(ram)[s.draw(ram, vram)[top:top + 170, left:left + 160]] for s in scenes]
        kept.append(both)
    for slow in (1, 2):
        speed = "" if slow == 1 else ", half speed"
        heads = np.hstack([title("Original" + speed), title("In-between drawings added" + speed)])
        for both in kept:
            body = np.hstack([im.repeat(6, 0).repeat(6, 1) for im in both])
            body[:, 958:962] = 12
            for _ in range(slow):
                video.stdin.write(np.vstack([heads, body]).tobytes())
    video.stdin.close()
    video.wait()
    print("saved", a.out)
    print("drawings per second while skating: original %.1f, smoothed %.1f" % tuple(c.rate() for c in counts))
