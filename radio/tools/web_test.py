#!/usr/bin/env python3
"""Tests the web server of the firmware on the computer with the simulated radio from web.py: protection, commands, station list, import and export, screenshot, memory limits. The tests run at the same time, each with a radio of its own. Needs gcc."""
import contextlib
import http.client
import io
import json
import multiprocessing
import os
import re
import socket
import struct
import subprocess
import sys
import time

import web

PORT = 0  # of the radio, every test looks for a free one
HOST = "localhost"
SLOTS = 70
GUARD = {"X-CYD-Radio": "1"}
WIDTH, HEIGHT = 320, 240

checks = failed = 0


def check(ok, what):
    global checks, failed
    checks += 1
    if not ok:
        failed += 1
        print("Fehler:", what)


class Radio:
    """The simulated radio."""

    def __init__(self, program, lang="de"):
        self.process = web.start(program, lang, PORT, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)

    def expect(self, start):
        """Returns the next line of the program that begins with a text."""
        while True:
            line = self.process.stdout.readline()
            if not line:
                raise ConnectionError(f"das Programm ist beendet, erwartet war {start!r}")
            if line.startswith(start):
                return line.rstrip("\n")

    def tell(self, line):
        self.process.stdin.write(line + "\n")
        self.process.stdin.flush()
        self.expect(line.split()[0])
        time.sleep(0.5)  # the controller carries it out

    def ask(self, path, body=None, headers=None, method=None):
        """Returns status, header fields and body of an answer."""
        c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=30)
        fields = {"Host": f"{HOST}:{PORT}", **(GUARD if body is not None else {}), **(headers or {})}
        body = body.encode() if isinstance(body, str) else body
        c.request(method or ("GET" if body is None else "POST"), path, body, {k: v for k, v in fields.items() if v is not None})
        r = c.getresponse()
        data = r.read()
        c.close()
        return r.status, r.headers, data

    def json(self, path, body=None, status=200):
        got, _, data = self.ask(path, body)
        check(got == status, f"{path} {body!r:.60}: {got} statt {status}")
        return json.loads(data)

    def do(self, command, status=200):
        return self.json("/api/do", command, status)

    def stop(self):
        self.process.kill()
        self.process.wait()


def raw(data, wait=2):
    """Sends bytes and returns everything the radio answers until it ends the connection or stays silent."""
    s = socket.create_connection(("127.0.0.1", PORT), timeout=wait)
    s.sendall(data)
    answer = b""
    try:
        while piece := s.recv(4096):
            answer += piece
    except (TimeoutError, ConnectionResetError):
        pass
    s.close()
    return answer


def test_pages(r):
    status, fields, page = r.ask("/")
    check(status == 200 and fields["Content-Encoding"] == "gzip" and page[:2] == b"\x1f\x8b", "Seite")
    check("default-src 'none'" in fields["Content-Security-Policy"] and fields["X-Content-Type-Options"] == "nosniff", "Kopfzeilen der Seite")
    status, _, data = r.ask("/", headers={"If-None-Match": fields["ETag"]})
    check(status == 304 and not data, "unveränderte Seite")
    check(r.ask("/gibtesnicht")[0] == 404 and r.ask("/api/statex")[0] == 404 and r.ask("/api")[0] == 404, "unbekannter Pfad")
    check(r.ask("/api/state", method="PUT", body="x")[0] == 405, "andere Methode")


