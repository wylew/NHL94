"""Original and smoothed animation side by side. Needs ffmpeg.

By default it follows the puck, once at full speed and then at half speed. With --shots it finds the shots in a scripted
match and shows each one at half speed and then quarter speed.
"""
import argparse
import collections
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
SHOTS = {0x7FC, 0x92E}      # forehand and backhand
BEFORE, AFTER = 24, 50      # ticks shown around the start of a shot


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


def window(ram, vram, scenes, cx, cy, w=160, h=170):
    left = int(np.clip(round(cx) - w // 2, 0, 384 + 2 * EXTRA - w))
    top = int(np.clip(round(cy) - h // 2, 0, 680 - h))
    return [palette(ram)[s.draw(ram, vram)[top:top + h, left:left + w]] for s in scenes]


def on_ice(ram, a):
    return EXTRA + CENTER_X + s16(ram, a), CENTER_Y - s16(ram, a + 0x14)


def write(video, both, heads, repeat):
    body = np.hstack([im.repeat(6, 0).repeat(6, 1) for im in both])
    body[:, 958:962] = 12
    for _ in range(repeat):
        video.stdin.write(np.vstack([heads, body]).tobytes())


def heads(speed):
    return np.hstack([title("Original" + speed), title("In-between drawings added" + speed)])


def follow_puck(game, keys, scenes, video, start, frames):
    kept, cx, cy = [], None, None
    for f in range(start + frames):
        game.step(next(keys))
        if f < start:
            continue
        ram, vram = game.ram(), game.vram()
        x, y = on_ice(ram, PUCK)
        cx, cy = (x, y) if cx is None else (cx + (x - cx) * 0.06, cy + (y - cy) * 0.06)
        kept.append(window(ram, vram, scenes, cx, cy))
    for repeat, speed in ((1, ""), (2, ", half speed")):
        for both in kept:
            write(video, both, heads(speed), repeat)


def film_shots(game, keys, make_scenes, video, frames, most):
    recent, before, filming, shown = collections.deque(maxlen=BEFORE), {}, None, 0
    for f in range(frames):
        game.step(next(keys))
        ram = game.ram()
        now = ram, game.vram()
        recent.append(now)
        if filming:
            filming["frames"].append(now)
            if len(filming["frames"]) < BEFORE + AFTER:
                continue
            scenes, kept, cy, cx = make_scenes(), [], None, None
            for r, v in filming["frames"]:
                x, y = on_ice(r, filming["who"])
                cx, cy = (x, y) if cx is None else (cx + (x - cx) * 0.15, cy + (y - cy) * 0.15)
                kept.append(window(r, v, scenes, cx, cy - 18))
            for repeat, speed in ((2, ", half speed"), (4, ", quarter speed")):
                for both in kept:
                    write(video, both, heads(speed), repeat)
            shown, filming = shown + 1, None
            if shown == most:
                return shown
        for k in range(12):
            a = OBJECTS + k * 0x80
            kind = s16(ram, a + 0x58)
            if kind in SHOTS and before.get(a) != kind and len(recent) == BEFORE and f > 2400 and not filming:
                filming = {"who": a, "frames": list(recent)}
            before[a] = kind
    return shown


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("rom")
    p.add_argument("--start", type=int, default=6000)
    p.add_argument("--frames", type=int, default=600)
    p.add_argument("--shots", type=int, metavar="N", help="show the first N shots instead")
    p.add_argument("--out", default="out/animation.mp4")
    a = p.parse_args()
    os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)
    rom, game, keys = Rom(a.rom), Game(a.rom), scripted_input()
    game.start_match()
    video = encoder(a.out)
    if a.shots:
        print("shots found:", film_shots(game, keys, lambda: (Scene(rom), SmoothScene(rom)), video, 9000, a.shots))
    else:
        scenes = Scene(rom), SmoothScene(rom)
        counts = [Counter(s) for s in scenes]
        follow_puck(game, keys, scenes, video, a.start, a.frames)
        print("drawings per second while skating: original %.1f, smoothed %.1f" % tuple(c.rate() for c in counts))
    video.stdin.close()
    video.wait()
    print("saved", a.out)
