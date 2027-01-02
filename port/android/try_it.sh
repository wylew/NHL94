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
sleep 60      # just after starting, the emulator is so busy that even its home screen stops responding
adb install -r NHL94.apk
adb shell settings put secure immersive_mode_confirmations confirmed      # the one-time "Viewing full screen" tip
adb logcat -c
problems=0
expected_photos=$(awk -F, 'NR > 1 && $1 % 5 {n++} END {print n}' port/leagues/pwhl/roster_source.csv)
# Is the launcher in front? $1 says when.
in_front() { adb shell dumpsys activity activities | grep -E "(topResumedActivity|mResumedActivity).*$APP/.LauncherActivity" || { echo "PROBLEM: the launcher isn't showing $1"; problems=1; }; }
adb shell am start -W -n $APP/.StartActivity; sleep 8; shot 1-first-start; in_front "after the first start"
# Android restarts a screen, in the same process, when some of the phone's settings change. Bold text is one. It has to come back.
before=$(adb shell pidof $APP)
for bold in 300 0 300 0; do adb shell settings put secure font_weight_adjustment $bold; sleep 4; done
shot 1a-restarted; in_front "after Android restarted it"
[ "$before" = "$(adb shell pidof $APP)" ] || echo "Note: the restarts were in a new process"
python3 port/tools/test_rom.py test.bin && zip -q test.zip test.bin
adb push test.zip /sdcard/Download/test.zip; adb shell am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d file:///sdcard/Download/test.zip; sleep 4
# From the launcher's first screen: ROM Files, then the named file in Android's own file picker.
pick() {
  tap 192 138; [ "$1" = test.zip ] && shot 1b-rom-files; tap 192 96; sleep 3; shot "$2-file-picker"; at=
  for attempt in 1 2 3 4 5 6; do      # new files take a moment to be listed
    adb shell uiautomator dump /data/local/tmp/ui.xml; adb pull /data/local/tmp/ui.xml shots/picker.xml
    at="$(python3 - "$1" <<'P'
import re, sys
t = open("shots/picker.xml").read(); m = re.search(r'text="' + re.escape(sys.argv[1]) + r'"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', t)
if m: print((int(m[1]) + int(m[3])) // 2, (int(m[2]) + int(m[4])) // 2)
P
)"
    [ -n "$at" ] && break; sleep 4
  done
  adb shell input tap $at; sleep 5
}
pick test.zip 2; shot 4-not-a-supported-rom
adb shell am force-stop $APP; key KEYCODE_HOME
adb shell mkdir -p $FILES/data/nhl94; adb push test.bin $FILES/data/nhl94/rom.bin
owner=$(adb shell stat -c %u /data/data/$APP); adb shell chown -R "$owner" $FILES/data; adb shell chmod -R 777 $FILES/data
# With the ROM there, the PWHL's logos and photos come by themselves. Here they're from a stand-in on this computer.
python3 port/tools/pictures_stand_in.py 8125 http://10.0.2.2:8125 & stand_in=$!
adb shell touch $FILES/pictures_test.txt; adb shell chmod 666 $FILES/pictures_test.txt; adb shell dumpsys connectivity | grep -i "active default network"
adb shell am start -W -n $APP/.StartActivity; sleep 5; shot 5-ready
R=$FILES/data/pwhl/roster
for i in $(seq 1 60); do adb shell ls $R/pictures.done && break; [ "$i" = 8 ] && adb shell ls $R/photos | head -3; sleep 3; done
sleep 2; shot 5c-pictures-in; kill $stand_in
photos=$(adb shell ls $R/photos | grep -c jpg); logos=$(adb shell ls $R/logos | grep -c -E "png|jpg")
python3 - <<'P'
import struct, zipfile, zlib
part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
png = b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", 8, 8, 8, 2, 0, 0, 0)) + part(b"IDAT", zlib.compress((b"\0" + b"\x40\x80\xc0" * 8) * 8)) + part(b"IEND", b"")
with zipfile.ZipFile("pictures.zip", "w") as z:
    for name in ("title.png", "logos/SEA.png", "photos/SEA-25.png", "my own/folder/SEA-26.png", "notes.txt"): z.writestr(name, png)
