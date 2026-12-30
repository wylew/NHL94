#!/usr/bin/env bash
# Builds the game from your own ROM.   ./build_linux.sh /path/to/your/rom.bin
# Each supported ROM gets its own program, in build/<version>/, so you can keep several.
# Needs: git cmake ninja-build gcc g++ libsdl2-dev python3
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ENGINE="$HERE/engine"

# What a finished build was made from, to tell whether it needs doing again after an update.
source_sum() {
  cat "$HERE"/game/*.[ch] "$HERE"/versions/"$1"/* "$HERE"/CMakeLists.txt "$HERE"/*.patch "$HERE"/tools/code_only.py | cksum | tr ' ' '-'
}
if [ "${1:-}" = "--check" ]; then       # ./build_linux.sh --check nhl94: quietly says if that build is up to date
  [ -x "$HERE/data/$2/NHL94" ] && [ "$(cat "$HERE/data/$2/.built" 2>/dev/null)" = "$(source_sum "$2")" ]
  exit
fi

ROM="${1:-}"
[ -f "$ROM" ] || { echo "ROM not found: ${ROM:-(none given)}"; echo "Usage: ./build_linux.sh /path/to/your/rom.bin"; exit 1; }
missing=""
for tool in git cmake ninja gcc g++ python3; do command -v "$tool" >/dev/null || missing="$missing $tool"; done
command -v sdl2-config >/dev/null || missing="$missing SDL2-headers"
if [ -n "$missing" ]; then
  echo "Missing tools:$missing"
  echo "  Ubuntu, Debian:  sudo apt install git cmake ninja-build gcc g++ libsdl2-dev python3"
  echo "  Fedora:          sudo dnf install git cmake ninja-build gcc gcc-c++ SDL2-devel python3"
  echo "  Bazzite, Silverblue: do this inside a distrobox."
  exit 2
fi

VERSION="$(python3 -I "$HERE/roms.py" "$ROM")" || { echo "$VERSION"; exit 3; }
read -r VERSION CRC SIZE <<<"$VERSION"
OUT="$HERE/build/$VERSION"
DATA="$HERE/data/$VERSION"      # the finished game, its ROM, saves and settings
echo "[1/4] ROM recognised: $VERSION"
mkdir -p "$OUT/game" "$DATA"
cmp -s "$ROM" "$DATA/rom.bin" || cp "$ROM" "$DATA/rom.bin"
if [ "$VERSION" = nhl94 ]; then     # carry over from before the data folder existed
  [ -f "$HERE/build/nhl94.srm" ] && [ ! -f "$DATA/rom.srm" ] && cp "$HERE/build/nhl94.srm" "$DATA/rom.srm"
  [ -f "$HERE/nhl94_dev.ini" ] && [ ! -f "$DATA/nhl94_dev.ini" ] && cp "$HERE/nhl94_dev.ini" "$DATA/"
fi
# What the converter reads. The game itself always runs from the full ROM.
if [ -f "$HERE/versions/$VERSION/code_ranges.txt" ]; then
  python3 -I "$HERE/tools/code_only.py" "$ROM" "$HERE/versions/$VERSION/code_ranges.txt" "$OUT/game/nhl94.bin"
else
  cmp -s "$ROM" "$OUT/game/nhl94.bin" || cp "$ROM" "$OUT/game/nhl94.bin"
fi

echo "[2/4] Preparing the engine"
"$HERE/prepare_engine.sh"

echo "[3/4] Converting the game's code"
cmake -S "$HERE" -B "$OUT" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DGENESIS_RECOMP_ROOT="$ENGINE" -DGEN_ENABLE_TRACE=ON \
      -DNHL94_VERSION="$VERSION" -DNHL94_ROM_CRC32="0x${CRC}u" -DNHL94_ROM_SIZE="${SIZE}u"
echo "[4/4] Compiling"
cmake --build "$OUT" --parallel
cp "$OUT/NHL94Recomp" "$DATA/NHL94.new" && mv "$DATA/NHL94.new" "$DATA/NHL94"
source_sum "$VERSION" > "$DATA/.built"
echo
echo "Done. To play:  ./NHL94-Launcher.sh"
echo "Or directly:    cd '$DATA' && ./NHL94 rom.bin --no-launcher"
