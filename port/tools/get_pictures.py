#!/usr/bin/env python3
"""Gets the teams' logos and the players' photos for your own copy of the game, with every face the same size and in the same place.

  pip install opencv-python
  python3 get_pictures.py                           makes pwhl-pictures.zip, for the Android app
  python3 get_pictures.py /path/to/NHL94-files      also puts them in place on Linux (the folder next to the AppImage)

For the phone: copy pwhl-pictures.zip to it, open the launcher, and pick it under ROM Files. It takes the place of older photos.
Then look at pwhl-photos.jpg, which shows everyone by team, with a red frame around those without a good photo.

To use a picture of your own for someone, put it in the folder "own" next to the photos, by team and number: own/SEA-25.jpg. Any size
will do, if her face is in it. Yours always win. Then run this again. What came down before is kept in pwhl-downloads.

Photos come from the league's statistics service, which has up to five for each player, and then from Wikipedia. The pictures belong to
the league, the photographers and the people in them. They're for playing at home, which is why they aren't in this repo: please don't
pass them on."""
import concurrent.futures, csv, glob, hashlib, json, math, os, sys, urllib.parse, urllib.request, zipfile
os.environ.setdefault("OPENCV_LOG_LEVEL", "ERROR")
try:
    import cv2, numpy as np
    cv2.FaceDetectorYN
except (ImportError, AttributeError):
    sys.exit("This needs OpenCV 4.8 or newer, to find the faces:  pip install --upgrade opencv-python")

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.environ.get("PWHL_PICTURES", "https://assets.leaguestat.com/pwhl")
MEDIA = os.environ.get("PWHL_MEDIA", "https://lscluster.hockeytech.com/feed/index.php?feed=modulekit&key=446521baf8c38984&client_code=pwhl&fmt=json&view=player&category=media&player_id=")
WIKIPEDIA = os.environ.get("PWHL_WIKIPEDIA", "https://en.wikipedia.org/w/api.php?action=query&format=json&redirects=1&prop=pageimages%7Cextracts&piprop=original&exintro=1&explaintext=1&titles=")
LOGOS = {"BOS": "1.png", "DET": "10.png", "HAM": "11.png", "MIN": "2.jpg", "MTL": "3.png", "NY": "4.png", "OTT": "5.png", "SJ": "13.png",
         "SEA": "8.png", "TOR": "6.png", "VAN": "9.png", "VGS": "12.png"}
CACHE = "pwhl-downloads"
# The finished photo, and where the face goes in it, measured from the league's own good headshots. The game then shows the middle 88%.
SIZE, EYES_APART, EYE_TO_MOUTH, EYES_X, EYES_Y = 240, 0.193, 0.178, 0.5, 0.385
SHARP = 18      # eyes this many dots apart are enough for the game's 48 x 48


def fetch(address):
    """The bytes at an address, or None. Each is only asked for once: run this again and it's read from the folder."""
    place = f"{CACHE}/{hashlib.sha256(address.encode()).hexdigest()[:24]}"
    if os.path.exists(place):
        with open(place, "rb") as f:
            return f.read()
    try:
        agent = {"User-Agent": "NHL94-get-pictures/2 (https://github.com/wylew/NHL94)"}
        with urllib.request.urlopen(urllib.request.Request(address, headers=agent), timeout=60) as r:
            data = r.read(64 << 20)
    except OSError:
        return None
    with open(place + ".part", "wb") as f:
        f.write(data)
    os.replace(place + ".part", place)
    return data


def read_json(address):
    try:
        return json.loads(fetch(address) or b"{}")
    except ValueError:
        return {}


def decode(data):
    """A picture in color, with white behind a cut-out."""
    im = cv2.imdecode(np.frombuffer(data, np.uint8), cv2.IMREAD_UNCHANGED) if data else None
    if im is None:
        return None
    if im.dtype != np.uint8:
        im = (im / 257).astype(np.uint8)
    if im.ndim == 2:
        return cv2.cvtColor(im, cv2.COLOR_GRAY2BGR)
    if im.shape[2] == 4:
        a = im[:, :, 3:] / 255.0
        im = (im[:, :, :3] * a + 255 * (1 - a) + 0.5).astype(np.uint8)
    return im


