#!/usr/bin/env python3
"""Fetches a screenshot from the display memory of the board and writes it as PNG.

  tools/shot.py                       current page to build/shot.png
  tools/shot.py bild.png              current page to bild.png
  tools/shot.py bild.png "seite menü" send commands first, then fetch the page
Shows the content of the display memory. Inverted colours, swapped red and blue and the actual look on the glass are not visible in it.
Needs pyserial.
"""
import os
import re
import struct
import sys
import time
import zlib

from mon import open_port

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IDLE_S = 5          # give up if nothing arrives for this long
SETTLE_S = 0.7      # time for a page change before the picture is fetched


def read_shot(s):
    """Requests a screenshot and returns width, height and the rows as lists of RGB565 values."""
    s.reset_input_buffer()
    s.write(b"shot\n")
    size, rows, last = None, {}, time.time()
    buf = b""
    while True:
        data = s.read(4096)
        if data:
            last = time.time()
        elif time.time() - last > IDLE_S:
            sys.exit("Keine Antwort vom Board.")
        buf += data
        *lines, buf = buf.split(b"\n")
        for line in (x.decode("utf-8", "replace").strip() for x in lines):
            if line.startswith("SHOT-FEHLER"):
                sys.exit(line)
            if line == "SHOT-ENDE":
                if not size or len(rows) != size[1]:
                    sys.exit(f"Bildschirmfoto unvollständig, {len(rows)} Zeilen erhalten.")
                return size[0], size[1], [rows[y] for y in range(size[1])]
            m = re.fullmatch(r"SHOT (\d+) (\d+)", line)
            if m:
                size = int(m[1]), int(m[2])
                continue
            m = re.fullmatch(r"Z(\d+) (=|(?:[0-9A-F]{6})+)", line)
            if not m or not size:
                continue
            y = int(m[1])
            if m[2] == "=":
                rows[y] = rows.get(y - 1, [])
            else:
                rows[y] = [int(m[2][i:i + 4], 16) for i in range(0, len(m[2]), 6) for _ in range(int(m[2][i + 4:i + 6], 16) + 1)]
            if len(rows[y]) != size[0]:
                sys.exit(f"Zeile {y} ist beschädigt.")


def write_png(path, w, h, rows):
    """Writes an RGB picture with 8 bits per channel."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    raw = bytearray()
    for row in rows:
        raw.append(0)
        for v in row:
            r, g, b = v >> 11, (v >> 5) & 63, v & 31
            raw += bytes((r * 255 // 31, g * 255 // 63, b * 255 // 31))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "shot.png")
    s = open_port()
    for c in sys.argv[2:]:
        s.write((c + "\n").encode())
        time.sleep(SETTLE_S)
    w, h, rows = read_shot(s)
    s.close()
    write_png(path, w, h, rows)
    print(path)


if __name__ == "__main__":
    main()
