#!/usr/bin/env python3
"""Compresses the pages of the web interface for the firmware: main/www/*.html becomes main/www/*.html.gz. The packed files are part of the repository, run this after every change to a page.

  tools/pack.py            packs the pages
  tools/pack.py --check    only reports whether the packed files are up to date
"""
import argparse
import glob
import gzip
import os
import sys

WWW = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "main", "www")


def pack(path):
    """Returns a page compressed. Indentation and empty lines are left out, the same page always yields the same bytes."""
    with open(path, encoding="utf-8") as f:
        lines = [line.strip() for line in f]
    text = "\n".join(line for line in lines if line and not line.startswith("// "))
    return gzip.compress(text.encode(), 9, mtime=0)


def main():
    p = argparse.ArgumentParser(description="Packt die Seiten der Weboberfläche.")
    p.add_argument("--check", action="store_true", help="nur prüfen, ob die gepackten Dateien aktuell sind")
    args = p.parse_args()
    outdated = 0
    for path in sorted(glob.glob(os.path.join(WWW, "*.html"))):
        data, packed = pack(path), path + ".gz"
        old = open(packed, "rb").read() if os.path.exists(packed) else b""
        name = os.path.basename(path)
        if gzip.decompress(old or gzip.compress(b"")) == gzip.decompress(data):
            print(f"{name}: aktuell, {len(old)} Byte")
        elif args.check:
            print(f"{name}: veraltet, bitte tools/pack.py aufrufen")
            outdated += 1
        else:
            with open(packed, "wb") as f:
                f.write(data)
            print(f"{name}: {len(data)} Byte")
    sys.exit(outdated > 0)


if __name__ == "__main__":
    main()