def find_face(im):
    """The main face, or None: its eyes and mouth, and how much bigger it is than it should be in a picture SIZE wide."""
    h, w = im.shape[:2]
    shrink = min(1, 900 / max(h, w))
    small = cv2.resize(im, None, fx=shrink, fy=shrink, interpolation=cv2.INTER_AREA) if shrink < 1 else im
    finder = cv2.FaceDetectorYN.create(f"{HERE}/tools/face_finder/face_detection_yunet_2023mar.onnx", "", (small.shape[1], small.shape[0]), 0.7)
    faces = finder.detect(small)[1]
    if faces is None:
        return None
    f = max(faces, key=lambda f: f[2] * f[3] * f[14])           # people in the background are smaller
    p = f[4:14].reshape(5, 2) / shrink
    eyes, mouth = (p[0] + p[1]) / 2, (p[3] + p[4]) / 2
    apart, down = float(np.hypot(*(p[1] - p[0]))), float(np.hypot(*(mouth - eyes)))
    # Eyes look closer together when she looks away, and the mouth looks nearer when she looks up or down. The longer one is true.
    scale = max(apart / EYES_APART, down / EYE_TO_MOUTH) / SIZE
    return {"eyes": eyes, "scale": scale, "tilt": math.degrees(math.atan2(*(p[1] - p[0])[::-1])), "sure": float(f[14]),
            "away": abs(float(p[2][0] - eyes[0])) / max(apart, 1)}