def test_protection(r):
    status, fields, _ = r.ask("/", headers={"Host": "radio.example.com"})
    check(status == 302 and fields["Location"] == "http://192.168.1.23/", "fremder Name leitet um")
    check(r.ask("/api/state", headers={"Host": "radio.example.com"})[0] == 403, "Zustand unter fremdem Namen")
    check(r.ask("/api/state", headers={"Host": "192.168.1.234"})[0] == 403 and r.ask("/api/state", headers={"Host": "192.168.1.2"})[0] == 403, "ähnliche Adresse")
    check(r.ask("/api/state", headers={"Host": "192.168.1.23"})[0] == 200, "eigene Adresse")
    before = r.json("/api/state")["volume"]
    for fields in ({"X-CYD-Radio": None}, {"Origin": "http://example.com"}, {"Origin": "null"}, {"Origin": f"https://{HOST}:{PORT}"}, {"Origin": f"http://{HOST}"}, {"Host": "example.com", "Origin": "http://example.com"}, {"Origin": "http://" + "a" * 1200}):
        check(r.ask("/api/do", f"volume {before + 1}", fields)[0] == 403, f"fremde Seite {str(fields)[:60]}")
    check(r.json("/api/state")["volume"] == before, "Ablehnung ändert nichts")
    check(r.ask("/api/screenshot", headers={"Host": "radio.example.com"})[0] == 403, "Screenshot unter fremdem Namen")
    check(r.ask("/api/do", f"volume {before}", {"Origin": f"http://{HOST}:{PORT}"})[0] == 200, "eigene Seite")
    check(r.ask("/api/do", f"volume {before}", {"Content-Type": "text/plain"})[0] == 200, "ohne Herkunft, ein Programm")


def test_commands(r):
    for wrong in ("", "volume 21", "volume -1", "volumes 3", "station 0", "station 71", "favourite 0 1", "brightness 9", "brightness 101", "language 2", "zone -1", "apply 0", "x" * 480, "step 2", "rotated 2", "shuffle 2", "shuffle -1"):
        check("error" in r.do(wrong, 400), f"Befehl {wrong!r:.30}")
    r.do("zone 99", 409)
    r.do("station 40", 409)
    r.do("favourite 40 1", 409)
    r.do("apply 77", 409)
    check(r.ask("/api/do", "x" * 481)[0] == 413, "zu langer Befehl")
    s = r.do("volume 7")
    check(s["volume"] == 7, "Lautstärke")
    r.do("station 4")
    time.sleep(2.6)
    s = r.json("/api/state")
    check(s["slot"] == 4 and s["state"] == "plays" and s["wanted"] and s["station"] == "Jazz am Abend" and s["rate"] == 128, "Sender spielt")
    check(s["title"].startswith("Beispiel Quartett - "), "Titel")
    # The longest texts a station can send fit into the answer
    edit(r, 4, 0, "", '"' * 63, "http://example.com/4")
    time.sleep(2.6)
    for code, shown in ((34, '"'), (1, " "), (92, "\\")):
        r.tell(f"title {code}")
        check(r.json("/api/state")["title"] == shown * 127, f"Titel aus Zeichen {code}")
    edit(r, 4, 1, "Jazz", "Jazz am Abend", "http://example.com/4")
    check(r.do("step 1")["slot"] == 5 and r.do("step -1")["slot"] == 4, "vor und zurück")
    r.tell("card")
    time.sleep(2.6)
    s = r.json("/api/state")
    check(s["slot"] == 0 and not s["favourite"] and s["state"] == "plays" and s["station"] == "Sommerabend" and s["title"].startswith("Beispiel Quartett - "), "SD-Karte spielt")
    check(s["card"] and not s["shuffle"], "Zufallswiedergabe aus")
    s = r.do("shuffle 1")
    check(s["shuffle"] and s["state"] == "plays" and s["wanted"], "Zufallswiedergabe an, der Titel spielt weiter")
    r.tell("shuffle 0")
    check(not r.json("/api/state")["shuffle"], "am Gerät ausgeschaltet")
    s = r.do("station 4")
    check(s["slot"] == 4 and not s["card"], "von der SD-Karte zurück zum Sender")
    check(not r.do("play 0")["wanted"], "Stopp")
    check(r.do("favourite 5 1") and 5 in r.json("/api/stations")["favourites"], "Favorit")
    check(r.do("favourite 5 0") and 5 not in r.json("/api/stations")["favourites"], "kein Favorit")
    check(r.do("brightness 55")["brightness"] == 55 and r.do("zone 3")["zone"] == 3, "Helligkeit und Zeitzone")
    turned = r.json("/api/state")["rotated"]
    check(r.do(f"rotated {int(turned)}")["rotated"] == turned and r.do(f"rotated {int(not turned)}")["rotated"] != turned, "Bild drehen")
    r.do(f"rotated {int(turned)}")
    zones = r.json("/api/zones")
    check(len(zones) % 2 == 0 and "Mitteleuropa" in zones, "Zeitzonen")
    check(r.do("language 1")["language"] == "en" and "Central Europe" in r.json("/api/zones"), "Sprache über den Browser")
    r.tell("language 0")
    check(r.json("/api/state")["language"] == "de", "Sprache am Gerät")
    r.tell("volume 3")
    check(r.json("/api/state")["volume"] == 3, "Lautstärke am Gerät")
    # The time in the time zone of the radio, nothing while it is unknown
    check(re.fullmatch(r"2026-12-26T\d\d:\d\d:\d\d", r.json("/api/state")["now"]), "Uhrzeit")
    r.do("zone 0")
    first = r.json("/api/state")["now"]
    r.do("zone 3")
    check(first[:13] != r.json("/api/state")["now"][:13], "Uhrzeit der gewählten Zeitzone")
    r.tell("time 0")
    check("now" not in r.json("/api/state"), "unbekannte Uhrzeit")
    r.tell("time 1")
    check("now" in r.json("/api/state"), "Uhrzeit wieder bekannt")
    info = r.json("/api/info")
    check(set(info) == {"version", "address", "mac", "card"} and info["address"] == "192.168.1.23", "Info")


