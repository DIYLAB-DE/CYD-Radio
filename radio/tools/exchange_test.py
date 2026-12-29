#!/usr/bin/env python3
"""Tests the export and the import of the station list on the computer: known files with the expected answer, and random changes to files, which a second check written in Python has to judge in the same way. Needs gcc."""
import json
import os
import random
import re
import struct
import subprocess
import sys

from preview import FLAGS, ROOT, TOOLS

SLOTS = 70
FORMATS = ["RetroRadioTab5-Sender", "RetroRadio-Crow-Sender", "RetroRadio-Crow10-Sender"]
LIMITS = {"shortName": 23, "name": 63, "url": 255}
FILE_MAX = 65536
RANDOM = 6000  # number of randomly changed files
EMPTY = {"shortName": "", "name": "", "url": "", "preset": False}


def build():
    host = os.path.join(TOOLS, "preview")
    folder = os.path.join(TOOLS, "out")
    program = os.path.join(folder, "exchange_test")
    os.makedirs(folder, exist_ok=True)
    files = [os.path.join(ROOT, "main", f) for f in ("exchange.c", "json.c", "stations.c")] + [os.path.join(host, f) for f in ("flash.c", "exchange_test.c")]
    subprocess.run(["gcc", *FLAGS, "-I", os.path.join(host, "include"), "-I", os.path.join(ROOT, "main"), "-I", host, *files, "-o", program], check=True)
    return program


def run(program, cases):
    """Imports all files one after the other and returns for each the answer and the list exported afterwards."""
    data = b"".join(struct.pack("II", len(c), pieces) + c for c, pieces in cases)
    r = subprocess.run([program], input=data, capture_output=True)
    if r.returncode or b"FEHLER" in r.stdout:
        sys.exit(f"Abbruch: {r.stderr.decode()[-2000:]} {[line for line in r.stdout.splitlines() if b'FEHLER' in line][:3]}")
    out, at, answers = r.stdout, 0, []
    for _ in cases:
        end = out.index(b"\n", at)
        words = out[at:end].decode().split()
        at = end + 1
        end = out.index(b"\n", at)
        size = int(out[at:end])
        at = end + 1
        answers.append((words, out[at:at + size]))
        at += size
    return answers


# A second, independent check

def pairs(items):
    keys = [k for k, _ in items]
    if len(set(keys)) != len(keys):
        raise ValueError
    return dict(items)


def literal(text):
    raise ValueError(text)


def valid_text(s, limit):
    return isinstance(s, str) and len(s.encode("utf-8")) <= limit and not re.search("[\x00-\x1f\x7f]", s)


def judge(data):
    """Returns the 70 entries in the order of their slots, None if the file has to be refused."""
    try:
        if len(data) > FILE_MAX:
            return None
        text = data.decode("utf-8")
        text = text[1:] if text.startswith("\ufeff") else text
        # Numbers are kept as text, only whole ones are allowed
        d = json.loads(text, object_pairs_hook=pairs, parse_int=lambda s: ("number", s), parse_float=literal, parse_constant=literal)
        if set(d) != {"format", "version", "stations"} or d["format"] not in FORMATS or d["version"] != ("number", "1") or len(d["stations"]) != SLOTS:
            return None
        slots = {}
        for e in d["stations"]:
            if set(e) != {"slot", "shortName", "name", "url", "preset"} or e["slot"][0] != "number" or not isinstance(e["preset"], bool):
                return None
            slot = int(e.pop("slot")[1])
            if not 1 <= slot <= SLOTS or slot in slots or not all(valid_text(e[k], n) for k, n in LIMITS.items()):
                return None
            named = e["name"] or e["shortName"]
            if e["url"] and not (named and re.match("https?://.", e["url"])):
                return None
            if not e["url"] and (named or e["preset"]):
                return None
            slots[slot] = e
        return [slots[i + 1] for i in range(SLOTS)]
    except (ValueError, TypeError, AttributeError, KeyError, IndexError, RecursionError):
        return None


# Known files

