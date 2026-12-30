#!/usr/bin/env bash
# Downloads the engine into engine/, at the version we use, and puts our changes in place.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ENGINE_COMMIT=48e0f90da62c8fb6485d29a4825247869be63bd4
CORE_COMMIT=88963f28d04904525a378f75dc1cd2ebb3add773
ENGINE="$HERE/engine"
if [ ! -f "$ENGINE/.ready" ]; then
  [ -d "$ENGINE/.git" ] || git clone https://github.com/mstan/segagenesisrecomp "$ENGINE"
  git -C "$ENGINE" checkout -qf "$ENGINE_COMMIT"
  git -C "$ENGINE" submodule update --init --force --depth 50 \
      external/m68k-recomp-core external/z80-recomp-core external/rbengine external/recomp-net
  git -C "$ENGINE/external/m68k-recomp-core" checkout -qf "$CORE_COMMIT"
  touch "$ENGINE/.ready"
fi
# Put our changes to the engine in place, but only when they differ, so repeat builds stay quick.
sum="$(cat "$HERE/runner-nhl94.patch" "$HERE/m68k-core-nhl94.patch" | cksum)"
if [ "$(cat "$ENGINE/.patched" 2>/dev/null)" != "$sum" ]; then
  git -C "$ENGINE" checkout -q -- runner
  git -C "$ENGINE" apply "$HERE/runner-nhl94.patch"
  git -C "$ENGINE/external/m68k-recomp-core" checkout -q -- .
  git -C "$ENGINE/external/m68k-recomp-core" apply "$HERE/m68k-core-nhl94.patch"
  echo "$sum" > "$ENGINE/.patched"
fi