def test_bluetooth(r):
    check(r.do("bluetooth 0")["device"] == "off", "DAC")
    r.do("scan 1", 409)
    check(r.do("bluetooth 1")["device"] != "off", "Bluetooth")
    time.sleep(0.3)
    check(r.do("scan 1")["scanning"], "Suche")
    time.sleep(3.6)
    found = r.json("/api/devices")
    check([d["name"] for d in found] == ["Küche", "Kopfhörer Beispiel"], f"gefundene Geräte: {found}")
    r.json("/api/device", "AA:BB:CC:00:00:09", 409)
    s = r.json("/api/device", found[0]["id"])
    check(s["deviceName"] == "Küche" and s["device"] == "waiting", "Gerät gewählt")
    time.sleep(3.3)
    check(r.json("/api/state")["device"] == "connected", "Gerät verbunden")
    s = r.do("forget")
    check(s["device"] == "none" and s["deviceName"] == "", "Gerät vergessen")


def edit(r, slot, preset, short, name, url, status=200, more=""):
    number = r.json("/api/state")["list"]
    return r.json("/api/edit", "\n".join([str(number), str(slot), str(preset), short, name, url]).encode() + more.encode(), status)


# Over Bluetooth, a station with https is refused at once, one that redirects to https after its answer. Both play through the DAC.
def test_https(r):
    def refused(s):
        return s["state"] == "problem" and not s["wanted"] and s["first"] == "Dieser Sender spielt hier nicht" and s["second"] == "Er spielt nur über den DAC"

    def later():
        time.sleep(2.6)
        return r.json("/api/state")

    edit(r, 4, 1, "Jazz", "Jazz am Abend", "https://example.com/4")
    edit(r, 5, 0, "Rock", "Rock Beispiel", "http://example.com/umleitung")
    r.do("bluetooth 1")
    time.sleep(0.3)
    check(refused(r.do("station 4")), "https über Bluetooth sofort abgelehnt")
    check(refused(later()), "https bleibt abgelehnt")
    check(refused(r.do("play 1")), "auch nach einem neuen Start")
    r.do("language 1")
    s = r.json("/api/state")
    check(s["first"] == "This station cannot be played" and s["second"] == "It only plays through the DAC", "englische Meldung")
    r.do("language 0")
    s = r.do("station 5")
    check(s["wanted"] and s["state"] == "waits", "Umleitung ist vorher nicht bekannt")
    check(refused(later()), "Umleitung auf https abgelehnt")
    s = r.do("bluetooth 0")
    check(not s["wanted"] and s["state"] == "waits", "Meldung endet mit dem Wechsel zum DAC")
    for slot in (4, 5):
        r.do(f"station {slot}")
        check(later()["state"] == "plays", f"Platz {slot} spielt über den DAC")
    r.do("station 4")
    later()
    check(refused(r.do("bluetooth 1")), "Wechsel zu Bluetooth während der Wiedergabe")
    check(r.do("station 6")["wanted"] and later()["state"] == "plays", "http spielt über Bluetooth")
    r.do("station 4")
    edit(r, 4, 1, "Jazz", "Jazz am Abend", "http://example.com/4")
    s = r.json("/api/state")
    check(s["first"] == "Angehalten" and s["state"] == "waits", "Meldung endet mit einer neuen Adresse")
    edit(r, 5, 0, "Rock", "Rock Beispiel", "http://example.com/5")


