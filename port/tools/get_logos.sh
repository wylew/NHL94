#!/usr/bin/env bash
# Downloads the teams' logos from the PWHL's website, for your own copy of the game.
#   get_logos.sh /path/to/NHL94-files        (the folder next to the AppImage)
# The logos belong to the league, which is why they aren't in this repo. A logo you've already put there is kept.
set -euo pipefail
FILES="${1:?Usage: get_logos.sh /path/to/NHL94-files}"
[ -d "$FILES/data" ] || { echo "$FILES doesn't look right. Pick the NHL94-files folder, after opening the launcher once."; exit 1; }
TO="$FILES/data/pwhl/roster/logos"; mkdir -p "$TO"
while read -r team file; do
  [ -e "$TO/$team.png" ] || [ -e "$TO/$team.jpg" ] && { echo "$team: already there"; continue; }
  if curl -fsSL --retry 2 -o "$TO/.new" "https://assets.leaguestat.com/pwhl/logos/$file"; then mv "$TO/.new" "$TO/$team.${file##*.}"; echo "$team: done"
  else rm -f "$TO/.new"; echo "$team: couldn't download it"; fi
done <<'LIST'
DET 10.png
SEA 8.png
LIST
