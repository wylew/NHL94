#!/usr/bin/env bash
# Builds NHL94-x86_64.AppImage: the launcher and the player in one file, with no game code in it. No ROM is needed to build it.
# Needs: git cmake ninja-build gcc g++ curl, and the headers listed in .github/workflows/appimage.yml, so that SDL can use
# whatever screen and sound system it finds. It runs on systems as old as the one it's built on, or newer.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; PORT="$(dirname "$HERE")"
WORK="$PORT/build/appimage"; APP="$WORK/AppDir"; mkdir -p "$WORK"
"$PORT/prepare_engine.sh"
"$PORT/android/get_sdl.sh"

fetch() {   # name, address, sha256
  [ -f "$WORK/$1" ] || curl -fsSL -o "$WORK/$1" "$2"
  echo "$3  $WORK/$1" | sha256sum -c --quiet -
}
fetch appimagetool https://github.com/AppImage/appimagetool/releases/download/1.9.0/appimagetool-x86_64.AppImage 46fdd785094c7f6e545b61afcfb0f3d98d8eab243f644b4b17698c01d06083d1
fetch runtime https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
chmod +x "$WORK/appimagetool"

cmake -S "$PORT/player" -B "$WORK/make" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL2_SOURCE="$PORT/android/SDL" -DSDL_RPATH=OFF
cmake --build "$WORK/make" --target nhl94 launcher pictures SDL2 --parallel

for need in X11 WAYLAND ALSA PULSEAUDIO PIPEWIRE LIBUDEV; do     # SDL quietly leaves out what it finds no headers for
  grep -qrE "define (SDL_VIDEO_DRIVER_$need|SDL_AUDIO_DRIVER_$need|HAVE_${need}_H) 1" "$WORK/make/SDL2" --include=SDL_config.h || { echo "SDL was built without $need. Install its headers first."; exit 1; }
done

mkdir -p "$APP/usr/bin" "$APP/usr/lib" "$APP/usr/share/licenses/nhl94"
install -m755 "$WORK/make/nhl94" "$WORK/make/launcher" "$WORK/make/pictures" "$APP/usr/bin/"
install -m755 "$(find "$WORK/make/SDL2" -name 'libSDL2-2.0.so.0.*' -type f | head -1)" "$APP/usr/lib/libSDL2-2.0.so.0"
strip "$APP"/usr/bin/* "$APP"/usr/lib/*
install -m644 "$PORT/ENGINE-LICENSE.md" "$PORT/ENGINE-PERMISSIONS.md" "$PORT/engine/THIRD-PARTY-LICENSES.md" "$APP/usr/share/licenses/nhl94/"
install -m644 "$PORT/android/SDL/LICENSE.txt" "$APP/usr/share/licenses/nhl94/SDL-LICENSE.txt"
install -m644 "$PORT/third_party/facedetect/LICENSE" "$APP/usr/share/licenses/nhl94/FACE-FINDER-LICENSE.txt"
install -m755 "$HERE/AppRun" "$APP/"
install -m644 "$HERE/nhl94.desktop" "$HERE/nhl94.svg" "$APP/"

ARCH=x86_64 "$WORK/appimagetool" --appimage-extract-and-run --no-appstream --runtime-file "$WORK/runtime" "$APP" "$PORT/build/NHL94-x86_64.AppImage"
echo "Done: $PORT/build/NHL94-x86_64.AppImage"
