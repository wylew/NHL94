#!/usr/bin/env bash
# Opens the launcher. Everything it makes stays inside this folder.
# On Bazzite and similar systems it moves itself into a distrobox, where the build tools live.
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$HERE" || exit 1
mkdir -p data
BOX="${NHL94_BOX:-nhl94}"
FEDORA="git cmake ninja-build gcc gcc-c++ SDL2-devel python3"
DEBIAN="git cmake ninja-build gcc g++ libsdl2-dev python3"

have_tools() { for t in git cmake ninja gcc g++ python3 sdl2-config; do command -v "$t" >/dev/null || return 1; done; }
in_box() { [ -f /run/.containerenv ] || [ -f /.dockerenv ]; }
say() {
  echo "$1"
  [ -t 1 ] && return
  if command -v kdialog >/dev/null; then kdialog --title "NHL '94" --msgbox "$1"
  elif command -v zenity >/dev/null; then zenity --info --title "NHL '94" --text "$1"; fi
}
ask() {
  if [ -t 0 ]; then read -r -p "$1 [y/N] " reply; [[ "$reply" == [yY]* ]]
  elif command -v kdialog >/dev/null; then kdialog --title "NHL '94" --yesno "$1"
  elif command -v zenity >/dev/null; then zenity --question --title "NHL '94" --text "$1"
  else return 1; fi
}

if ! have_tools; then
  if in_box; then
    echo "Installing the build tools in this box (first time only)..."
    if command -v dnf >/dev/null; then sudo dnf install -y $FEDORA
    elif command -v apt-get >/dev/null; then sudo apt-get update && sudo apt-get install -y $DEBIAN; fi
    have_tools || { say "The build tools couldn't be installed. Try: sudo dnf install $FEDORA"; exit 1; }
  elif command -v distrobox >/dev/null; then
    if ! distrobox list 2>/dev/null | awk -F'|' '{gsub(/ /,"",$2); print $2}' | grep -qx "$BOX"; then
      ask "The game needs build tools. Create a distrobox called '$BOX' for them? This downloads a few hundred MB, once." || exit 1
      distrobox create --yes --name "$BOX" --image registry.fedoraproject.org/fedora:41 || { say "The distrobox couldn't be created."; exit 1; }
    fi
    tty=(); [ -t 0 ] || tty=(-T)
    exec distrobox enter "${tty[@]}" "$BOX" -- "$HERE/NHL94-Launcher.sh" "$@"
  else
    say "Some build tools are missing.

Ubuntu or Debian:  sudo apt install $DEBIAN
Fedora:  sudo dnf install $FEDORA"
    exit 1
  fi
fi

APP="$HERE/data/launcher"
if [ ! -x "$APP" ] || [ "$HERE/launcher/launcher.c" -nt "$APP" ] || [ "$HERE/launcher/cartridge.h" -nt "$APP" ] || [ "$HERE/game/nhl94_font.h" -nt "$APP" ]; then
  gcc -O2 -o "$APP" "$HERE/launcher/launcher.c" -I"$HERE/game" $(sdl2-config --cflags --libs) 2> data/launcher-build.log \
    || { say "The launcher couldn't be built. The details are in data/launcher-build.log."; exit 1; }
fi
exec "$APP" "$HERE"
