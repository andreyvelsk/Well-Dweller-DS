#!/usr/bin/env python3
"""Serves a package folder the way DroidDeck does, with a stand-in bridge, for working on a page in a desktop browser.

    python3 tools/preview.py .      # then open http://127.0.0.1:8765/
"""
import argparse
import http.server
import json
import mimetypes
import pathlib
import shutil

HERE = pathlib.Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("package")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--game-dir", help="game install folder served read-only at /game/ (for data.win artwork)")
    args = parser.parse_args()
    root = pathlib.Path(args.package).resolve()
    game_dir = pathlib.Path(args.game_dir).resolve() if args.game_dir else None
    manifest = json.loads((root / "companion.json").read_text(encoding="utf-8"))

    class Handler(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=str(root), **kw)

        def end_headers(self):
            self.send_header("Cache-Control", "no-store")
            super().end_headers()

        def do_GET(self):
            if self.path in ("/", "/index.html"):
                self.send_response(302)
                self.send_header("Location", "/page/" + manifest["page"])
                self.end_headers()
                return
            if self.path == "/droiddeck/bridge.js":
                body = (HERE / "preview-bridge.js").read_bytes()
                self.send_response(200)
                self.send_header("Content-Type", "text/javascript")
                self.end_headers()
                self.wfile.write(body)
                return
            if self.path.startswith("/game/"):
                if game_dir is None:
                    self.send_error(404, "No --game-dir given")
                    return
                rel = self.path[len("/game/"):].split("?", 1)[0].split("#", 1)[0]
                target = (game_dir / rel).resolve()
                if not str(target).startswith(str(game_dir) + "/") or not target.is_file():
                    self.send_error(404)
                    return
                ctype = mimetypes.guess_type(target.name)[0] or "application/octet-stream"
                self.send_response(200)
                self.send_header("Content-Type", ctype)
                self.send_header("Content-Length", str(target.stat().st_size))
                self.end_headers()
                with target.open("rb") as f:
                    try:
                        shutil.copyfileobj(f, self.wfile, 1024 * 1024)
                    except (BrokenPipeError, ConnectionResetError):
                        pass
                return
            if self.path.startswith("/page/"):
                self.path = "/" + self.path[len("/page/"):]
            super().do_GET()

    print("http://127.0.0.1:%d/" % args.port)
    http.server.ThreadingHTTPServer(("127.0.0.1", args.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
