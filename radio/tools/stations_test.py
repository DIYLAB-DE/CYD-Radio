#!/usr/bin/env python3
"""Tests the storage of the station list on the computer, including power failures at every stage of writing. Needs gcc."""
import os
import subprocess
import sys

from preview import FLAGS, ROOT, TOOLS


def main():
    host = os.path.join(TOOLS, "preview")
    folder = os.path.join(TOOLS, "out")
    program = os.path.join(folder, "stations_test")
    os.makedirs(folder, exist_ok=True)
    files = [os.path.join(ROOT, "main", "stations.c"), os.path.join(host, "flash.c"), os.path.join(host, "stations_test.c")]
    subprocess.run(["gcc", *FLAGS, "-I", os.path.join(host, "include"), "-I", os.path.join(ROOT, "main"), "-I", host, *files, "-o", program], check=True)
    parts = min(os.cpu_count() or 1, 8)
    runs = [subprocess.Popen([program, str(i), str(parts)], stdout=subprocess.PIPE, text=True) for i in range(parts)]
    for r in runs:
        print(r.communicate()[0], end="")
    failed = sum(r.returncode != 0 for r in runs)
    print(f"{failed} von {parts} Teilen fehlgeschlagen" if failed else "Alle Prüfungen bestanden")
    sys.exit(bool(failed))


if __name__ == "__main__":
    main()