def test_edit(r):
    edit(r, 30, 1, "Kurz", 'Ümlaut <b>"\\', "http://example.com/ä?a=b&c")
    s = r.json("/api/station?30")
    check(s == {"preset": True, "shortName": "Kurz", "name": 'Ümlaut <b>"\\', "url": "http://example.com/ä?a=b&c"}, "Sender bearbeitet")
    for wrong, error, field in (((30, 0, "", "x", "ftp://a"), "address", ""), ((30, 0, "", "", "http://a"), "nameless", ""), ((30, 0, "", "x", ""), "noAddress", ""), ((30, 0, "k" * 24, "x", "http://a"), "long", "shortName"),
                                ((30, 0, "", "ä" * 32, "http://a"), "long", "name"), ((30, 0, "", "x", "http://" + "a" * 249), "long", "url"), ((30, 0, "", "x\ty", "http://a"), "chars", "name")):
        e = edit(r, *wrong, status=400)
        check(e == {"error": error, "field": field}, f"{error} {field}: {e}")
    edit(r, 30, 0, "", "x", "http://a", 400, "\nzu viel")
    r.json("/api/edit", "1\n2", 400)
    edit(r, 71, 0, "", "x", "http://a", 409)
    edit(r, 0, 0, "", "x", "http://a", 409)
    number = r.json("/api/state")["list"]
    r.json("/api/edit", f"{number - 1}\n30\n0\n\nx\nhttp://a", 409)
    check(r.json("/api/station?30") == s, "nach allen Ablehnungen unverändert")
    edit(r, 30, 0, "n" * 23, "ä" * 31 + "x", "http://" + "a" * 248)
    check(len(r.json("/api/station?30")["url"]) == 255, "längste Texte")
    edit(r, 30, 0, "Радио Пример", "Вечерние песни, новости Примерска", "http://example.com/30")
    s = r.json("/api/station?30")
    check(s["shortName"] == "Радио Пример" and s["name"] == "Вечерние песни, новости Примерска" == r.json("/api/stations")["names"][29], "kyrillischer Sender")
    edit(r, 30, 0, "", "", "")
    check(r.json("/api/station?30") == {"preset": False, "shortName": "", "name": "", "url": ""}, "Platz geleert")
    edit(r, 30, 1, "Kürzel \"3\"", "Mit Kurzname", "http://example.com/30")
    names = r.json("/api/stations")
    check(len(names["short"]) == SLOTS and names["short"][29] == 'Kürzel "3"' and names["names"][29] == "Mit Kurzname" and names["short"][3] == "Jazz", "Kurznamen in der Liste")
    # The longest list: every text is full
    r.tell("long 70")
    names = r.json("/api/stations")
    check(len(names["names"]) == len(names["short"]) == SLOTS and len(names["names"][69].encode()) == 63 and len(names["short"][68]) == 23 and len(names["favourites"]) == 35, "längste Liste")
    r.tell("stations 0")
    names = r.json("/api/stations")
    check(names["names"] == names["short"] == [""] * SLOTS and names["favourites"] == [], "leere Liste")
    r.tell("stations 70")
    edit(r, 30, 0, "", "", "")
    check(all(r.ask("/api/station" + q)[0] == 404 for q in ("", "?", "?0", "?71", "?x", "?-1")), "Platz außerhalb der Liste")
    # An emptied selection moves on to a neighbour and does not start it
    r.do("station 4")
    edit(r, 4, 0, "", "", "")
    s = r.json("/api/state")
    check(s["slot"] == 5 and not s["wanted"], f"gewählter Sender geleert: {s['slot']} {s['wanted']}")
    edit(r, 4, 1, "Jazz", "Jazz am Abend", "http://example.com/4")
    check(r.json("/api/state")["slot"] == 5, "anderer Platz ändert die Auswahl nicht")


