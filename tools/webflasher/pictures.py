#!/usr/bin/env python3
# Copyright (C) 2026 DIYLAB-DE
# This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.
"""Makes the pictures of the web flasher for the description, in both languages, written to docs/images/.

  tools/webflasher/pictures.py

The page runs with the simulated board. The firmware is an artificial one with the version from radio/main/board.h, so no build is needed. Needs Google Chrome and ImageMagick. The environment variable CHROME names another browser of that family.
"""
import contextlib
import io
import os
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_webflasher  # noqa: E402
import webflasher  # noqa: E402

IMAGES = webflasher.ROOT / "docs" / "images"
BACK = "#0b0e11"  # background of the page, --back in webflasher/style.css
WIDTH, HEIGHT = 760, 2400  # the empty rest below the page is cut off
SCALE = 2
EDGE = 24  # background left around the page
AT_ONCE = 4

# View of the page: parameters of the simulated board, see sim/mock.js
VIEWS = {"start": "board=update", "update": "board=update", "first": "board=first"}


def picture(address, folder, language, view):
    raw = Path(folder) / f"{language}-{view}.png"
    subprocess.run([os.environ.get("CHROME", "google-chrome"), "--headless=new", "--no-first-run", "--hide-scrollbars", f"--user-data-dir={folder}/{language}-{view}", f"--window-size={WIDTH},{HEIGHT}", f"--force-device-scale-factor={SCALE}", "--virtual-time-budget=20000", f"--screenshot={raw}", f"{address}/_sim/?time=100&{VIEWS[view]}&picture={language}-{view}"], check=True, timeout=60, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run(["magick", raw, "-bordercolor", BACK, "-border", "1", "-trim", "+repage", "-border", str(EDGE), "-colors", "256", "-strip", "-define", "png:compression-level=9", IMAGES / f"flasher-{view}-{language}.png"], check=True)


def main():
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        root = Path(folder)
        test_webflasher.make_build(root, webflasher.read_version(webflasher.FIRMWARE))
        with contextlib.redirect_stdout(io.StringIO()):
            webflasher.build(root, out=root / "out")
        server = webflasher.make_server(0, root / "out" / "site")
        threading.Thread(target=server.serve_forever, daemon=True).start()
        with ThreadPoolExecutor(AT_ONCE) as pool:
            for done in [pool.submit(picture, f"http://localhost:{server.server_address[1]}", folder, language, view) for language in test_webflasher.LANGUAGES for view in VIEWS]:
                done.result()
        server.shutdown()


if __name__ == "__main__":
    main()
