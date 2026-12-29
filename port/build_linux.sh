#!/usr/bin/env bash
# One-command Linux build of NHL94Recomp from your own cartridge dump.
#   ./build_linux.sh /path/to/your/nhl94.bin
# Needs: git cmake ninja-build gcc g++ libsdl2-dev python3
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROM="${1:-$HERE/game/nhl94.bin}"
ENGINE_COMMIT=48e0f90da62c8fb6485d29a4825247869be63bd4
CORE_COMMIT=88963f28d04904525a378f75dc1cd2ebb3add773
ENGINE="$HERE/engine"

[ -f "$ROM" ] || { echo "ROM not found: $ROM"; exit 1; }
crc=$(python3 -c "import zlib,sys;print('%08X'%zlib.crc32(open(sys.argv[1],'rb').read()))" "$ROM")
[ "$crc" = "9438F5DD" ] || { echo "Unexpected ROM CRC32 $crc (need the common USA/Europe release, 9438F5DD)"; exit 1; }
[ "$(realpath "$ROM")" = "$(realpath -m "$HERE/game/nhl94.bin")" ] || cp "$ROM" "$HERE/game/nhl94.bin"

if [ ! -d "$ENGINE/.git" ]; then
  git clone https://github.com/mstan/segagenesisrecomp "$ENGINE"
  git -C "$ENGINE" checkout -q "$ENGINE_COMMIT"
  git -C "$ENGINE" submodule update --init --depth 50 \
      external/m68k-recomp-core external/z80-recomp-core external/rbengine external/recomp-net
  git -C "$ENGINE/external/m68k-recomp-core" checkout -q "$CORE_COMMIT"
fi
# Re-sync the engine to the pinned commits + current patches on every build,
# so updating this folder also updates the engine changes.
git -C "$ENGINE" checkout -q -- runner
git -C "$ENGINE" apply "$HERE/runner-nhl94.patch"
git -C "$ENGINE/external/m68k-recomp-core" checkout -q -- .
git -C "$ENGINE/external/m68k-recomp-core" apply "$HERE/m68k-core-nhl94.patch"

cmake -S "$HERE" -B "$HERE/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DGENESIS_RECOMP_ROOT="$ENGINE" -DGEN_ENABLE_TRACE=ON
cmake --build "$HERE/build" --parallel
echo
echo "Built: $HERE/build/NHL94Recomp"
echo "Run:   $HERE/build/NHL94Recomp $HERE/game/nhl94.bin --no-launcher"