def test_order(r):
    before = r.json("/api/stations")
    r.do("station 2")
    order = list(range(SLOTS, 0, -1))
    r.json("/api/order", f"{before['list'] - 1} " + " ".join(map(str, order)), 409)
    for wrong in (order[:-1], order + [1], [0] + order[1:], [71] + order[1:]):
        r.json("/api/order", f"{before['list']} " + " ".join(map(str, wrong)), 400)
    r.json("/api/order", f"{before['list']} " + " ".join(map(str, [1] * SLOTS)), 409)
    check(r.json("/api/stations") == before, "abgelehnte Reihenfolge ändert nichts")
    s = r.json("/api/order", f"{before['list']} " + " ".join(map(str, order)))
    after = r.json("/api/stations")
    check(after["names"] == before["names"][::-1] and after["favourites"] == sorted(SLOTS + 1 - f for f in before["favourites"]), "umgedrehte Liste")
    check(s["slot"] == SLOTS - 1 and s["wanted"], "der gewählte Sender zieht mit um und spielt weiter")
    r.json("/api/order", f"{after['list']} " + " ".join(map(str, order)))
    check(r.json("/api/stations")["names"] == before["names"], "zurückgedreht")


def change(file, slot, **fields):
    data = json.loads(file)
    data["stations"][slot - 1].update(fields)
    return json.dumps(data, ensure_ascii=False).encode()


def test_exchange(r):
    status, fields, file = r.ask("/api/export")
    check(status == 200 and "CYD-Radio.json" in fields["Content-Disposition"], "Export")
    data = json.loads(file)
    check(list(data) == ["format", "version", "stations"] and len(data["stations"]) == SLOTS, "Aufbau der Datei")
    p = r.json("/api/import", file)
    check(p["changed"] == [] and p["stations"] == 25 and p["favourites"] == 4, f"unveränderte Datei: {p}")
    new = change(file, 3, name="Neuer Name \u00e4\U0001F4FB", preset=True)
    p = r.json("/api/import", new)
    check(p["changed"] == [3] and p["favourites"] == 5, f"Vorschau: {p}")
    check(r.ask("/api/export")[2] == file, "eine Vorschau ändert nichts")
    r.do(f"apply {p['id'] - 1}", 409)
    r.do("station 2")
    s = r.do(f"apply {p['id']}")
    check(s["slot"] == 2 and s["wanted"], "der Sender spielt nach dem Import weiter")
    check(r.json("/api/station?3")["name"] == "Neuer Name \u00e4\U0001F4FB", "Import übernommen")
    r.do(f"apply {p['id']}", 409)
    again = r.ask("/api/export")[2]
    check(json.loads(again) == json.loads(new), "Export nach dem Import")
    r.do(f"apply {r.json('/api/import', again)['id']}")
    check(r.ask("/api/export")[2] == again, "Export, Import und erneuter Export sind gleich")

    e = r.json("/api/import", change(file, 7, url="ftp://example.com"), 400)
    check(e["error"] == "address" and e["slot"] == 7, f"Fehler mit Platz und Grund: {e}")
    check(r.json("/api/import", b"", 400)["error"] in ("incomplete", "noList", "damaged"), "leere Datei")
    check(r.json("/api/import", file[:3000], 400)["error"] == "incomplete", "abgeschnittene Datei")
    check(r.json("/api/import", b"\x00" * 60000, 400)["error"] in ("damaged", "noList"), "keine Senderliste")
    check(r.ask("/api/export")[2] == again, "nach allen Ablehnungen unverändert")

    # Another change makes the preview invalid
    p = r.json("/api/import", file)
    edit(r, 31, 0, "", "Dazwischen", "http://example.com/31")
    r.do(f"apply {p['id']}", 409)
    check(r.json("/api/station?31")["name"] == "Dazwischen", "eine Änderung geht einer alten Vorschau vor")
    edit(r, 31, 0, "", "", "")
    p = r.json("/api/import", file)
    r.do(f"discard {p['id']}")
    r.do(f"apply {p['id']}", 409)

    # A file announced as too large, an aborted one and one in tiny pieces
    head = f"POST /api/import HTTP/1.1\r\nHost: {HOST}:{PORT}\r\nX-CYD-Radio: 1\r\nContent-Length: "
    check(b'"large"' in raw(head.encode() + b"65537\r\n\r\n" + b" " * 2000), "zu große Datei")
    check(raw(head.encode() + str(len(file)).encode() + b"\r\n\r\n" + file[:5000]) == b"", "abgebrochene Datei")
    s = socket.create_connection(("127.0.0.1", PORT), timeout=20)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    s.sendall(head.encode() + str(len(file)).encode() + b"\r\n\r\n")
    for i in range(0, len(file), 97):
        s.sendall(file[i:i + 97])
    check(b'"changed":[3]' in s.recv(4096), "Datei in kleinen Stücken")
    s.close()
    check(r.json("/api/stations")["names"][2].startswith("Neuer Name"), "ohne Übernahme unverändert")
    r.do(f"apply {r.json('/api/import', file)['id']}")
    check(r.ask("/api/export")[2] == file, "alte Liste zurückgespielt")


