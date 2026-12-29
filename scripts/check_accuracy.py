"""Compares our drawing with the emulator's own picture, pixel by pixel, above the score boxes."""
import argparse
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from nhl94.game import Game, scripted_input
from nhl94.rom import Rom
from nhl94.scene import CAMERA_X, CAMERA_Y, CENTER_X, CENTER_Y, EXTRA, Scene, palette, s16

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("rom")
    a = p.parse_args()
    game, scene, keys = Game(a.rom), Scene(Rom(a.rom)), scripted_input()
    game.start_match()
    recent, scores = collections.deque(maxlen=4), []
    for f in range(8401):
        game.step(next(keys))
        if f % 300 >= 296 or f % 300 == 0:
            recent.append((game.ram(), game.vram()))
        if f < 2700 or f % 300:
            continue
        real, best, colors = game.screen()[:180].astype(int), 0, palette(recent[-1][0])
        for players in (2, 3):              # the console shows players and camera one or two frames late
            picture = scene.draw(*recent[-players])
            for camera in (2, 3):
                ram = recent[-camera][0]
                x, y = EXTRA + CENTER_X + s16(ram, CAMERA_X) - 128, CENTER_Y - s16(ram, CAMERA_Y) - 112
                ours = colors[picture[max(0, y):, x:x + 256][:180]].astype(int)
                best = max(best, 100 * (abs(ours - real[:len(ours)]).sum(2) < 24).mean())
        scores.append(best)
        print(f"frame {f}: {best:.2f}% identical")
    print(f"median {sorted(scores)[len(scores) // 2]:.2f}%")
