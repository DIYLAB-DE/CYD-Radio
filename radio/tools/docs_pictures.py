#!/usr/bin/env python3
"""Makes the pictures of the description: display, web interface and web flasher with examples in both languages, written to docs/images/.

  tools/docs_pictures.py            all pictures, takes about a minute
  tools/docs_pictures.py display    only the display
  tools/docs_pictures.py web        only the web interface
  tools/docs_pictures.py flasher    only the web flasher

The pages come from preview.py, web_browser.mjs and ../../tools/webflasher/pictures.py, the checks of the first two run as well. Every pixel of the display becomes a square of SCALE pixels. Needs what these three need, and ImageMagick.
"""
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

TOOLS = os.path.dirname(os.path.abspath(__file__))
IMAGES = os.path.join(TOOLS, "..", "..", "docs", "images")
SCALE = 3  # 320 x 240 pixels become 960 x 720

# Name in docs/images/ without language and ending: scene of preview.py
DISPLAY = {
    "main": "hauptansicht",
    "error": "hauptansicht-fehler",
    "stations": "senderliste-sterne",
    "favourites": "senderliste-favoriten",
    "menu": "menü",
    "sound": "ton",
    "bluetooth": "bluetooth-verbunden",
    "devices": "bluetooth-treffer",
    "wifi": "wlan",
    "wifi-setup": "wlan-einrichten",
    "settings": "einstellungen",
    "language": "sprache",
    "time-zone": "zeitzone",
    "brightness": "helligkeit",
    "touch": "kalibrierung-erster-start",
    "player": "sd-hauptansicht",
    "player-shuffle": "sd-hauptansicht-zufällig",
    "player-folder-end": "sd-hauptansicht-ordner-zu-ende",
    "folders": "sd-liste",
    "titles": "sd-liste-titel",
}

WEB_PARTS = ["radio", "sortieren", "system", "display"]  # parts of web_browser.mjs that take these pictures

# Name in docs/images/: picture of web_browser.mjs and the height that is kept, 0 for all
WEB = {
    "radio": ("rechner/1-radio", 0),
    "edit": ("rechner/2-bearbeiten", 1000),
    "sort": ("rechner/4-sortieren", 0),
    "card": ("rechner/11-sd-karte", 0),
    "sound": ("rechner/7-ton", 520),
    "display": ("rechner/8-display", 0),
    "system": ("rechner/9-system", 470),
    "wifi": ("rechner/10-wlan", 0),
    "phone": ("handy/1-radio", 1688),
    "phone-display": ("handy/8-display", 1688),
    "setup": ("handy/12-einrichtung", 1540),
}


def magick(source, target, *options):
    subprocess.run(["magick", source, *options, "-strip", "-define", "png:compression-level=9", target], check=True)


def display(folder):
    subprocess.run([sys.executable, os.path.join(TOOLS, "preview.py"), "--out", folder], check=True, stderr=subprocess.DEVNULL)
    for lang in ("en", "de"):
        for name, scene in DISPLAY.items():
            magick(os.path.join(folder, lang, scene + ".png"), os.path.join(IMAGES, f"display-{name}-{lang}.png"), "-filter", "point", "-resize", f"{SCALE * 100}%")


def web(folder):
    subprocess.run(["node", os.path.join(TOOLS, "web_browser.mjs"), folder, *WEB_PARTS], check=True)
    for lang in ("en", "de"):
        for name, (picture, height) in WEB.items():
            magick(os.path.join(folder, lang, picture + ".png"), os.path.join(IMAGES, f"web-{name}-{lang}.png"), *(["-crop", f"x{height}+0+0", "+repage"] if height else []))


def flasher(_):
    subprocess.run([sys.executable, os.path.join(TOOLS, "..", "..", "tools", "webflasher", "pictures.py")], check=True)


def main():
    parts = {"display": display, "web": web, "flasher": flasher}
    if sys.argv[1:] and sys.argv[1] not in parts:
        sys.exit(__doc__)
    os.makedirs(IMAGES, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder, ThreadPoolExecutor() as pool:
        for done in [pool.submit(parts[part], os.path.join(folder, part)) for part in sys.argv[1:] or parts]:
            done.result()


if __name__ == "__main__":
    main()
