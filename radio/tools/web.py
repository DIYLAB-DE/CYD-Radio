#!/usr/bin/env python3
"""A simulated radio for the web interface: builds the web server, the controller and the station list of the firmware for the computer and serves the pages in main/www/ with examples.

  tools/web.py                 http://localhost:8080 until Ctrl+C, in English
  tools/web.py --port 8090 --lang de

The page is packed again at every start. "Restart radio" starts the program again with its examples. Needs gcc.
"""
import argparse
import os
import subprocess
import sys

from pack import WWW, pack
from preview import FLAGS, ROOT, SOURCES, TOOLS, WRAPPED

PAGES = ["radio.html", "setup.html"]


def build():
    """Builds the program and returns its path."""
    host, main, folder = os.path.join(TOOLS, "preview"), os.path.join(ROOT, "main"), os.path.join(TOOLS, "out", "web")
    os.makedirs(folder, exist_ok=True)
    program, embedded = os.path.join(folder, "device"), os.path.join(folder, "pages.s")
    with open(embedded, "w", encoding="utf-8") as f:
        for page in PAGES:
            path, symbol = os.path.join(folder, page + ".gz"), "_binary_" + page.replace(".", "_") + "_gz_"
            with open(path, "wb") as packed:
                packed.write(pack(os.path.join(WWW, page)))
            f.write(f'.global {symbol}start\n.global {symbol}end\n.section .rodata\n{symbol}start: .incbin "{path}"\n{symbol}end: .byte 0\n')
        f.write('.section .note.GNU-stack,"",@progbits\n')
    files = [os.path.join(main, f) for f in SOURCES + ["web.c", "exchange.c", "json.c"]] + [os.path.join(host, f) for f in ("card.c", "flash.c", "host.c", "httpd.c", "device.c")] + [embedded]
    subprocess.run(["gcc", *FLAGS, "-I", os.path.join(host, "include"), "-I", main, "-I", host, *files, *(f"-Wl,--wrap={f}" for f in WRAPPED), "-o", program], check=True)
    return program


def start(program, lang, port, **options):
    """Starts the program, it answers "ready" on its standard output."""
    folder = os.path.dirname(program)
    return subprocess.Popen([program, lang, "device", folder], env={**os.environ, "CYD_PORT": str(port)}, stdin=subprocess.PIPE, text=True, **options)


def main():
    p = argparse.ArgumentParser(description="Bildet das Radio für die Weboberfläche nach.")
    p.add_argument("--port", type=int, default=8080)
    p.add_argument("--lang", choices=["de", "en"], default="en")
    args = p.parse_args()
    program = build()
    print(f"http://localhost:{args.port}")
    try:
        while True:
            # Exit code 0 means that the radio is to be restarted
            if start(program, args.lang, args.port).wait() != 0:
                sys.exit("Das Programm ist abgestürzt")
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