def sample(seed=1, favourites=12, https=True):
    """A list with umlauts, empty slots, https and texts of the greatest length."""
    r = random.Random(seed)
    entries = []
    for i in range(SLOTS):
        if i % 9 == 4:
            entries.append(dict(EMPTY))
            continue
        e = {"shortName": f"Säge {seed}.{i}", "name": f"Äther ÄÖÜ äöü ß é \u20ac \U0001f4fb \"{i}\" \\ / {seed}", "url": f"{'https' if https and i % 2 else 'http'}://example.com/{i}/{r.randrange(1000)}?ü=%20&a=\"b\"", "preset": False}
        if i % 9 == 1:
            e.update(shortName="k" * 23, name="ä" * 31 + "x", url="http://" + "a" * 248)
        if i % 9 == 2:
            e["shortName"] = ""
        if i % 9 == 3:
            e["name"] = ""
        entries.append(e)
    for i in [i for i in range(SLOTS) if entries[i]["url"]][:favourites]:
        entries[i]["preset"] = True
    return [{"slot": i + 1, **e} for i, e in enumerate(entries)]


def file(stations, fmt=FORMATS[0], version=1, **kw):
    return json.dumps({"format": fmt, "version": version, "stations": stations}, ensure_ascii=kw.pop("ascii", False), **kw).encode("utf-8")


def changed(slot=5, drop=None, **fields):
    s = sample()
    s[slot - 1].update(fields)
    if drop:
        del s[slot - 1][drop]
    return s


