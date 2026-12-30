#!/usr/bin/env bash
# Downloads SDL, which handles the screen, sound and controllers on Android.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
VERSION=2.30.9
SUM=24b574f71c87a763f50704bbb630cbe38298d544a1f890f099a4696b1d6beba4
[ -d SDL ] && exit 0
curl -fsSL -o sdl.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-$VERSION/SDL2-$VERSION.tar.gz"
echo "$SUM  sdl.tar.gz" | sha256sum -c -
tar xzf sdl.tar.gz --exclude=gradle-wrapper.jar && mv "SDL2-$VERSION" SDL && rm sdl.tar.gz