def pixels(data):
    """Unpacks a screenshot into a list of RGB565 values."""
    px, i = [], 0
    while i < len(data):
        n, i = data[i], i + 1
        if n < 128:
            px += struct.unpack_from(f"<{n + 1}H", data, i)
            i += 2 * (n + 1)
        else:
            px += struct.unpack_from("<H", data, i) * (n - 126)
            i += 2
    return px


def shown(r):
    """What the display shows, as RGB565 values."""
    r.tell("shot")
    with open(os.path.join(web.TOOLS, "out", "web", "device.raw"), "rb") as f:
        return list(struct.unpack(f"<{WIDTH * HEIGHT}H", f.read()))


SHOT = f"GET /api/screenshot HTTP/1.1\r\nHost: {HOST}\r\n\r\n".encode()


def test_screenshot(r):
    def same(what):
        status, fields, data = r.ask("/api/screenshot")
        px = pixels(data)
        check(status == 200 and fields["Content-Type"] == "application/octet-stream" and fields["Cache-Control"] == "no-store", f"Kopfzeilen {what}")
        check(len(px) == WIDTH * HEIGHT and px == shown(r), f"{what} stimmt mit dem Display überein")
        return px, len(data)

    r.do("play 0")
    main_view, size = same("Hauptansicht")
    print(f"Hauptansicht: {size} Byte")
    check(len(set(main_view)) > 20 and main_view[0] == 0xEE06, f"oben links ist der gelbe Balken: {main_view[0]:04X}")
    r.tell("page 1")
    check(same("Senderliste")[0] != main_view, "andere Seite, anderes Bild")
    r.tell("page 0")
    check(r.ask("/api/screenshot", method="POST", body="")[0] in (404, 405), "nur zum Lesen")

    # Too little memory: a comprehensible answer after a short wait, an early end of the shortage is waited for
    r.tell("heap 20000")
    start = time.time()
    check(r.json("/api/screenshot", status=503) == {"error": "busy"}, "zu wenig Speicher")
    check(time.time() - start < 4, "Ablehnung kommt bald")
    r.tell("heap 60000")
    check(same("nach dem Speichermangel")[0] == main_view, "Bild nach dem Speichermangel")
    r.tell("display 0")
    check(r.json("/api/screenshot", status=503) == {"error": "display"}, "Display nicht lesbar")
    r.tell("display 1")

    # A browser that goes away in the middle or no longer takes anything. The latter keeps the radio busy for 5 seconds, not until the time limit.
    for what, stay in (("abgebrochen", 0), ("Browser nimmt nichts mehr an", 5)):
        s = socket.socket()
        s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)
        s.connect(("127.0.0.1", PORT))
        s.sendall(SHOT)
        check(s.recv(200).startswith(b"HTTP/1.1 200 "), f"{what}: Beginn")
        time.sleep(stay)
        if not stay:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            s.close()
        start = time.time()
        check(r.do("volume 9")["volume"] == 9, f"{what}: danach bedienbar")
        check(time.time() - start < 2, f"{what}: nach {time.time() - start:.1f} s wieder bedienbar")
        s.close()
    r.do("volume 8")
    check(same("nach den Abbrüchen")[0] == main_view, "Bild nach den Abbrüchen")

    # Ten in one connection, with a command in between
    c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=10)
    for i in range(10):
        c.request("GET", "/api/screenshot", headers={"Host": HOST})
        check(pixels(c.getresponse().read()) == main_view, f"Screenshot {i + 1} in derselben Verbindung")
        c.request("POST", "/api/do", "volume 8", {"Host": HOST, **GUARD})
        check(c.getresponse().read(), "Befehl dazwischen")
    c.close()


