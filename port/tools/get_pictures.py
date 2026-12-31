#!/usr/bin/env python3
"""Downloads the teams' logos and the players' headshots from the PWHL's website, for your own copy of the game.

  python3 get_pictures.py /path/to/NHL94-files      puts them in place on Linux (the folder next to the AppImage)
  python3 get_pictures.py                           only makes pwhl-pictures.zip

Either way you get pwhl-pictures.zip, for the Android app: copy it to your phone, open the launcher, and pick it under ROM Files.

The pictures belong to the league and the people in them. They're for playing at home, which is why they aren't in this repo:
please don't pass them on. Pictures you've already put there are kept. Needs only Python 3."""
import concurrent.futures, csv, hashlib, os, sys, urllib.request, zipfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SITE = os.environ.get("PWHL_PICTURES", "https://assets.leaguestat.com/pwhl")
LOGOS = {"BOS": "1.png", "DET": "10.png", "HAM": "11.png", "MIN": "2.jpg", "MTL": "3.png", "NY": "4.png", "OTT": "5.png", "SJ": "13.png",
         "SEA": "8.png", "TOR": "6.png", "VAN": "9.png", "VGS": "12.png"}


def fetch(job):
    address, path = job
    try:
        with urllib.request.urlopen(urllib.request.Request(f"{SITE}/{address}", headers={"User-Agent": "Mozilla/5.0"}), timeout=30) as r:
            data = r.read(8 << 20)
    except OSError as e:
        return path, None, str(e)
    return path, data if data[:4] == b"\x89PNG" or data[:3] == b"\xff\xd8\xff" else None, "not a picture"


def main():
    to = "pwhl-pictures"
    if len(sys.argv) > 1:
        if not os.path.isdir(f"{sys.argv[1]}/data"):
            sys.exit(f"{sys.argv[1]} doesn't look right. Pick the NHL94-files folder, after opening the launcher once.")
        to = f"{sys.argv[1]}/data/pwhl/roster"
    jobs = [(f"logos/{file}", f"logos/{team}.{file[-3:]}") for team, file in LOGOS.items()]
    with open(f"{HERE}/leagues/pwhl/roster_source.csv", encoding="utf-8") as f:
        jobs += [(f"240x240/{p['id']}.jpg", f"photos/{p['team']}-{p['number']}.jpg") for p in csv.DictReader(f)]
    here = lambda path: any(os.path.exists(f"{to}/{os.path.splitext(path)[0]}.{kind}") for kind in ("png", "jpg"))
    wanted = [j for j in jobs if not here(j[1])]
    print(f"Getting {len(wanted)} pictures...")
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        got = list(pool.map(fetch, wanted))
    # Players without a photo all get the same stand-in from the website. The game has better ones.
    seen = [hashlib.sha256(data).digest() for path, data, _ in got if data and path.startswith("photos/")]
    saved = missing = 0
    for path, data, why in got:
        if not data:
            missing += 1
            if missing <= 5:
                print(f"  {path}: {why}")
        elif path.startswith("photos/") and seen.count(hashlib.sha256(data).digest()) > 1:
            missing += 1
        else:
            os.makedirs(os.path.dirname(f"{to}/{path}"), exist_ok=True)
            with open(f"{to}/{path}", "wb") as f:
                f.write(data)
            saved += 1
    with zipfile.ZipFile("pwhl-pictures.zip", "w") as z:
        count = 0
        if os.path.exists(f"{to}/title.png"):       # the title painting, if you've added one
            z.write(f"{to}/title.png", "title.png")
            count += 1
        for kind in ("logos", "photos"):
            for name in sorted(os.listdir(f"{to}/{kind}")) if os.path.isdir(f"{to}/{kind}") else []:
                z.write(f"{to}/{kind}/{name}", f"{kind}/{name}")
                count += 1
    print(f"Saved {saved}, and {missing} had none. pwhl-pictures.zip has all {count}.")
    if not count:
        sys.exit("Nothing came down. Is the website reachable from here?")


main()
