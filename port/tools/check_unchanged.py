"""Plays the same scripted match with the new drawing off and on, and checks the game's memory is identical.

  python3 tools/check_unchanged.py nhl94 [frames]      (after build_linux.sh; needs xvfb to run without a screen)"""
import os, random, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERSION = sys.argv[1] if len(sys.argv) > 1 else "nhl94"
FRAMES = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
SETTINGS = {
    "original": "Widescreen=0\nAnim in-between=0\n",
    "16:9, smooth": "Widescreen=1\nAnim in-between=2\n",
    "21:9, smooth": "Widescreen=3\nAnim in-between=2\n",
}


def script():
    rng = random.Random(3)
    lines = ["WAIT 150", "PRESS START 6"] * 16
    for _ in range(FRAMES // 45):
        lines += [f"PRESS {rng.choice(['LEFT', 'RIGHT', 'UP', 'DOWN'])} 40", "WAIT 30", f"PRESS {rng.choice('BC')} 8", "WAIT 20"]
    return "\n".join(lines) + "\n"


def play(settings):
    with tempfile.TemporaryDirectory() as d:
        with open(f"{d}/nhl94_dev.ini", "w") as f:
            f.write(settings)
        with open(f"{d}/keys", "w") as f:
            f.write(script())
        command = [f"{HERE}/build/{VERSION}/NHL94Recomp", f"{HERE}/data/{VERSION}/rom.bin", "--no-launcher", "--turbo", "--input-script", "keys",
                   "--max-frames", str(FRAMES + 1)]
        if shutil.which("xvfb-run"):
            command = ["xvfb-run", "-a"] + command
        at = range(100, FRAMES + 1, 100)
        env = dict(os.environ, SDL_AUDIODRIVER="dummy", NHL94_SNAP=",".join(map(str, at)), NHL94_SNAP_DIR=d)
        subprocess.run(command, cwd=d, env=env, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return [open(f"{d}/ram{f}.bin", "rb").read() for f in at]


runs = {name: play(settings) for name, settings in SETTINGS.items()}
original, failed = runs.pop("original"), False
for name, run in runs.items():
    different = sum(a != b for a, b in zip(original, run))
    failed |= different > 0
    print(f"{name}: {len(run) - different} of {len(run)} memory snapshots identical to the original")
sys.exit(failed)