def test_slow(r):
    """A browser that takes the screenshot too slowly keeps the radio busy until the time limit at most."""
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)
    s.connect(("127.0.0.1", PORT))
    s.settimeout(3)
    s.sendall(SHOT)
    start, got = time.time(), b""
    try:
        while piece := s.recv(60):
            got += piece
            time.sleep(0.15)
    except (TimeoutError, ConnectionResetError):
        pass
    took = time.time() - start
    s.close()
    check(not got.endswith(b"0\r\n\r\n"), "abgebrochenes Bild ist nicht als vollständig gekennzeichnet")
    check(15 < took < 40, f"Ende nach {took:.0f} s")
    check(r.json("/api/state") is not None, "danach erreichbar")


def test_limits(r):
    # Less free memory than the server needs: it sends nothing and ends the connection after a while
    r.tell("heap 20000")
    start = time.time()
    check(raw(f"GET /api/state HTTP/1.1\r\nHost: {HOST}:{PORT}\r\n\r\n".encode(), 15) == b"", "zu wenig Speicher")
    r.tell("heap 60000")
    check(r.json("/api/state") is not None, f"danach wieder erreichbar, {time.time() - start:.1f} s")
    check(b" 431 " in raw(b"GET / HTTP/1.1\r\nX: " + b"a" * 3000 + b"\r\n\r\n"), "zu lange Kopfzeilen")
    # A browser that keeps connections open does not lock out another one
    idle = [socket.create_connection(("127.0.0.1", PORT)) for _ in range(4)]
    check(r.json("/api/state") is not None, "erreichbar trotz offener Verbindungen")
    for s in idle:
        s.close()
    # Several requests in one connection
    c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=10)
    for path in ("/api/state", "/api/stations", "/api/zones", "/api/export", "/api/screenshot", "/", "/api/info"):
        c.request("GET", path, headers={"Host": HOST})
        answer = c.getresponse()
        check(answer.status == 200 and answer.read(), f"{path} in derselben Verbindung")
    c.close()


def test_wifi(r):
    check(len(r.json("/api/networks")) == 4, "WLAN-Suche")
    for wrong in ("", "\n12345678", "name", "name\n1234567", "n" * 33 + "\n12345678", "name\n" + "p" * 64):
        r.json("/api/wifi", wrong, 400)
    r.json("/api/wifi", "Beispiel-WLAN\nfalsch123")
    check(r.expect("wifi") == "wifi Beispiel-WLAN|falsch123", "Zugangsdaten angekommen")
    check(r.json("/api/state")["join"] == "running", "Versuch läuft")
    time.sleep(3.3)
    check(r.json("/api/state")["join"] == "failed", "Versuch gescheitert")
    r.json("/api/wifi", "Gäste\n")
    check(r.expect("wifi") == "wifi Gäste|", "WLAN ohne Passwort")
    time.sleep(3.3)
    s = r.json("/api/state")
    check(s["join"] == "ok", f"Versuch gelungen: {s}")
    everything = b"".join(r.ask(p)[2] for p in ("/api/state", "/api/info", "/api/stations", "/api/networks", "/api/devices", "/api/export"))
    check(b"falsch123" not in everything, "das Passwort kommt nie zurück")


