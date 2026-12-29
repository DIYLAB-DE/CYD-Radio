#!/usr/bin/env python3
# Copyright (C) 2026 DIYLAB-DE
# This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.
"""Tests of the web flasher without a board: the checks of webflasher.py against a small artificial build, then the page with the simulated board in Chrome and Firefox. A browser that is not installed is skipped.

  tools/webflasher/test_webflasher.py                        everything
  tools/webflasher/test_webflasher.py BuildTest              only webflasher.py
  tools/webflasher/test_webflasher.py PageTest.test_chrome   only the page in Chrome, test_firefox for Firefox

The parts can run at the same time.
"""
import contextlib
import hashlib
import io
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import webflasher  # noqa: E402

VERSION = "v99.1.2"
LAYOUT = [("nvs", 1, 2, 0x9000, 0x17000), ("ota_0", 0, 0x10, 0x20000, 0x1E0000), ("ota_1", 0, 0x11, 0x200000, 0x1E0000), ("stations", 1, 0x80, 0x3E0000, 0x10000), ("otadata", 1, 0, 0x3F0000, 0x2000)]
LANGUAGES = ("de", "en")
BROWSER_LIMIT = 120  # seconds for all cases of a language


def image(content=b"", size=0x400, chip=0, flash=b"\x02\x2f"):
    """Image with one segment and a valid appended SHA-256."""
    body = content + b"\0" * (size - len(content))
    data = bytes([0xE9, 1]) + flash + b"\0" * 8 + struct.pack("<H", chip) + b"\0" * 9 + b"\x01" + struct.pack("<II", 0x3F400020, len(body)) + body
    data += b"\0" * ((len(data) + 16) // 16 * 16 - len(data))
    return data + hashlib.sha256(data).digest()


def program(version=VERSION, project=b"cyd_radio", size=0x9000, **options):
    description = struct.pack("<I12x32s32s", webflasher.APP_DESC_MAGIC, b"abc1234", project)
    return image(description + f"\0{version}\0".encode(), size, **options)


def table(layout=LAYOUT, checksum=True):
    entries = b"".join(struct.pack("<HBBII16sI", 0x50AA, kind, sub, address, size, name.encode(), 0) for name, kind, sub, address, size in layout)
    data = entries + (b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(entries).digest() if checksum else b"")
    return data + b"\xff" * (3072 - len(data))


def csv(layout=LAYOUT):
    return "# Name, Type, SubType, Offset, Size\n" + "".join(f"{name}, {'data' if kind else 'app'}, {sub}, {address:#x}, {size:#X}\n" for name, kind, sub, address, size in layout)


def make_build(root, version=VERSION, partitions=None, size="4MB", **files):
    """Writes an artificial build to root. files replaces boot, table, app or data, None leaves the file out."""
    parts = {"boot": image(), "table": table(), "app": program(version), "data": b"\xff" * 0x2000} | files
    shutil.rmtree(root / "build", ignore_errors=True)
    (root / "build").mkdir()
    (root / "main").mkdir(exist_ok=True)
    (root / "main" / "board.h").write_text(f'#define APP_VERSION "{version}"  ///< version\n', encoding="utf-8")
    (root / "partitions.csv").write_text(partitions or csv(), encoding="utf-8")
    for name, data in parts.items():
        if data is not None:
            (root / "build" / name).write_bytes(data)
    args = {"flash_settings": {"flash_mode": "dio", "flash_size": size, "flash_freq": "80m"}, "extra_esptool_args": {"chip": "esp32"}}
    args |= {key: {"offset": offset, "file": name} for key, offset, name in (("bootloader", "0x1000", "boot"), ("partition-table", "0x8000", "table"), ("app", "0x20000", "app"), ("otadata", "0x3f0000", "data"))}
    (root / "build" / "flasher_args.json").write_text(json.dumps(args), encoding="utf-8")


class TestCase(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.out = self.root / "out"

    def build(self, **options):
        make_build(self.root, **options)
        with contextlib.redirect_stdout(io.StringIO()):
            return webflasher.build(self.root, out=self.out)


class BuildTest(TestCase):
    def test_site_and_release_hold_the_same_bytes(self):
        manifest = self.build()
        site = self.out / "site"
        self.assertEqual(json.loads((site / webflasher.MANIFEST).read_text(encoding="utf-8")), manifest)
        self.assertEqual((manifest["chip"], manifest["flashSize"], manifest["version"]), ("ESP32", 0x400000, VERSION))
        self.assertEqual([(f["name"], f["address"]) for f in manifest["files"]], [("bootloader.bin", 0x1000), ("partitions.bin", 0x8000), ("cyd-radio.bin", 0x20000), ("otadata.bin", 0x3F0000)])
        self.assertEqual([(e["name"], e["address"], e["size"]) for e in manifest["erase"]], [("nvs", 0x9000, 0x17000), ("stations", 0x3E0000, 0x10000)])
        full = (self.out / "release" / f"CYD-Radio-{VERSION}-full.bin").read_bytes()
        rest = bytearray(full)
        for entry in manifest["files"]:
            data = (site / "firmware" / entry["path"]).read_bytes()
            self.assertEqual((len(data), hashlib.sha256(data).hexdigest(), hashlib.md5(data).hexdigest()), (entry["size"], entry["sha256"], entry["md5"]))
            self.assertEqual(full[entry["address"]:entry["address"] + len(data)], data)
            rest[entry["address"]:entry["address"] + len(data)] = b"\xff" * len(data)
        self.assertEqual(rest, b"\xff" * len(rest), "gaps are not empty")
        self.assertEqual(len(full), 0x3F2000, "the image must reach over all areas that are in use")
        self.assertEqual((self.out / "release" / f"CYD-Radio-{VERSION}-update.bin").read_bytes(), program())
        for entry in manifest["erase"]:
            self.assertEqual(entry["md5"], hashlib.md5(b"\xff" * entry["size"]).hexdigest())
        for path in webflasher.PAGE.rglob("*"):
            if path.is_file():
                self.assertEqual((site / path.relative_to(webflasher.PAGE)).read_bytes(), path.read_bytes(), path.name)
        self.assertTrue((site / ".nojekyll").is_file())

    def test_findings_stop_before_anything_is_written(self):
        broken = bytearray(program())
        broken[0x100] ^= 1
        bad_table = bytearray(table())
        bad_table[4] ^= 1
        moved = [LAYOUT[0], ("ota_0", 0, 0x10, 0x30000, 0x1D0000), *LAYOUT[2:]]
        single = [LAYOUT[0], ("factory", 0, 0, 0x20000, 0x1E0000), *LAYOUT[2:]]
        cases = {
            "zuerst radio/tools/idf.sh build": {"app": None},
            "nicht für 4 MB": {"size": "16MB"},
            "Bootloader ist kein ESP-Abbild": {"boot": b"\xaa" * 0x400},
            "Programm ist nicht für den ESP32": {"app": program(chip=9)},
            "Der Kopf nennt andere Flash-Einstellungen": {"boot": image(flash=b"\x02\x20")},
            "Programm: Die angehängte SHA-256": {"app": bytes(broken)},
            "Programm ist unvollständig": {"app": program()[:30]},
            "Die Prüfsumme stimmt nicht": {"table": bytes(bad_table)},
            "Ein Eintrag trägt keine Kennung": {"table": table(checksum=False)},
            "entspricht nicht partitions.csv": {"table": table(moved)},
            "passt nicht in die Partition ota_0": {"table": table(moved), "partitions": csv(moved)},
            "Das Programm passt nicht in die Partition": {"table": table(single), "partitions": csv(single)},
            "Das Programm passt nicht": {"app": program(size=0x1E0000)},
            "Der Anfangszustand von otadata": {"data": b"\xff" * 0x1000 + b"\0" * 0x1000},
            "Der Bootloader reicht in": {"boot": image(size=0x7000)},
            "Eine der Partitionen nvs, stations, otadata fehlt": {"table": table(LAYOUT[:3]), "partitions": csv(LAYOUT[:3])},
            "ist nicht CYD-Radio": {"app": program(project=b"hello_world")},
            f"enthält die Version {VERSION} nicht": {"app": program(version=VERSION + ".1")},
        }
        for text, files in cases.items():
            with self.subTest(text):
                with self.assertRaisesRegex(webflasher.BuildError, text):
                    self.build(**files)
                self.assertFalse(self.out.exists())

    def test_compare(self):
        self.build()
        site = self.out / "site"
        server = self.serve(site)
        copy = self.root / "copy"
        shutil.copytree(site, copy)
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            self.assertEqual(webflasher.compare(server, copy), 0)
            (copy / "core.js").write_text("changed", encoding="utf-8")
            (copy / "new.txt").write_text("missing on the server", encoding="utf-8")
            self.assertEqual(webflasher.compare(server + "/", copy), 2)
        self.assertRegex(output.getvalue(), r"ABWEICHEND\s+core\.js")
        self.assertRegex(output.getvalue(), r"FEHLT .*new\.txt")

    def test_links_lead_to_the_description(self):
        """Every address on the page that names a file of the project must exist here, with its heading."""
        links = re.findall(r'(\$\{DOCS\}|https://github\.com/DIYLAB-DE/CYD-Radio/blob/HEAD/)([^"`#]+\.md)#?([^"`]*)', (webflasher.PAGE / "texts.js").read_text(encoding="utf-8"))
        self.assertEqual(len(links), 7)
        for base, name, anchor in links:
            with self.subTest(name):
                text = (webflasher.ROOT / ("docs" if "DOCS" in base else "") / name).read_text(encoding="utf-8")
                headings = [re.sub(r"[^\w\- ]", "", line.lstrip("# ").lower()).replace(" ", "-") for line in text.splitlines() if line.startswith("#")]
                self.assertTrue(not anchor or anchor in headings, anchor)

    def serve(self, site):
        self.server = webflasher.make_server(0, site)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        return f"http://localhost:{self.server.server_address[1]}"


class PageTest(BuildTest):
    """The page with the simulated board. Inherits build and serve, the tests of BuildTest are switched off."""
    test_site_and_release_hold_the_same_bytes = test_findings_stop_before_anything_is_written = test_compare = test_links_lead_to_the_description = None

    def run_cases(self, command):
        """Runs the cases of both languages at the same time, each in a browser with a profile of its own."""
        if shutil.which(command[0]) is None:
            self.skipTest(f"{command[0]} ist nicht installiert")
        self.build()
        address = self.serve(self.out / "site")
        browsers = []
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
            try:
                for language in LANGUAGES:
                    profile = Path(folder) / language
                    profile.mkdir()
                    browsers.append(subprocess.Popen([part.replace("PROFILE", str(profile)) for part in command] + [f"{address}/_sim/cases.html?{language}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
                end = time.time() + BROWSER_LIMIT
                while len(self.server.results) < len(LANGUAGES) and time.time() < end:
                    time.sleep(0.2)
            finally:
                for browser in browsers:
                    browser.terminate()
                    browser.wait()
        self.assertEqual(sorted(self.server.results), sorted(LANGUAGES), "Der Browser hat kein Ergebnis geschickt.")
        results = [case for language in LANGUAGES for case in self.server.results[language]]
        failed = [f"{case['name']}: {case['error']}" for case in results if case["error"]]
        print(f"\n{command[0]}: {len(results)} Fälle, {len(failed)} Fehler", file=sys.stderr)
        self.assertEqual(failed, [], "\n" + "\n".join(failed))
        self.assertGreater(len(results), 40)

    def test_chrome(self):
        self.run_cases(["google-chrome", "--headless=new", "--no-first-run", "--user-data-dir=PROFILE"])

    def test_firefox(self):
        self.run_cases(["firefox", "--headless", "--no-remote", "--profile", "PROFILE"])


if __name__ == "__main__":
    unittest.main()
