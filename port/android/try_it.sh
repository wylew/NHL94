#!/usr/bin/env bash
# Walks through the app on a connected emulator, saving pictures to shots/. The game is a test ROM of our own.
set -uxo pipefail
APP=io.github.wylew.nhl94
FILES=/sdcard/Android/data/$APP/files
mkdir -p shots
python3 -m pip install -q --user --break-system-packages pillow
shot() { adb exec-out screencap -p > "shots/$1.png"; }
problems=0
opened() { adb shell pidof $APP:game || { echo "PROBLEM: the game isn't open at $1"; problems=1; }; }
key() { adb shell input keyevent "$1"; sleep 0.7; }
size=$(adb shell wm size | tail -1 | grep -oE '[0-9]+x[0-9]+'); H=${size%x*}; W=${size#*x}      # landscape
# The launcher is 384x216, centred. tap x y taps there.
tap() { read -r X Y <<<"$(python3 -c "
s=min($W/384,$H/216); print(int(($W-384*s)/2+$1*s), int(($H-216*s)/2+$2*s))")"; adb shell input tap "$X" "$Y"; sleep 1.5; }

adb root; sleep 3; adb wait-for-device
adb install -r NHL94.apk
adb shell settings put secure immersive_mode_confirmations confirmed      # the one-time "Viewing full screen" tip
adb shell settings put global hide_error_dialogs 1                      # the emulator's own home screen sometimes hangs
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
tap 64 14; tap 192 103; sleep 8; opened 8; shot 8-game; sleep 1; shot 9-game-later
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
adb shell pidof $APP || { echo "PROBLEM: the launcher is gone"; problems=1; }
adb shell pidof $APP:game && { echo "PROBLEM: the game is still running after quitting"; problems=1; }
tap 192 103; sleep 6; opened 16; shot 16-second-start

# One thumb: the phone upright, the picture at the top, and the thumb's space under it. Places are pixels of a 1080 wide screen.
upright() { shot "$1"; read -r w h <<<"$(python3 -c "
import struct; d=open('shots/$1.png','rb').read(); print(*struct.unpack('>II', d[16:24]))")"; [ "$h" -gt "$w" ] || { echo "PROBLEM: $1 isn't upright"; problems=1; }; }
press() { adb shell input tap "$1" "$2"; sleep 1; }
slide() { adb shell input ${5:-touchscreen} swipe 540 "$1" 540 "$2" "$3"; sleep "$4"; }
key KEYCODE_BACK; sleep 1; hold 102 148 60; hold -68 -29 60; hold -68 -29 60; sleep 4
tap 192 142; tap 300 138; sleep 2; upright 17-one-thumb-chosen
T=$(python3 -c "
from PIL import Image; im=Image.open('shots/17-one-thumb-chosen.png').convert('L'); print(next(y for y in range(im.height) if max(im.crop((0,y,im.width,y+1)).tobytes()) > 60))")      # the picture starts below the camera
press 150 $((675 + T)); slide 1800 1400 400 1; upright 18-launcher-by-thumb
press 540 1700; sleep 8; opened 19; upright 19-game-upright
press 150 $((875 + T)); upright 20-menu-upright
slide 1500 1780 400 1; shot 21-two-steps-down
slide 500 780 400 1 touchpad; shot 22-two-more-from-a-touchpad
key KEYCODE_G; shot 23-any-letter-chooses
key KEYCODE_BACK; press 150 $((875 + T)); slide 1700 1550 300 1; press 540 1700; press 540 1700; sleep 4; upright 24-quit-by-thumb
adb shell pidof $APP:game && { echo "PROBLEM: the upright game is still running after quitting"; problems=1; }
adb shell am force-stop $APP; adb shell am start -W -n $APP/.KeyboardCheckActivity; sleep 2
slide 500 780 300 1 touchpad; key KEYCODE_G; key KEYCODE_SPACE; shot 25-keyboard-check
# A nearly square screen, like a phone with a keyboard under it, starts out this way by itself.
adb shell am force-stop $APP; adb shell rm -rf /data/data/$APP/shared_prefs; adb shell wm size 1080x1200; adb shell wm density 400; sleep 3
adb shell am start -W -n $APP/.StartActivity; sleep 6; upright 26-square-launcher
slide 1100 1000 200 1; press 540 1050; sleep 8; opened 27; upright 27-square-game
python3 -c "
from PIL import Image; im=Image.open('shots/27-square-game.png').convert('RGB'); a,b=im.getpixel((4,im.height-60)),im.getpixel((im.width//2,im.height-20)); print(a,b); raise SystemExit(a!=b)" || { echo "PROBLEM: the square screen isn't filled"; problems=1; }
adb shell wm size reset; adb shell wm density reset; sleep 2
adb shell ls -laR $FILES > shots/files.txt
adb logcat -d > shots/logcat.txt
grep -q "FATAL EXCEPTION\|Fatal signal" shots/logcat.txt && { echo "PROBLEM: something crashed"; problems=1; }
grep -E "F DEBUG   : +#0|F libc  |E AndroidRuntime|V SDL  |Process $APP|Killing .*$APP|Start proc .*$APP|START u0.*$APP" shots/logcat.txt | cut -c1-200 | tail -150
adb shell dumpsys activity activities | grep -E "Hist|baseIntent" | head -20
# A small contact sheet in the log, for when the pictures can't be downloaded.
python3 - <<'P'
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
