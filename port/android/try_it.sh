#!/usr/bin/env bash
# Walks through the app on a connected emulator, saving pictures to shots/. The game is a test ROM of our own.
set -uxo pipefail
APP=io.github.wylew.nhl94
FILES=/sdcard/Android/data/$APP/files
mkdir -p shots
shot() { adb exec-out screencap -p > "shots/$1.png"; }
key() { adb shell input keyevent "$1"; sleep 0.7; }
size=$(adb shell wm size | tail -1 | grep -oE '[0-9]+x[0-9]+'); H=${size%x*}; W=${size#*x}      # landscape
# The launcher is 384x216, centred. tap x y taps there.
tap() { read -r X Y <<<"$(python3 -c "
s=min($W/384,$H/216); print(int(($W-384*s)/2+$1*s), int(($H-216*s)/2+$2*s))")"; adb shell input tap "$X" "$Y"; sleep 1.5; }

adb root; sleep 3; adb wait-for-device
adb install -r NHL94.apk
adb shell settings put secure immersive_mode_confirmations confirmed      # the one-time "Viewing full screen" tip
adb logcat -c
adb shell am start -W -n $APP/.StartActivity; sleep 8; shot 1-first-start
python3 port/tools/test_rom.py test.bin && zip -q test.zip test.bin
adb push test.zip /sdcard/Download/test.zip; adb shell am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d file:///sdcard/Download/test.zip; sleep 4
tap 192 129; shot 1b-rom-files; tap 192 134; sleep 3; shot 2-file-picker
for attempt in 1 2 3 4 5 6; do      # new files take a moment to be listed
  adb shell uiautomator dump /data/local/tmp/ui.xml; adb pull /data/local/tmp/ui.xml shots/picker.xml
  at="$(python3 - <<'P'
import re
t = open("shots/picker.xml").read(); m = re.search(r'text="test.zip"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', t)
if m: print((int(m[1]) + int(m[3])) // 2, (int(m[2]) + int(m[4])) // 2)
P
)"
  [ -n "$at" ] && break; sleep 4
done
shot 3-file-listed
adb shell input tap $at; sleep 5; shot 4-not-a-supported-rom
adb shell am force-stop $APP; key KEYCODE_HOME
adb shell mkdir -p $FILES/data/nhl94; adb push test.bin $FILES/data/nhl94/rom.bin
owner=$(adb shell stat -c %u /data/data/$APP); adb shell chown -R "$owner" $FILES/data; adb shell chmod -R 777 $FILES/data
adb shell am start -W -n $APP/.StartActivity; sleep 5; shot 5-ready
tap 192 142; tap 300 53; shot 6-settings
tap 64 14; tap 192 155; shot 7-help
tap 64 14; tap 192 103; sleep 8; shot 8-game; sleep 1; shot 9-game-later
# The on-screen buttons, placed the way TouchControls.java does. hold x y ms, in its units from the left (or right, when negative) and bottom.
D=$(adb shell wm density | tail -1 | grep -oE '[0-9]+')
hold() { read -r X Y <<<"$(python3 -c "
u=min($D/160,$H/360); x,y=$1*u,$2*u; print(int(x if x>=0 else $W+x), int($H-y if y>=0 else -y))")"; adb shell input swipe "$X" "$Y" "$X" "$Y" "$3"; sleep 0.8; }
hold 68 -29 1; shot 10-menu-by-touch
hold 102 48 60; hold 102 48 60; shot 11-moved-down
hold 102 148 60; hold 102 148 60; hold 102 148 60; hold -68 -29 60; shot 12-quit-asks
key KEYCODE_BACK; shot 13-back-closes-menu
key KEYCODE_HOME; sleep 2; adb shell monkey -p $APP -c android.intent.category.LAUNCHER 1; sleep 4; shot 14-back-in-the-game-after-home
adb shell dumpsys activity activities | grep -E "Hist|baseIntent" | grep $APP
key KEYCODE_BACK; hold 102 148 60; hold -68 -29 60; hold -68 -29 60; sleep 4; shot 15-quit-to-launcher
problems=0
adb shell pidof $APP || { echo "PROBLEM: the launcher is gone"; problems=1; }
adb shell pidof $APP:game && { echo "PROBLEM: the game is still running after quitting"; problems=1; }
tap 192 103; sleep 6; shot 16-second-start
adb shell ls -laR $FILES > shots/files.txt
adb logcat -d > shots/logcat.txt
grep -q "FATAL EXCEPTION\|Fatal signal" shots/logcat.txt && { echo "PROBLEM: something crashed"; problems=1; }
grep -E "F DEBUG   : +#0|F libc  |E AndroidRuntime|V SDL  |Process $APP|Killing .*$APP|Start proc .*$APP|START u0.*$APP" shots/logcat.txt | cut -c1-200 | tail -150
adb shell dumpsys activity activities | grep -E "Hist|baseIntent" | head -20
# A small contact sheet in the log, for when the pictures can't be downloaded.
python3 -m pip install -q --user --break-system-packages pillow && python3 - <<'P'
import base64, glob, io
from PIL import Image, ImageDraw
files = sorted(glob.glob("shots/*.png"), key=lambda f: int(f.split("/")[1].split("-")[0].rstrip("b")))
sheet = Image.new("RGB", (3 * 604, (len(files) + 2) // 3 * 290))
for i, f in enumerate(files):
    try: im = Image.open(f).convert("RGB")
    except Exception: continue
    im.thumbnail((600, 272)); at = (i % 3 * 604, i // 3 * 290); sheet.paste(im, (at[0], at[1] + 14)); ImageDraw.Draw(sheet).text(at, f"{f} {im.size}", fill="yellow")
out = io.BytesIO(); sheet.save(out, "JPEG", quality=70); text = base64.b64encode(out.getvalue()).decode()
print("SHEET BEGIN"); [print(text[i:i + 200]) for i in range(0, len(text), 200)]; print("SHEET END")
P
exit $problems
