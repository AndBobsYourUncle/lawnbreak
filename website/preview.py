#!/usr/bin/env python3
"""Serves website/dist locally the way lawnbreak.com will: python3 website/preview.py, then http://localhost:8140"""
import http.server, json, os
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
MEDIA = "https://nicks-org.tessryxusermedia.com/lawnbreak/site/"


class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path.split("?")[0].rstrip("/") or "/"
        if path.startswith("/css/"):
            data = json.load(open(os.path.join(HERE, "dist", "pages", "css.json")))["html"].encode()
            self.send_response(200); self.send_header("Content-Type", "text/css; charset=utf-8"); self.end_headers()
            return self.wfile.write(data)
        slug = "home" if path == "/" else path.strip("/").replace("/", "__")
        f = os.path.join(HERE, "dist", "pages", slug + ".json")
        status = 200
        if not os.path.exists(f):
            f, status = os.path.join(HERE, "dist", "pages", "not-found.json"), 404
        body = json.load(open(f))["html"]
        # images that aren't on Tessryx media yet come from the local repo
        body = body.replace(MEDIA, "/_img/")
        if path.startswith("/_img/"):
            data = open(os.path.join(REPO, "docs", "images", path[6:]), "rb").read()
            self.send_response(200); self.send_header("Content-Type", "image/png"); self.end_headers()
            return self.wfile.write(data)
        data = body.encode()
        self.send_response(status); self.send_header("Content-Type", "text/html; charset=utf-8"); self.end_headers()
        self.wfile.write(data)

    def log_message(self, *a):
        pass


http.server.ThreadingHTTPServer(("127.0.0.1", 8140), H).serve_forever()
