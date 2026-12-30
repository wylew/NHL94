#!/usr/bin/env bash
# Opens the finished AppImage, and plays a test ROM of our own with the player inside it. Needs xvfb-run and import.
set -euo pipefail
PORT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"; T="$(mktemp -d)"; cd "$T"
export SDL_AUDIODRIVER=dummy HOME="$T"
cp "$PORT/build/NHL94-x86_64.AppImage" .
xvfb-run -s "-screen 0 1280x720x24" bash -c './NHL94-x86_64.AppImage --appimage-extract-and-run & sleep 6; import -window root launcher.png; kill %1; wait || true'
[ -d NHL94-files ] || { echo "PROBLEM: no folder for the files"; exit 1; }
[ "$(identify -format %k launcher.png)" -gt 10 ] || { echo "PROBLEM: the launcher drew nothing"; exit 1; }
./NHL94-x86_64.AppImage --appimage-extract > /dev/null
python3 "$PORT/tools/test_rom.py" test.bin; mkdir -p game/shots
GENESIS_USER_DIR="$T/game" NHL94_SNAP=100,300 NHL94_SNAP_DIR="$T/game/shots" xvfb-run ./squashfs-root/usr/bin/nhl94 "$T/test.bin" --no-launcher --turbo --max-frames 301 > game.log 2>&1 || { tail -20 game.log; echo "PROBLEM: the player stopped"; exit 1; }
[ -s game/shots/frame300.png ] || { echo "PROBLEM: the player drew nothing"; exit 1; }
[ "$(identify -format %w game/shots/frame300.png)" -gt 320 ] || { echo "PROBLEM: widescreen isn't on at the first start"; exit 1; }
echo "The launcher and the player both work."