def test_setup(r):
    r.tell("page 8")  # PAGE_SETUP
    status, _, page = r.ask("/", headers={"Host": "192.168.4.1"})
    check(status == 200 and len(page) < 5000, "Einrichtungsseite")
    status, fields, _ = r.ask("/", headers={"Host": "connectivity.example.com"})
    check(status == 302 and fields["Location"] == "http://192.168.4.1/", "Umleitung in der Einrichtung")
    check(r.ask("/api/state")[0] == 200 and r.ask("/api/networks")[0] == 200, "erlaubt in der Einrichtung")
    check(all(r.ask(p)[0] == 404 for p in ("/api/stations", "/api/export", "/api/info", "/api/devices", "/api/station?1", "/api/screenshot")), "gesperrt in der Einrichtung")
    check(r.ask("/api/import", b"{}")[0] == 404 and r.ask("/api/edit", "x")[0] == 404, "Änderungen in der Einrichtung")
    r.do("volume 1", 400)
    r.do("shuffle 1", 400)
    r.do("restart", 400)
    check(r.do("language 1")["language"] == "en", "Sprache in der Einrichtung")
    r.do("language 0")
    r.json("/api/wifi", "Beispiel-WLAN\nrichtig123")
    r.tell("page 0")
    check(r.ask("/api/stations")[0] == 200, "nach der Einrichtung")


def test_random(r):
    """Requests that no browser sends must neither end the program nor block it."""
    import random
    random.seed(1)
    pieces = [b"GET ", b"POST ", b"/api/do", b"/api/edit", b"/api/order", b"/api/import", b"/api/wifi", b"/", b" HTTP/1.1\r\n", b"Host: localhost\r\n", b"X-CYD-Radio: 1\r\n", b"Content-Length: 5\r\n", b"Content-Length: 99999999999\r\n", b"\r\n", b"\r\n\r\n", b"\xff\x00", b"1 2 3", b"volume 5", b"\n\n\n\n\n\n", b"{\"format\":", b"?", b"%00"]
    for _ in range(300):
        raw(b"".join(random.choice(pieces) for _ in range(random.randint(1, 14))) + b"\r\n\r\n", 0.02)
    check(r.json("/api/state") is not None and r.process.poll() is None, "läuft nach zufälligen Anfragen weiter")


def test_restart(r):
    r.do("restart")
    check(r.process.wait(10) == 0, "Neustart")


TESTS = (test_pages, test_protection, test_commands, test_bluetooth, test_https, test_edit, test_order, test_exchange, test_screenshot, test_slow, test_limits, test_wifi, test_setup, test_random, test_restart)


def run(task):
    """Runs one test, returns its number of checks, of failures and what it has printed."""
    global PORT, checks, failed
    program, number = task
    test = TESTS[number]
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        PORT = s.getsockname()[1]
    checks = failed = 0
    with contextlib.redirect_stdout(io.StringIO()) as printed:
        r = Radio(program)
        try:
            r.expect("ready")
            test(r)
        except (OSError, LookupError, ValueError, struct.error, http.client.HTTPException) as e:
            check(False, f"{test.__name__} abgebrochen: {e!r}")
        finally:
            r.stop()
    return checks, failed, printed.getvalue()


def main():
    program = web.build()
    total = wrong = 0
    with multiprocessing.Pool(len(TESTS)) as pool:
        for test, (count, bad, printed) in zip(TESTS, pool.imap(run, [(program, i) for i in range(len(TESTS))], 1)):
            total, wrong = total + count, wrong + bad
            print(f"{printed}{test.__name__[5:]}: {'fehlgeschlagen' if bad else 'bestanden'}")
    print(f"{total} Prüfungen, {wrong} Fehler")
    sys.exit(wrong > 0)


if __name__ == "__main__":
    main()
