#!/usr/bin/env python3
"""Shows the pages of the radio without a board: builds the user interface of the firmware for the computer and writes every page as PNG.

  tools/preview.py                      all pages in both languages to tools/out/preview/
  tools/preview.py menü                 only the pages whose name contains this text
  tools/preview.py --main DIR --out DIR take the firmware from another folder, write to another folder

The code in preview/ replaces ESP-IDF, display, touch, Wi-Fi, Bluetooth, sound and card. The controller, the pages, the texts and the drawing are the code of the firmware. Needs gcc, and pyserial like shot.py, whose PNG output is used.
"""
import argparse
import array
import os
import subprocess
import sys

from shot import write_png

TOOLS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TOOLS)
SOURCES = ["app.c", "fonts.c", "gfx.c", "pages.c", "settings.c", "stations.c", "text.c", "ui.c", "utf8.c", "view.c", "view_card.c", "wallclock.c"]
WRAPPED = ["ui_show", "pages_get", "gfx_text", "gfx_text_wrap", "time"]  # calls that preview/host.c checks before it passes them on
FLAGS = ["-std=gnu17", "-O1", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-missing-field-initializers", "-fsanitize=undefined", "-fsanitize-trap=all", "-fstack-protector-all", "-D_FORTIFY_SOURCE=2"]
W, H = 320, 240


def build(main, folder):
    host = os.path.join(TOOLS, "preview")
    program = os.path.join(folder, "preview")
    files = [os.path.join(main, f) for f in SOURCES] + [os.path.join(host, f) for f in ("card.c", "flash.c", "host.c", "scenes.c")]
    subprocess.run(["gcc", *FLAGS, "-I", os.path.join(host, "include"), "-I", main, "-I", host, *files, *(f"-Wl,--wrap={f}" for f in WRAPPED), "-o", program], check=True)
    return program


def convert(path):
    """Turns a raw picture into a PNG file and returns its path."""
    px = array.array("H")
    with open(path, "rb") as f:
        px.fromfile(f, W * H)
    os.remove(path)
    write_png(path[:-4] + ".png", W, H, [px[y * W:(y + 1) * W] for y in range(H)])


def main():
    p = argparse.ArgumentParser(description="Zeichnet die Seiten des Radios am Rechner.")
    p.add_argument("name", nargs="?", default="")
    p.add_argument("--main", default=os.path.join(ROOT, "main"))
    p.add_argument("--out", default=os.path.join(TOOLS, "out", "preview"))
    args = p.parse_args()
    os.makedirs(args.out, exist_ok=True)
    program = build(args.main, args.out)
    scenes = [s for s in subprocess.run([program], check=True, capture_output=True, text=True).stdout.split() if args.name in s]
    failed = 0
    for lang in ("de", "en"):
        folder = os.path.join(args.out, lang)
        os.makedirs(folder, exist_ok=True)
        for f in os.listdir(folder):
            if not args.name and f.endswith(".png"):
                os.remove(os.path.join(folder, f))
        for scene in scenes:
            failed += subprocess.run([program, lang, scene, folder]).returncode != 0
        for f in os.listdir(folder):
            if f.endswith(".raw"):
                convert(os.path.join(folder, f))
    print(f"{len(scenes)} Seiten in zwei Sprachen, {failed} Fehler, Bilder in {args.out}")
    sys.exit(bool(failed))


if __name__ == "__main__":
    main()
