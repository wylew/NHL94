#!/usr/bin/env python3
"""A stand-in for the websites with the PWHL's logos and photos, so tests leave the real ones alone. pictures_stand_in.py PORT ADDRESS
Every player has the same face: NASA's portrait of an astronaut, in the public domain. One in five has no picture, and one in five a
broken one before the good one. ADDRESS is what the app calls this computer."""
import http.server, json, sys, urllib.request
port, me = int(sys.argv[1]), sys.argv[2]
face = urllib.request.urlopen("https://raw.githubusercontent.com/scikit-image/scikit-image/v0.24.0/skimage/data/astronaut.png", timeout=60).read()


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        part, data = self.path.split("/"), None
        if part[1] == "media":
            n = int(part[2]); urls = [] if n % 5 == 0 else ["/broken", "/face"] if n % 5 == 1 else ["/face"]
            data = json.dumps({"SiteKit": {"Player": [{"id": str(9 - i), "url": me + u, "is_primary": str(int(i == 0)), "deleted": "0", "title": "x"} for i, u in enumerate(urls)]}}).replace("/", "\\/").encode()
        elif part[1] == "broken": data = b"\x89PNG no more"
        elif part[1] in ("face", "logos", "badge"): data = face
        elif part[1] == "wiki": data = json.dumps({"query": {"pages": {"1": {"extract": "someone else", "original": {"source": me + "/face"}}}}}).encode()
        self.send_response(200 if data else 404); self.end_headers(); self.wfile.write(data or b"")


http.server.ThreadingHTTPServer(("", port), Handler).serve_forever()