def known():
    """Yields a name, the file and the expected beginning of the answer: error, field, slot, entry."""
    good = file(sample())
    for f in FORMATS:
        yield f"Kennung {f}", file(sample(), f), "ok"
    yield "Escapes und Ersatzpaare", file(sample(2), ascii=True), "ok"
    yield "Einrückung und Zeilenenden", file(sample(3), indent=4).replace(b"\n", b"\r\n"), "ok"
    yield "Alle Plätze leer", file([{"slot": i + 1, **EMPTY} for i in range(SLOTS)]), "ok - 0 0 0 0"
    yield "Mehr als zehn Favoriten", file(sample(4, favourites=30)), "ok - 0 0 62 30"
    yield "Plätze in anderer Reihenfolge", file(sample(5)[::-1]), "ok"
    yield "Felder in anderer Reihenfolge", file([dict(reversed(e.items())) for e in sample(6)]), "ok"
    yield "Kennung am Ende", json.dumps({"stations": sample(7), "version": 1, "format": FORMATS[1]}).encode(), "ok"
    yield "Kennzeichen am Dateianfang", b"\xef\xbb\xbf" + good, "ok"
    yield "Größte erlaubte Datei", good + b" " * (FILE_MAX - len(good)), "ok"
    yield "Ein Byte zu groß", good + b" " * (FILE_MAX + 1 - len(good)), "large"
    yield "Leere Datei", b"", "incomplete"
    yield "Nur Leerzeichen", b" \n", "incomplete"
    yield "Bild statt Liste", b"\x89PNG\r\n\x1a\n" + bytes(100), "noList"
    yield "Webseite statt Liste", b"<!DOCTYPE html><html></html>", "noList"
    yield "Fremde Kennung", file(sample(), "Andere-Sender"), "noList"
    yield "Zu lange Kennung", file(sample(), FORMATS[2] + "xxxxxxxxxxxx"), "noList"
    yield "Kennung als Zahl", file(sample(), 1), "value format"
    for v in (2, 0, "x", 10, 1.0):
        yield f"Version {v!r}", file(sample(), version=v), "value version" if v == "x" else "version version"
    yield "Version als Text", file(sample(), version="1"), "value version"
    yield "Fehlende Version", good.replace(b'"version": 1, ', b""), "missing version"
    yield "Zusätzliches Feld in der Datei", good.replace(b'"version": 1, ', b'"version": 1, "date": "x", '), "extra - 0 0"
    yield "Doppeltes Feld in der Datei", good.replace(b'"version": 1, ', b'"version": 1, "version": 1, '), "extra - 0 0"
    yield "Zusätzliches Feld im Eintrag", file(changed(color="rot")), "extra - 5 5"
    yield "Doppeltes Feld im Eintrag", good.replace(b'"slot": 7, ', b'"slot": 7, "slot": 7, '), "extra - 7 7"
    yield "Sehr langes unbekanntes Feld", good.replace(b'"slot": 7, ', b'"slot": 7, "' + b"x" * 5000 + b'": 7, '), "extra - 7 7"
    for f in ("slot", *LIMITS, "preset"):
        yield f"Fehlendes Feld {f}", file(changed(drop=f)), f"missing {f} {0 if f == 'slot' else 5} 5"
    yield "Platz doppelt", file(changed(slot=9, **{})[:8] + [{**sample()[8], "slot": 3}] + sample()[9:]), "twice - 3 9"
    for v in (0, 71, -1, 100, 5.0, 1e3, "5", None, True, [5]):
        yield f"Platz {v!r}", file(sample()[:4] + [{**sample()[4], "slot": v}] + sample()[5:]), "value slot 0 5"
    yield "69 Einträge", file(sample()[:-1]), "count - 0 0"
    yield "71 Einträge", file(sample() + [{**sample()[0], "slot": 70}]), "count - 0 0"
    yield "Keine Einträge", file([]), "count - 0 0"
    yield "Liste als Objekt", good.replace(b'"stations": [', b'"stations": {'), "value stations 0 0"
    for f, n in LIMITS.items():
        start = "http://" if f == "url" else ""
        yield f"{f} mit {n} Byte", file(changed(slot=6, **{f: start + "x" * (n - len(start))})), "ok"
        yield f"{f} mit {n + 1} Byte", file(changed(slot=6, **{f: start + "x" * (n + 1 - len(start))})), f"long {f} 6 6"
        yield f"{f} mit Umlaut über der Grenze", file(changed(slot=6, **{f: start + "x" * (n - 1 - len(start)) + "ä"})), f"long {f} 6 6"
        yield f"{f} mit Umlaut über der Grenze als Escape", file(changed(slot=6, **{f: start + "x" * (n - 1 - len(start)) + "ä"}), ascii=True), f"long {f} 6 6"
        for c in ("\n", "\t", "\0", "\x1f", "\x7f"):
            yield f"{f} mit Steuerzeichen {ord(c)}", file(changed(slot=6, **{f: start + "a" + c + "b"})), f"chars {f} 6 6"
        yield f"{f} als Zahl", file(changed(slot=6, **{f: 5})), f"value {f} 6 6"
        yield f"{f} null", file(changed(slot=6, **{f: None})), f"value {f} 6 6"
    for escapes in (False, True):
        kind = "als Escape" if escapes else "in UTF-8"
        yield f"Kyrillischer Sender {kind}", file(changed(slot=6, shortName="Радио Пример", name="Вечерние песни, новости Примерска"), ascii=escapes), "ok"
        yield f"Kyrillischer Sender über der Grenze {kind}", file(changed(slot=6, name="Вечерние песни и новости Примерска"), ascii=escapes), "long name 6 6"
    raw = file(changed(slot=6, name="MARKE"))
    for name, text in {"rohem Steuerzeichen": b"a\nb", "ungültigem UTF-8": b"a\xc3", "zu langer Form": b"\xc0\xaf", "Ersatzzeichen in UTF-8": b"\xed\xa0\x80", "einzelner erster Hälfte": rb"\ud83d", "einzelner zweiter Hälfte": rb"\udcfb", "zwei ersten Hälften": rb"\ud83d\ud83d", "erster Hälfte vor Text": rb"\ud83dabc", "erster Hälfte vor Escape": rb"\ud83d\n"}.items():
        yield f"Name mit {name}", raw.replace(b"MARKE", text), "chars name 6 6"
    for name, text in {"unbekanntem Escape": rb"\x41", "falscher Ziffer": rb"\u00g1"}.items():
        yield f"Name mit {name}", raw.replace(b"MARKE", text), "damaged - 6 6"
    yield "Ersatzpaar in Großbuchstaben", raw.replace(b"MARKE", rb"\uD83D\uDCFB\u00FC\/"), "ok"
    for u in ("ftp://example.com", "http://", "https://", "example.com", "HTTP://example.com", " http://example.com"):
        yield f"Adresse {u!r}", file(changed(slot=6, url=u)), "address - 6 6"
    yield "Adresse ohne Namen", file(changed(slot=6, name="", shortName="")), "nameless - 6 6"
    yield "Name ohne Adresse", file(changed(slot=6, url="")), "noAddress - 6 6"
    yield "Leerer Platz als Favorit", file(changed(slot=5, preset=True)), "noAddress - 5 5"
    for v in ("true", 1, 0, None):
        yield f"Favorit {v!r}", file(changed(slot=6, preset=v)), "value preset 6 6"
    yield "Etwas hinter dem Ende", good + b"x", "damaged - 0 0"
    yield "Null hinter dem Ende", good + b"\0", "damaged - 0 0"
    yield "Zweite Liste hinter dem Ende", good + good, "damaged - 0 0"
    yield "Komma vor dem Ende", good[:-2] + b",]}", "damaged - 0 0"
    yield "Fehlendes Komma", good.replace(b'}, {"slot": 9,', b'} {"slot": 9,'), "damaged - 0 0"
    yield "Fehlender Doppelpunkt", good.replace(b'"slot": 9,', b'"slot" 9,'), "damaged - 0 9"
    yield "Eintrag ist eine Zahl", good.replace(b'[{"slot": 1,', b'[5, {"slot": 1,'), "damaged - 0 0"
    for cut in (1, 40, 70, 300, len(good) // 2, len(good) - 2, len(good) - 1):
        yield f"Abbruch nach {cut} Byte", good[:cut], "incomplete"


# Random changes

def tokens(data):
    return re.findall(rb'"(?:[^"\\]|\\.)*"|[-+.\w]+|\s+|.', data, re.S)


SPARE = [b"{", b"}", b"[", b"]", b",", b":", b'"', b"\\", b" ", b"\n", b"\0", b"\xc3", b"\xa4", b"\xff", b"1", b"01", b"70", b"71", b"-0", b"1.0", b"1e0", b"true", b"false", b"null", b"NaN", b'"slot"', b'"name"', b'"url"', b'"preset"', b'"shortName"', b'"version"', b'""', b'"http://x"', b'"\\u00e4"', b'"\\ud83d\\udcfb"', b'"\\u0000"', b'"\\ud83d"']


def mutate(r, base):
    """Changes a valid file in one to three places."""
    data = base
    for _ in range(r.choice((1, 1, 2, 3))):
        kind = r.randrange(6)
        if kind == 0:
            at = r.randrange(len(data))
            data = data[:at] + bytes([r.randrange(256)]) + data[at + r.randrange(2):]
        elif kind == 1:
            at = r.randrange(len(data))
            data = data[:at] + data[at + r.randrange(1, 40):]
        else:
            t = tokens(data)
            at = r.randrange(len(t))
            if kind == 2:
                t[at] = r.choice(SPARE)
            elif kind == 3:
                t.insert(at, r.choice(SPARE))
            elif kind == 4:
                del t[at]
            else:
                other = r.randrange(len(t))
                t[at], t[other] = t[other], t[at]
            data = b"".join(t)
    return data


def main():
    program = build()
    failed = 0

    def report(ok, text):
        nonlocal failed
        if not ok:
            failed += 1
            print("FEHLER", text)

    cases = [(name, data, want, pieces) for name, data, want in known() for pieces in (0, 1, 7, 700)]
    previous = None
    for (name, data, want, _), (words, out) in zip(cases, run(program, [(d, p) for _, d, _, p in cases])):
        answer = " ".join(words)
        report((answer + " ").startswith(want + " "), f"{name}: {answer} statt {want}")
        entries = judge(data)
        report((entries is None) == (words[0] != "ok"), f"{name}: Die zweite Prüfung urteilt anders")
        if words[0] != "ok" or entries is None:
            continue
        # The export contains every entry unchanged, and importing it results in the same file
        report(judge(out) == entries, f"{name}: Der Export weicht ab")
        report(json.loads(out)["format"] == FORMATS[0] and json.loads(out)["version"] == 1, f"{name}: Kopf des Exports")
        report([int(w) for w in words[4:6]] == [sum(bool(e["url"]) for e in entries), sum(e["preset"] for e in entries)], f"{name}: Zahl der Sender und Favoriten")
        if previous:
            report([int(w) for w in words[6:]] == [i + 1 for i in range(SLOTS) if entries[i] != previous[i]], f"{name}: geänderte Plätze")
        previous = entries
        (again_words, again), (_, third) = run(program, [(out, 0), (out, 1)])
        report(again_words[0] == "ok" and again == out == third, f"{name}: Der zweite Export ist eine andere Datei")
    print(f"{len(cases)} Prüfungen mit bekannten Dateien")

    r = random.Random(2026)
    bases = [file(sample(1)), file(sample(2), FORMATS[1], ascii=True), file(sample(3), FORMATS[2], separators=(",", ":"))]
    files = [(mutate(r, r.choice(bases)), r.choice((0, 1, 5, 700))) for _ in range(RANDOM)]
    accepted = 0
    for (data, _), (words, out) in zip(files, run(program, files)):
        entries = judge(data)
        accepted += entries is not None
        report((entries is None) == (words[0] != "ok") and (entries is None or judge(out) == entries), f"Zufällige Änderung: {' '.join(words[:4])}, zweite Prüfung {'nimmt an' if entries else 'lehnt ab'}: {data[:60]!r}")
    print(f"{len(files)} zufällig veränderte Dateien, {accepted} davon gültig")
    print(f"{failed} Fehler" if failed else "Alle Prüfungen bestanden")
    sys.exit(bool(failed))


if __name__ == "__main__":
    main()