def fit(im, face):
    """Her head and shoulders, SIZE x SIZE. Past the picture's edge, a plain light backdrop goes on, and anything else is mirrored."""
    top = im[:max(2, im.shape[0] // 40)].reshape(-1, 3)
    plain = np.median(top, 0)
    light = plain.min() > 180 and np.mean(np.abs(top - plain).max(1) < 40) > 0.6
    tilt = face["tilt"] if abs(face["tilt"]) > 6 else 0         # a slight tilt is her own
    k, eyes = face["scale"], face["eyes"]
    for again in (True, False):
        soft = cv2.GaussianBlur(im, (0, 0), 0.45 * k) if k > 1 else im      # or a large photo comes out rough
        m = cv2.getRotationMatrix2D((float(eyes[0]), float(eyes[1])), tilt, 1 / k)
        m[:, 2] += np.array([EYES_X, EYES_Y]) * SIZE - eyes
        out = cv2.warpAffine(soft, m, (SIZE, SIZE), flags=cv2.INTER_CUBIC if k < 1 else cv2.INTER_LINEAR,
                             borderMode=cv2.BORDER_CONSTANT if light else cv2.BORDER_REFLECT_101, borderValue=[float(v) for v in plain])
        seen = find_face(out) if again else None
        if not seen or not 0.7 < seen["scale"] < 1.4:
            break
        k *= seen["scale"] ** 0.7                                # measured again at its final size, like all the others
    return out


def candidates(player):
    """Addresses of her pictures, best first: the league's choice, its others from new to old, the small one, and Wikipedia's."""
    media = read_json(MEDIA + player["id"]).get("SiteKit", {}).get("Player") or []
    media = [m for m in media if isinstance(m, dict) and m.get("url") and str(m.get("deleted", 0)) != "1" and "placeholder" not in str(m.get("title", "")).lower()]
    media.sort(key=lambda m: (str(m.get("is_primary")) != "1", -int(m.get("id") or 0)))
    for m in media:
        yield "the league", m["url"]
    yield "the league, small", f"{ASSETS}/240x240/{player['id']}.jpg"
    for title in (player["name"], player["name"] + " (ice hockey)"):
        for page in read_json(WIKIPEDIA + urllib.parse.quote(title)).get("query", {}).get("pages", {}).values():
            if "ice hockey" in page.get("extract", "") and "original" in page:      # not someone else of that name
                yield "Wikipedia", page["original"]["source"]


def choose(player, own):
    """Her photo, where it's from, and whether it's good."""
    best = None
    for source, place in [("your own", p) for p in own] or candidates(player):
        if source == "your own":
            with open(place, "rb") as f:
                im = decode(f.read())
        else:
            im = decode(fetch(place))
        face = find_face(im) if im is not None else None
        if not face:
            continue
        dots = face["scale"] * SIZE * EYES_APART
        good = dots >= SHARP and face["sure"] > 0.8 and face["away"] < 0.45
        points = min(dots / SHARP, 1) + (face["away"] < 0.45)
        if good or best is None or points > best[0]:
            best = (points, fit(im, face), source, good)
        if good:
            break
    return best[1:] if best else (nobody(), "", False)


def nobody():
    """A gray head and shoulders, for a player without a photo."""
    im = np.full((SIZE * 2, SIZE * 2, 3), 255, np.uint8)
    cv2.ellipse(im, (240, 500), (190, 170), 0, 180, 360, (110, 110, 110), -1)
    cv2.rectangle(im, (200, 260), (280, 360), (110, 110, 110), -1)
    cv2.ellipse(im, (240, 200), (78, 104), 0, 0, 360, (110, 110, 110), -1)
    return cv2.resize(im, (SIZE, SIZE), interpolation=cv2.INTER_AREA)


def overview(done):
    """Everyone on one page, a row or more for each team."""
    wide, cell, tall, rows = 13, 120, 150, []
    for team in LOGOS:
        row = []
        for p, im, source, good in done:
            if p["team"] != team:
                continue
            c = np.full((tall, cell, 3), 255, np.uint8)
            c[:cell] = cv2.resize(im, (cell, cell), interpolation=cv2.INTER_AREA)
            if not good:
                cv2.rectangle(c, (1, 1), (cell - 2, cell - 2), (0, 0, 230), 3)
            last = p["name"].split()[-1].translate(str.maketrans("éèëíáàâôöüñčřšžýåäïÉ", "eeeiaaaoouncrszyaaiE"))
            cv2.putText(c, f"{team} {p['number']}", (4, cell + 12), 0, 0.38, (0, 0, 0), 1, cv2.LINE_AA)
            cv2.putText(c, last[:17], (4, cell + 26), 0, 0.38, (90, 90, 90), 1, cv2.LINE_AA)
            row.append(c)
        while len(row) % wide:
            row.append(np.full((tall, cell, 3), 255, np.uint8))
        rows += [np.hstack(row[i:i + wide]) for i in range(0, len(row), wide)]
    cv2.imencode(".jpg", np.vstack(rows), [cv2.IMWRITE_JPEG_QUALITY, 88])[1].tofile("pwhl-photos.jpg")


def main():
    to = "pwhl-pictures"
    if len(sys.argv) > 1:
        if not os.path.isdir(f"{sys.argv[1]}/data"):
            sys.exit(f"{sys.argv[1]} doesn't look right. Pick the NHL94-files folder, after opening the launcher once.")
        to = f"{sys.argv[1]}/data/pwhl/roster"
    for folder in (CACHE, f"{to}/logos", f"{to}/photos", f"{to}/own"):
        os.makedirs(folder, exist_ok=True)
    for team, file in LOGOS.items():
        if not glob.glob(f"{to}/logos/{team}.*"):
            data = fetch(f"{ASSETS}/logos/{file}")
            if data and (data[:4] == b"\x89PNG" or data[:3] == b"\xff\xd8\xff"):
                with open(f"{to}/logos/{team}.{file[-3:]}", "wb") as f:
                    f.write(data)
    with open(f"{HERE}/leagues/pwhl/roster_source.csv", encoding="utf-8") as f:
        players = list(csv.DictReader(f))

    def one(p):
        own = [f for f in sorted(glob.glob(f"{to}/own/{p['team']}-{p['number']}.*")) if f.lower().endswith((".png", ".jpg", ".jpeg", ".webp"))]
        return (p, *choose(p, own))

    done = []
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for d in pool.map(one, players):
            done.append(d)
            print(f"\r{len(done)} of {len(players)} players", end="", flush=True)
    print()
    if not any(source for _, _, source, _ in done):
        sys.exit("No photos came down, so nothing was changed. Are the websites reachable from here?")
    for p, im, source, good in done:
        cv2.imencode(".jpg", im, [cv2.IMWRITE_JPEG_QUALITY, 95])[1].tofile(f"{to}/photos/{p['team']}-{p['number']}.jpg")
    overview(done)
    with zipfile.ZipFile("pwhl-pictures.zip", "w") as z:
        if os.path.exists(f"{to}/title.png"):       # a title painting of your own
            z.write(f"{to}/title.png", "title.png")
        for kind in ("logos", "photos"):
            for name in sorted(os.listdir(f"{to}/{kind}")):
                z.write(f"{to}/{kind}/{name}", f"{kind}/{name}")
    for source in ("the league", "the league, small", "Wikipedia", "your own"):
        print(f"  {sum(s == source for _, _, s, _ in done):3} from {source}")
    for words, those in (("No photo", [d for d in done if not d[2]]), ("Small, or looking away", [d for d in done if d[2] and not d[3]])):
        if those:
            print(f"{words} ({len(those)}): " + ", ".join(f"{d[0]['name']} ({d[0]['team']}-{d[0]['number']})" for d in those))
    print(f"See them all in pwhl-photos.jpg. To replace one, put a picture in {to}/own, such as {to}/own/SEA-25.jpg, and run this again.")


if __name__ == "__main__":
    main()
