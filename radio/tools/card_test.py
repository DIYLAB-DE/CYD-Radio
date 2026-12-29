#!/usr/bin/env python3
"""Tests the SD card player on the computer: order of names, information in the files, folders, playback in both orders and all errors of the card.

  tools/card_test.py          all tests, once for each size of the MP3 buffer
  tools/card_test.py Liste    only the tests whose name contains this text

Uses the code of the firmware and the file system of ESP-IDF on a card in memory. Needs gcc and an installed ESP-IDF, whose folder is taken from IDF_PATH or from the build.
"""
import json
import os
import resource
import subprocess
import sys

from preview import FLAGS, ROOT, TOOLS

SOURCES = ["utf8.c", "tags.c", "folder.c", "shuffle.c", "player.c"]
TIME_MAX = 60         # seconds per test, a player that never comes to an end is an error as well
MEMORY_MAX = 1 << 30  # bytes per test
BUFFERS = [8, 12, 16]  # sizes of the MP3 buffer in KB, the player must not depend on them


def fatfs():
    """Returns the folder with the source code of FatFs."""
    idf = os.environ.get("IDF_PATH")
    if not idf:
        with open(os.path.join(ROOT, "build", "project_description.json")) as f:
            idf = json.load(f)["idf_path"]
    return os.path.join(idf, "components", "fatfs", "src")


def run(program, wanted, buffer):
    """Runs the tests side by side, each in a process of its own. Returns whether one has failed."""
    print(f"MP3-Puffer {buffer} KB")
    names = [n for n in subprocess.run([program], check=True, capture_output=True, text=True).stdout.splitlines() if wanted in n]
    limit = lambda: resource.setrlimit(resource.RLIMIT_AS, (MEMORY_MAX, MEMORY_MAX))
    tests = [(n, subprocess.Popen([program, n, str(buffer * 1024)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, preexec_fn=limit)) for n in names]
    failed = 0
    for name, test in tests:
        try:
            output = test.communicate(timeout=TIME_MAX)[0]
        except subprocess.TimeoutExpired:
            test.kill()
            output = test.communicate()[0] + "  kommt nicht zum Ende\n"
        failed += test.returncode != 0
        print(f"{name}: {'in Ordnung' if test.returncode == 0 else 'FEHLER ' + str(test.returncode)}\n{output}", end="")
    print(f"{failed} von {len(names)} Tests fehlgeschlagen" if failed else f"Alle {len(names)} Tests bestanden")
    return failed > 0


def main():
    host = os.path.join(TOOLS, "preview")
    card = os.path.join(host, "card")
    folder = os.path.join(TOOLS, "out")
    program = os.path.join(folder, "card_test")
    os.makedirs(folder, exist_ok=True)
    source = fatfs()
    includes = [card, source, os.path.join(host, "include"), os.path.join(ROOT, "main")]
    flags = [*FLAGS, "-D_GNU_SOURCE"]
    own = [os.path.join(ROOT, "main", f) for f in SOURCES] + [os.path.join(card, "card_test.c")]
    foreign = [os.path.join(source, f) for f in ("ff.c", "ffunicode.c")]
    objects, compilers = [], []
    for f in own + foreign:
        objects.append(os.path.join(folder, "card_" + os.path.basename(f)[:-2] + ".o"))
        compilers.append(subprocess.Popen(["gcc", *flags, *(["-w"] if f in foreign else []), *(a for i in includes for a in ("-I", i)), "-c", f, "-o", objects[-1]]))
    if any([c.wait() for c in compilers]):
        sys.exit("Übersetzen fehlgeschlagen")
    subprocess.run(["gcc", *objects, "-o", program], check=True)
    wanted = sys.argv[1] if len(sys.argv) > 1 else ""
    sys.exit(any([run(program, wanted, b) for b in BUFFERS]))


if __name__ == "__main__":
    main()
