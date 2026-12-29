"""Plays a scripted match and saves it as a 1080p60 widescreen video. Needs ffmpeg."""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from nhl94.game import Game, scripted_input
from nhl94.rom import Rom
from nhl94.scene import Scene, palette, score_boxes, view
from nhl94.smooth import SmoothScene

SIZES = {"wide": (384, 216, 5), "far": (480, 270, 4)}


def encoder(path):
    return subprocess.Popen(["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "1920x1080",
                             "-r", "60", "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-crf", "16",
                             "-pix_fmt", "yuv420p", "-movflags", "+faststart", path], stdin=subprocess.PIPE)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("rom")
    p.add_argument("--view", choices=SIZES, default="wide")
    p.add_argument("--start", type=int, default=6000, help="frames to play before recording")
    p.add_argument("--frames", type=int, default=900)
    p.add_argument("--smooth", action="store_true", help="add in-between animation drawings")
    p.add_argument("--out", default="out/widescreen.mp4")
    a = p.parse_args()
    os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)
    w, h, k = SIZES[a.view]
    game, scene, keys = Game(a.rom), (SmoothScene if a.smooth else Scene)(Rom(a.rom)), scripted_input()
    game.start_match()
    video = encoder(a.out)
    for f in range(a.start + a.frames):
        game.step(next(keys))
        if f < a.start:
            continue
        ram = game.ram()
        image = score_boxes(view(palette(ram)[scene.draw(ram, game.vram())], ram, w, h), game.screen())
        video.stdin.write(image.repeat(k, 0).repeat(k, 1).tobytes())
    video.stdin.close()
    video.wait()
    print("saved", a.out)
