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
# With the ROM there, the PWHL's logos and photos come by themselves. Here they're from a stand-in.
python3 "$PORT/tools/pictures_stand_in.py" 8126 http://localhost:8126 & stand_in=$!
sleep 4; mkdir -p NHL94-files/data/nhl94; cp test.bin NHL94-files/data/nhl94/rom.bin; R=NHL94-files/data/pwhl/roster
NHL94_PICTURES_FROM=http://localhost:8126 xvfb-run -s "-screen 0 1280x720x24" bash -c './NHL94-x86_64.AppImage --appimage-extract-and-run & for i in $(seq 120); do sleep 1; [ -f NHL94-files/data/pwhl/roster/pictures.done ] && break; done; kill %1; wait || true'
kill $stand_in
expected=$(awk -F, 'NR > 1 && $1 % 5 {n++} END {print n}' "$PORT/leagues/pwhl/roster_source.csv")
[ "$(ls $R/photos | wc -l)" = "$expected" ] && [ "$(ls $R/logos | wc -l)" = 13 ] || { echo "PROBLEM: $(ls $R/photos | wc -l) photos and $(ls $R/logos | wc -l) logos came, not $expected and 13"; exit 1; }
GENESIS_USER_DIR="$T/game" NHL94_SNAP=100,300 NHL94_SNAP_DIR="$T/game/shots" xvfb-run ./squashfs-root/usr/bin/nhl94 "$T/test.bin" --no-launcher --turbo --max-frames 301 > game.log 2>&1 || { tail -20 game.log; echo "PROBLEM: the player stopped"; exit 1; }
[ -s game/shots/frame300.png ] || { echo "PROBLEM: the player drew nothing"; exit 1; }
[ "$(identify -format %w game/shots/frame300.png)" -gt 320 ] || { echo "PROBLEM: widescreen isn't on at the first start"; exit 1; }
echo "The launcher and the player both work."