P
adb push pictures.zip /sdcard/Download/pictures.zip; adb shell am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d file:///sdcard/Download/pictures.zip; sleep 4
pick pictures.zip 5a; shot 5b-pictures-added
found=$(adb shell "find $R -name '*.png' -size -1024c" | grep -c png)      # the stand-in's are larger
# Saving the PWHL ROM: first without the real cartridge, which has to be refused, then with a file of ours in place of the finished ROM.
tap 192 138; tap 192 140; sleep 2; shot 5d-save-refused
adb shell ls $FILES/data/pwhl/save.bin && { echo "PROBLEM: a ROM was made from something that isn't the cartridge"; problems=1; }
adb push test.bin $FILES/data/pwhl/save.bin; adb shell touch $FILES/save_test.txt; adb shell chown "$owner" $FILES/data/pwhl/save.bin; adb shell chmod 666 $FILES/data/pwhl/save.bin $FILES/save_test.txt
tap 192 140; sleep 4; shot 5e-save-picker; at=
for attempt in 1 2 3 4 5; do
  adb shell uiautomator dump /data/local/tmp/ui.xml; adb pull /data/local/tmp/ui.xml shots/save.xml
  at="$(python3 - <<'P'
import re
t = open("shots/save.xml").read(); m = re.search(r'text="save"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', t, re.I)
if m: print((int(m[1]) + int(m[3])) // 2, (int(m[2]) + int(m[4])) // 2)
P
)"
  [ -n "$at" ] && break; sleep 3
done
adb shell input tap $at; sleep 4; shot 5f-saved
saved=$(adb shell "find /sdcard/ -name 'PWHL 94.bin' 2>/dev/null" | tr -d '\r' | head -1)
{ [ -n "$saved" ] && adb pull "$saved" saved.bin && cmp saved.bin test.bin; } || { echo "PROBLEM: the PWHL ROM wasn't saved"; problems=1; }
adb shell ls $FILES/data/pwhl/save.bin && { echo "PROBLEM: the launcher's own copy of it is still there"; problems=1; }
adb shell rm $FILES/save_test.txt; tap 132 14
tap 192 149; tap 300 53; shot 6-settings
tap 132 14; tap 192 160; shot 7-help
tap 132 14; tap 192 105; sleep 8; shot 8-game; sleep 1; shot 9-game-later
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
[ "$photos" = "$expected_photos" ] || { echo "PROBLEM: $photos photos came, not $expected_photos"; problems=1; }
[ "$logos" = 13 ] || { echo "PROBLEM: $logos logos came, not 13"; problems=1; }
[ "$found" = 4 ] || { echo "PROBLEM: the zip had 4 pictures, and $found came in"; problems=1; }
adb shell pidof $APP || { echo "PROBLEM: the launcher is gone"; problems=1; }
adb shell pidof $APP:game && { echo "PROBLEM: the game is still running after quitting"; problems=1; }
tap 192 105; sleep 6; shot 16-second-start
adb shell ls -laR $FILES > shots/files.txt
adb logcat -d > shots/logcat.txt
grep -q "FATAL EXCEPTION\|Fatal signal" shots/logcat.txt && { echo "PROBLEM: something crashed"; problems=1; }
grep "ANR in $APP" shots/logcat.txt && { echo "PROBLEM: something stopped responding"; problems=1; }
for f in $(adb shell ls /data/anr | tr -d '\r'); do adb shell cat "/data/anr/$f" | grep -A 100000 "Cmd line: $APP" | grep -A 45 -E '^"(main|SDLThread|SDLActivity|RenderThread)"' | cut -c1-160 | head -200; done
grep -E "F DEBUG   : +#0|F libc  |E AndroidRuntime|V SDL  |Process $APP|Killing .*$APP|Start proc .*$APP|START u0.*$APP" shots/logcat.txt | cut -c1-200 | tail -250
adb shell dumpsys activity activities | grep -E "Hist|baseIntent" | head -20
# A small contact sheet in the log, for when the pictures can't be downloaded.
python3 -m pip install -q --user --break-system-packages pillow && python3 - <<'P'
import base64, glob, io
from PIL import Image, ImageDraw
files = sorted(glob.glob("shots/*.png"), key=lambda f: int(f.split("/")[1].split("-")[0].rstrip("abcdef")))
sheet = Image.new("RGB", (3 * 604, (len(files) + 2) // 3 * 290))
for i, f in enumerate(files):
    try: im = Image.open(f).convert("RGB")
    except Exception: continue
    im.thumbnail((600, 272)); at = (i % 3 * 604, i // 3 * 290); sheet.paste(im, (at[0], at[1] + 14)); ImageDraw.Draw(sheet).text(at, f"{f} {im.size}", fill="yellow")
out = io.BytesIO(); sheet.save(out, "JPEG", quality=70); text = base64.b64encode(out.getvalue()).decode()
print("SHEET BEGIN"); [print(text[i:i + 200]) for i in range(0, len(text), 200)]; print("SHEET END")
P
exit $problems
