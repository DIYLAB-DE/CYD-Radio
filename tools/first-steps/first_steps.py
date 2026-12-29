#!/usr/bin/env python3
# Copyright (C) 2026 DIYLAB-DE
# This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.
"""Makes the illustrated guide for the first steps as a PDF in both languages, written to docs/.

  tools/first-steps/first_steps.py             both languages
  tools/first-steps/first_steps.py --keep DIR  also leaves the pages as HTML with all pictures in DIR

The pictures come from docs/images/. If docs/images/radio.jpg exists, it is shown on the title page in place of the drawing, docs/images/radio-back.jpg next to the notes on how to recognise the board.

Names of keys are never written in the texts: [[BT_FIND]] is TEXT_BT_FIND from radio/main/text.c, [[web.sort]] and [[setup.save]] come from the pages in radio/main/www/, [[flash.button.connect]] from webflasher/texts.js. A leading "en:" or "de:" takes the name in this language in both guides. An unknown name stops the tool.

The same source with the same browser and fonts gives the same bytes, the PDF carries the day from the version in radio/main/board.h as its date. The tool stops if a page is too full, too empty or wider than the paper, and if a file gets too large. Needs Google Chrome, ImageMagick and the font Noto Sans. The environment variable CHROME names another browser of that family.
"""
import argparse
import html
import json
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from urllib.parse import quote

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"
IMAGES = DOCS / "images"
FILES = {"en": "CYD-Radio-First-Steps.pdf", "de": "CYD-Radio-Erste-Schritte.pdf"}
FONT = "Noto Sans"
MAX_SIZE = 2_000_000  # bytes of one PDF
PHOTO_SIZE = 1500  # longer side of a photo in the PDF, in pixels
MIN_FILL = 0.8  # part of a page that has to be used

FLASHER = "https://diylab-de.github.io/CYD-Radio/"
PROJECT = "https://github.com/DIYLAB-DE/CYD-Radio"
PAGES = PROJECT + "/blob/HEAD/"  # always the newest version of the description
SETUP = "http://192.168.4.1"  # page of the radio during the setup of the Wi-Fi

DISPLAY = (320, 240)  # marks on pictures of the display are given in its pixels


def stop(text):
    sys.exit(f"ABBRUCH: {text}")


# ===================================================================
# Names of keys and messages
# ===================================================================

def read_labels():
    """Returns {language: {name: text}} with everything the display, the web interface and the web flasher show."""
    labels = {"de": {}, "en": {}}
    for name, german, english in re.findall(r'\[TEXT_(\w+)\] = \{ "([^"]*)", "([^"]*)" \}', (ROOT / "radio/main/text.c").read_text(encoding="utf-8")):
        labels["de"][name], labels["en"][name] = german, english
    for prefix, path, entry in (("web", "radio/main/www/radio.html", r"(\w+): '((?:[^'\\]|\\.)*)'"), ("setup", "radio/main/www/setup.html", r"(\w+): '((?:[^'\\]|\\.)*)'"), ("flash", "webflasher/texts.js", r'"([\w.]+)": "((?:[^"\\]|\\.)*)"')):
        source = (ROOT / path).read_text(encoding="utf-8")
        for language, part in re.findall(r"^  (de|en): \{(.*?)^  \},?$", source, re.S | re.M):
            for name, text in re.findall(entry, part):
                labels[language].setdefault(f"{prefix}.{name}", re.sub(r"\\(.)", r"\1", text))
    return labels


def read_version():
    return re.search(r'^#define APP_VERSION\s+"([^"]+)"', (ROOT / "radio/main/board.h").read_text(encoding="utf-8"), re.M).group(1)


# ===================================================================
# Drawings
# ===================================================================

YELLOW, DARK, INK, TEAL, RED = "#F2C230", "#0B0E11", "#1A1500", "#6FD0DE", "#C62828"


def svg(width, height, content, name="", label=""):
    role = f'role="img" aria-label="{label}"' if label else 'aria-hidden="true"'
    return f'<svg class="{name}" viewBox="0 0 {width} {height}" xmlns="http://www.w3.org/2000/svg" {role}>{content}</svg>'


def meter(columns, lit, width, dim="#20272D"):
    """The two rows of segments of the level meter. lit gives the number of bright ones per row, the last of them is yellow."""
    step, parts = width / columns, ""
    for row, number in enumerate(lit):
        for i in range(columns):
            colour = dim if i >= number else YELLOW if i == number - 1 else TEAL
            parts += f'<rect x="{i * step:.1f}" y="{row * 24}" width="{step * .72:.1f}" height="18" rx="2" fill="{colour}"/>'
    return svg(width, 42, parts, "meter")


def board(picture, label):
    """The yellow board with a picture of the display. Drill holes and sockets are left out."""
    return svg(860, 560, f'<rect width="860" height="560" rx="26" fill="{YELLOW}"/><rect x="42" y="16" width="726" height="528" rx="10" fill="#E4E9EC"/><rect x="59" y="25" width="680" height="510" rx="4" fill="#000"/><image href="{picture}" x="59" y="25" width="680" height="510"/>', "board", label)


def icon(kind):
    """Small line drawings for the list of what is needed."""
    line = f'fill="none" stroke="{INK}" stroke-width="3.4" stroke-linecap="round" stroke-linejoin="round"'
    shapes = {
        "board": f'<rect x="7" y="15" width="50" height="34" rx="4" fill="{YELLOW}"/><rect x="7" y="15" width="50" height="34" rx="4" {line}/><rect x="15" y="21" width="32" height="22" fill="{DARK}"/><path d="M19 27h14M19 33h9" stroke="{TEAL}" stroke-width="2.6"/>',
        "cable": f'<rect x="8" y="25" width="17" height="14" rx="2" {line}/><path d="M25 32h8c10 0 2-15 12-15h2" {line}/><rect x="47" y="11" width="10" height="12" rx="2" {line}/><path d="M12 30v4M17 30v4" {line}/>',
        "computer": f'<rect x="14" y="14" width="36" height="25" rx="3" {line}/><path d="M7 48h50" {line}/><path d="M23 27l5 4-5 4M32 35h7" {line}/>',
        "wifi": f'<path d="M10 28c13-12 31-12 44 0M18 36c8-7 20-7 28 0M26 44c4-3 8-3 12 0" {line}/><circle cx="32" cy="51" r="2.6" fill="{INK}"/>',
        "speaker": f'<rect x="18" y="8" width="28" height="48" rx="4" {line}/><circle cx="32" cy="39" r="8.5" {line}/><circle cx="32" cy="19" r="3.4" {line}/>',
        "card": f'<path d="M17 10h21l9 9v35H17Z" {line}/><path d="M24 17v7M30 17v7M36 19v5" {line}/>',
    }
    return svg(64, 64, shapes[kind], "icon")


# ===================================================================
# Building blocks of the pages
# ===================================================================

class Book:
    """The guide in one language. Every text is given as a German and an English one, side by side, so both have the same structure."""

    def __init__(self, language, labels, version, folder):
        self.language, self.labels, self.version, self.folder = language, labels, version, folder
        self.pages = []

    def name(self, key):
        """Returns the name of a key exactly as the radio or the page shows it."""
        language, key = (key[:2], key[3:]) if key[2:3] == ":" else (self.language, key)
        if key not in self.labels[language]:
            stop(f"Die Beschriftung {key} gibt es nicht ({language}).")
        return html.escape(self.labels[language][key], quote=False)

    def t(self, german, english):
        """Text in the language of the book. [[NAME]] becomes a key, ((NAME)) a message in bold, **text** bold. A number stays on one line with its unit, a key with the punctuation behind it."""
        text = german if self.language == "de" else english
        text = re.sub(r"\b(?:\d+(?:[.,]\d+)? (?:GHz|GB|kbit/s|Zoll|inch)|(?:Seite|Schritt|page|step) \d+|Wi-Fi|USB-C|CYD-Radio)\b", r'<span class="whole">\g<0></span>', text)
        text = re.sub(r"\[\[(.+?)\]\]([.,:]?)", lambda match: f'<span class="whole"><span class="key">{self.name(match.group(1))}</span>{match.group(2)}</span>', text)
        text = re.sub(r"\(\((.+?)\)\)", lambda match: f"<b>{self.name(match.group(1))}</b>", text)
        return re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", text)

    def plain(self, german, english):
        """Text in the language of the book for an attribute, without any markup."""
        return html.escape(german if self.language == "de" else english)

    def page_link(self, path, german, english, german_anchor="", english_anchor=""):
        """Link to a page of the description in the language of the book."""
        german_page = self.language == "de"
        anchor = german_anchor if german_page else english_anchor
        target = PAGES + (path + ".de.md" if german_page else path + ".md") + (f"#{quote(anchor)}" if anchor else "")
        return f'<a href="{target}">{self.t(german, english)}</a>'

    def shot(self, name, german, english, marks=(), note="", language=None, part=None, size=DISPLAY, kind=""):
        """Picture from docs/images/ with marks.

        german and english describe the picture for people who cannot see it. A mark is (number, x, y) or (number, x, y, frame) with the frame as (left, top, right, bottom), without a number only the frame is drawn. part is (top, height) in pixels of the file, a negative top counts from the bottom. Without a size the marks are in pixels of that part.
        """
        source = IMAGES / f"{name}-{language or self.language}.png"
        width, height = map(int, subprocess.run(["magick", "identify", "-format", "%w %h", source], check=True, capture_output=True, text=True).stdout.split())
        file = source.name
        if part:
            top, height = part[0] if part[0] >= 0 else read_height(source) + part[0], part[1]
            file = f"{source.stem}-{top}.png"
        else:
            top = 0
        subprocess.run(["magick", source, "-crop", f"{width}x{height}+0+{top}", "+repage", "-strip", self.folder / file], check=True)
        wide, high = size or (width, height)
        spots = ""
        for number, x, y, *frame in marks:
            if frame:
                left, upper, right, lower = frame[0]
                spots += f'<i class="frame" style="left:{left / wide:.3%};top:{upper / high:.3%};width:{(right - left) / wide:.3%};height:{(lower - upper) / high:.3%}"></i>'
            if number:
                spots += f'<i class="dot on" style="left:{x / wide:.3%};top:{y / high:.3%}">{number}</i>'
        caption = f"<figcaption>{note}</figcaption>" if note else ""
        return f'<figure class="{kind}"><div class="glass"><img src="{file}" alt="{self.plain(german, english)}">{spots}</div>{caption}</figure>'

    def photo(self, name, german, english, kind):
        """Photo from docs/images/ without its metadata, or an empty text if there is none."""
        source = IMAGES / f"{name}.jpg"
        if not source.exists():
            return ""
        subprocess.run(["magick", source, "-auto-orient", "-resize", f"{PHOTO_SIZE}x{PHOTO_SIZE}>", "-strip", "-quality", "86", self.folder / source.name], check=True)
        return f'<img class="{kind}" src="{source.name}" alt="{self.plain(german, english)}">'

    def drawing(self, name):
        """SVG from docs/images/ as a part of the page, with the font of the guide."""
        text = (IMAGES / f"{name}-{self.language}.svg").read_text(encoding="utf-8")
        return re.sub(r'font-family="[^"]*"', f'font-family="{FONT}"', text, count=1)

    def steps(self, *texts, first=1):
        return '<ol class="steps">' + "".join(f'<li><i class="dot">{number}</i><div>{text}</div></li>' for number, text in enumerate(texts, first)) + "</ol>"

    def note(self, title, text, kind=""):
        return f'<aside class="{kind}"><i class="sign">{"!" if kind else "i"}</i><div><b>{title}</b><br>{text}</div></aside>'

    def title(self, german, english, number=None, below=("", "")):
        tile = f'<i class="number">{number}</i>' if number else ""
        under = f"<p>{self.t(*below)}</p>" if below[0] else ""
        return f"<header>{tile}<div><h1>{self.t(german, english)}</h1>{under}</div></header>"

    def add(self, content, name="", kind=""):
        number = len(self.pages) + 1
        foot = "" if kind else f'<footer><span>CYD-Radio</span><span>{self.t("Erste Schritte", "First steps")} {self.version}</span><span>{number}</span></footer>'
        self.pages.append(f'<section class="{kind}" id="{name}"><div class="body">{content}</div>{foot}</section>')


def read_height(source):
    return int(subprocess.run(["magick", "identify", "-format", "%h", source], check=True, capture_output=True, text=True).stdout)


# ===================================================================
# The pages
# ===================================================================

def cover(b):
    t = b.t
    description = ("Das Radio mit seiner Hauptansicht", "The radio with its main view")
    picture = b.photo("radio", *description, "photo")
    if not picture:
        b.shot("display-main", *description)
        picture = board(f"display-main-{b.language}.png", b.plain(*description))
    b.add(f'''<div class="bar"><span>CYD-Radio</span><span>{b.version}</span></div>
<h1>{t("Erste Schritte", "First steps")}</h1>
<p class="sentence">{t("Vom Cheap Yellow Display zum Internetradio, Schritt für Schritt und mit vielen Bildern", "From the Cheap Yellow Display to an internet radio, step by step and with many pictures")}</p>
<div class="hero">{picture}</div>
<div class="meters">{meter(48, (31, 26), 960)}</div>
<p class="bottom">{t("Für das Board ESP32-2432S028R", "For the board ESP32-2432S028R")}</p>''', "cover", "cover")


def needed(b):
    t = b.t
    things = (
        ("board", t("Das richtige Board", "The right board"), t("ESP32-2432S028R mit 2,8 Zoll großem Display. Mehr dazu unten.", "ESP32-2432S028R with 2.8 inch display. More about it below.")),
        ("cable", t("Ein USB-Datenkabel", "A USB data cable"), t("Viele Ladekabel führen nur Strom, damit geht die Installation nicht.", "Many charging cables only carry power, the installation does not work with them.")),
        ("computer", t("Einen Rechner", "A computer"), t("Nur für die Installation, mit Chrome, Edge oder Firefox. Danach genügt ein USB-Netzteil.", "Only for the installation, with Chrome, Edge or Firefox. After that a USB power supply is enough.")),
        ("wifi", t("WLAN und Handy", "Wi-Fi and a phone"), t("Ein WLAN mit 2,4 GHz und sein Passwort. Mit dem Handy trägst Du es ein.", "A Wi-Fi at 2.4 GHz and its password. You enter it with the phone.")),
        ("speaker", t("Etwas zum Hören", "Something to listen with"), t("Ein Bluetooth-Lautsprecher oder Kopfhörer. Oder ein DAC für die Stereoanlage, siehe Seite 9.", "A Bluetooth speaker or headphones. Or a DAC for the stereo, see page 9.")),
        ("card", t("Eine SD-Karte", "An SD card"), t("Nur wenn Du eigene Musik im Format MP3 spielen willst.", "Only if you want to play your own music as MP3 files.")),
    )
    cards = "".join(f"<div>{icon(kind)}<p><b>{name}</b><br>{text}</p></div>" for kind, name, text in things)
    back = b.photo("radio-back", "Rückseite des Boards mit seiner Nummer", "Back of the board with its number", "back")
    table = f'''<table class="boards">
<tr><td><b>ESP32-2432S028R</b><br>{t("**eine** USB-Buchse (Micro-USB)", "**one** USB socket (micro USB)")}</td><td>{t("Die ursprüngliche Fertigung, meist mit dem Displaybaustein ILI9341. **Nur dieses Board ist getestet.**", "The original version, usually with the display controller ILI9341. **Only this board has been tested.**")}</td></tr>
<tr><td><b>ESP32-2432S028R</b><br>{t("**zwei** USB-Buchsen (Micro-USB und USB-C)", "**two** USB sockets (micro USB and USB-C)")}</td><td>{t("Oft eine spätere Fertigung mit dem Displaybaustein ST7789. Nicht getestet.", "Often a later version with the display controller ST7789. Not tested.")}</td></tr>
<tr><td><b>{t("Eine andere Nummer", "Another number")}</b></td><td>{t("Ein anderes Board der Reihe. Nicht getestet.", "Another board of the series. Not tested.")}</td></tr>
</table>'''
    way = (("install", t("Firmware aufspielen", "Install the firmware"), 3), ("touch", t("Touch und Sprache", "Touch and language"), 4), ("wifi", t("WLAN einrichten", "Set up the Wi-Fi"), 5), ("speaker", t("Lautsprecher verbinden", "Connect the speaker"), 6), ("speaker", t("Sender hören", "Listen to a station"), 6))
    path = "".join(f'<a href="#{target}"><i class="number">{number}</i><b>{text}</b><span>{t("Seite", "Page")} {page}</span></a>' for number, (target, text, page) in enumerate(way, 1))
    b.add(b.title("Das brauchst Du", "What you need", below=("Leg alles bereit, dann geht der Rest in einem Zug", "Have everything at hand, then the rest goes in one go")) + f'''<div class="things">{cards}</div>
<h2>{t("Ist es das richtige Board?", "Is it the right board?")}</h2>
<p>{t("Dreh das Board um. Die Nummer steht auf der Rückseite.", "Turn the board over. The number is printed on the back.")}</p>
<div class="{"withback" if back else ""}">{back}{table}</div>
''' + b.note(t("Ein Hinweis, kein Beweis", "A clue, not proof"), t("Händler nennen den Displaybaustein nicht, und auch die Zahl der USB-Buchsen ist nur ein Hinweis. Mit einem anderen Baustein als dem ILI9341 können die Farben falsch sein, oder es ist gar kein Bild zu sehen.", "Sellers do not name the display controller, and the number of USB sockets is only a clue, too. With another controller than the ILI9341 the colours may be wrong, or there may be no picture at all.") + " " + b.page_link("README", "Mehr auf der Projektseite", "More on the project page"), "warn") + f'''<h2>{t("In fünf Schritten zur Musik", "Five steps to the music")}</h2>
<div class="way">{path}</div>''', "needed")


def install(b):
    t = b.t
    german = b.language == "de"
    select = (1344, 96) if german else (1346, 96)
    connect = (199, 199) if german else (184, 201)
    tick, button = ((129, 688), (311, 963)) if german else ((127, 640), (256, 915))
    top = b.shot("flasher-start", "Kopf des Web-Flashers mit der Auswahl der Sprache", "Top of the web flasher with the choice of the language", [(1, 1186, 96, (1238, 48, 1452, 142))], part=(0, 445), size=None, kind="upper")
    bottom = b.shot("flasher-start", "Unterer Teil mit der Taste zum Verbinden", "Lower part with the button to connect", [(2, 2 * connect[0] - 18, connect[1], (66, connect[1] - 54, 2 * connect[0] - 66, connect[1] + 54))], part=(-320, 320), size=None, kind="lower", note=t("Anfang der Seite und die Taste weiter unten", "Top of the page and the button further down"))
    first = b.shot("flasher-first", "Der Web-Flasher kündigt die erste Installation an", "The web flasher announces the first installation", [(3, tick[0] - 66, tick[1], (tick[0] - 32, tick[1] - 32, tick[0] + 32, tick[1] + 32)), (4, 2 * button[0] - 58, button[1] - 62, (66, button[1] - 54, 2 * button[0] - 66, button[1] + 54))], size=None, note=t("So sieht es bei einem neuen Board aus", "This is what it looks like with a new board"))
    b.add(b.title("Firmware aufspielen", "Install the firmware", 1, ("Einmal am Rechner. Du brauchst nur den Browser, kein weiteres Programm.", "Once, on a computer. You only need the browser, no other program.")) + f'''<div class="address"><span>{t("Öffne am Rechner in Chrome, Edge oder Firefox diese Seite:", "On a computer, open this page in Chrome, Edge or Firefox:")}</span><a href="{FLASHER}">{FLASHER}</a></div>
<div class="side"><div>{top}{bottom}</div>''' + b.steps(
        t("Schließe das Board mit dem USB-Kabel an den Rechner an. Die Sprache der Seite stellst Du oben rechts um.", "Connect the board to the computer with the USB cable. You change the language of the page at the top right."),
        t("Klicke auf [[flash.button.connect]]. Der Browser zeigt ein kleines Fenster mit Anschlüssen. Wähle den des Boards und bestätige. In seinem Namen steht meist **CH340** oder **USB Serial**.", "Click [[flash.button.connect]]. The browser shows a small window with ports. Choose the one of the board and confirm. Its name usually contains **CH340** or **USB Serial**.")) + f'''</div>
<div class="side gap">{first}''' + b.steps(
        t("Setz das Häkchen. Damit erlaubst Du, dass das bisherige Programm auf dem Board gelöscht wird. Erst dann lässt sich die Taste darunter anklicken.", "Tick the box. This allows the present program on the board to be deleted. Only then can you click the button below."),
        t("Klicke auf [[flash.button.first]].", "Click [[flash.button.first]]."),
        t("Lass das Kabel stecken und die Seite offen, bis ((flash.done.title)) erscheint. Das dauert weniger als eine Minute. Danach startet das Radio, weiter geht es mit Schritt 2.", "Leave the cable plugged in and the page open until ((flash.done.title)) appears. This takes less than a minute. Then the radio starts, go on with step 2."), first=3) + "</div>"
          + '<div class="two">' + b.note(t("CYD-Radio ist schon auf dem Board?", "Is CYD-Radio already on the board?"), t("Dann heißt die Taste [[flash.button.update]]. WLAN, Lautsprecher, Sender und Einstellungen bleiben erhalten.", "Then the button is called [[flash.button.update]]. Wi-Fi, speaker, stations and settings are kept."))
          + b.note(t("Das Board fehlt im Fenster?", "The board is missing from the window?"), t("Nimm zuerst ein anderes USB-Kabel. Hilft das nicht, sieh auf Seite 10 nach.", "Try another USB cable first. If that does not help, see page 10."), "warn") + "</div>", "install")


def touch(b):
    t = b.t
    way = (
        ("display-wifi-setup", (250, 22), (268, 2, 318, 42), t("Schließe die Anleitung für das WLAN mit dem Kreuz.", "Close the instructions for the Wi-Fi with the cross.")),
        ("display-main", (256, 184), (267, 194, 318, 238), t("Tippe unten rechts auf die Liste.", "Tap the list at the bottom right.")),
        ("display-stations", (256, 50), (210, 2, 258, 38), t("Tippe oben auf die Schieberegler. Sie öffnen das Menü.", "Tap the sliders at the top. They open the menu.")),
        ("display-menu", (302, 109), (162, 111, 318, 174), t("Tippe auf [[en:SETTINGS]].", "Tap [[en:SETTINGS]].")),
        ("display-settings", (150, 104), (2, 46, 157, 106), t("Tippe auf [[en:LANGUAGE]].", "Tap [[en:LANGUAGE]].")),
        ("display-language", (300, 72), (2, 49, 318, 95), t("Tippe auf ((de:LANGUAGE_NAME)). Fertig.", "Tap ((de:LANGUAGE_NAME)). Done.")),
    )
    pictures = "".join(b.shot(name, f"Schritt {number}", f"Step {number}", [(number, *dot, frame)], note=text, language="en") for number, (name, dot, frame, text) in enumerate(way, 1))
    b.add(b.title("Touch einstellen und Sprache wählen", "Adjust touch and choose language", 2, ("Das Radio startet nach der Installation auf Englisch", "After the installation the radio starts in English")) + '<div class="side even">' + b.shot("display-touch", "Das erste von vier Kreuzen", "The first of four crosses", [("", 0, 0, (6, 6, 40, 42))], language="en") + "<div>" + "<p>" + t("Das Radio zeigt nacheinander **vier Kreuze**. Tippe jedes genau in der Mitte an und halte kurz. Am besten geht das mit einem Stift, der nicht kratzt.", "The radio shows **four crosses** one after the other. Tap exactly on the centre of each one and hold briefly. This works best with a pen that does not scratch.") + "</p>"
          + f'<p>{t("Danach weiß das Radio, wo Dein Finger ist. Das ist nur einmal nötig.", "After that the radio knows where your finger is. This is only necessary once.")}</p>'
          + b.note(t("So tippst Du richtig", "How to tap"), t("Das Display reagiert auf Druck, nicht auf Berührung wie ein Handy. Tippe fest und lass los, dann wirkt die Taste. Wischen gibt es nicht.", "The display reacts to pressure and not to a light touch like a phone. Tap firmly and let go, then the key takes effect. There is no swiping.")) + f'''</div></div>
<h2>{t("Auf Deutsch umstellen", "If you prefer German")}</h2>
<p>{t("Bis zur Umstellung stehen alle Tasten auf Englisch da, wie auf diesen Bildern. Ab Schritt 3 zeigen die Bilder deutsche Tasten.", "If English is fine for you, leave the instructions for the Wi-Fi open and go on with step 3.")}</p>
<div class="three">{pictures}</div>''' + '<div class="two">' + b.note(t("Beispiele auf den Bildern", "Examples in the pictures"), t("Solange das WLAN fehlt, steht in der Hauptansicht noch ((en:NO_WIFI)). Das ändert sich im nächsten Schritt.", "As long as the Wi-Fi is missing, the main view says ((NO_WIFI)). This changes in the next step."))
          + b.note(t("Das Bild steht auf dem Kopf?", "Is the picture upside down?"), t("Tippe unter [[en:SETTINGS]] auf [[en:ROTATE]]. Auf Deutsch heißt die Taste [[ROTATE]].", "Under [[SETTINGS]], tap [[ROTATE]].")) + "</div>", "touch")


def wifi(b):
    t = b.t
    german = b.language == "de"
    phone = b.shot("web-setup", "Seite des Radios am Handy mit den gefundenen Netzen", "Page of the radio on the phone with the networks found", [(3, 700, 363, (78, 312, 702, 416)), (4, 700, 1217 if german else 1205, (78, 1166 if german else 1154, 702, 1268 if german else 1256)), (5, 700, 1450 if german else 1437, (78, 1398 if german else 1386, 702, 1502 if german else 1489))], size=None, note=t("Die Seite am Handy, hier mit erfundenen Netzen", "The page on the phone, here with made-up networks"))
    b.add(b.title("Mit dem WLAN verbinden", "Connect to the Wi-Fi", 3, ("Du brauchst Dein Handy und das WLAN-Passwort, auch das nur einmal", "You need your phone and the Wi-Fi password, again only once")) + f'''<p>{t("Die Anleitung erscheint nach dem Touch von selbst. Hast Du sie geschlossen, öffne das Menü wie im letzten Schritt und tippe auf [[WIFI]] und dann auf [[WIFI_SETUP]].", "The instructions appear by themselves after the touch. If you have closed them, open the menu with the list at the bottom right and the sliders at the top, and tap [[WIFI]] and then [[WIFI_SETUP]].")}</p>
<div class="side phone"><div>''' + b.shot("display-wifi-setup", "Anleitung auf dem Display mit dem Namen des WLANs und der Adresse", "Instructions on the display with the name of the Wi-Fi and the address", [(1, 152, 86), (2, 152, 146)]) + '<div class="space"></div>' + b.steps(
        t("Öffne am Handy die Einstellungen für WLAN und wähle **CYD-Radio**. Es hat kein Passwort. Meldet das Handy, dass es dort kein Internet gibt, bleib trotzdem verbunden.", "On your phone, open the settings for Wi-Fi and choose **CYD-Radio**. It has no password. If the phone complains that it has no internet, stay connected anyway."),
        t(f'Öffne den Browser am Handy und gib oben ein: <a class="big" href="{SETUP}">{SETUP}</a>', f'Open the browser on the phone and type at the top: <a class="big" href="{SETUP}">{SETUP}</a>'),
        t("Tippe in der Liste auf den Namen Deines WLANs.", "Tap the name of your Wi-Fi in the list."),
        t("Gib Dein WLAN-Passwort ein.", "Enter your Wi-Fi password."),
        t("Tippe auf [[setup.save]].", "Tap [[setup.save]].")) + f"</div>{phone}</div>"
          + b.note(t("Geschafft", "Done"), t("Auf dem Display steht ((SETUP_OK)). Stell Dein Handy wieder auf Dein eigenes WLAN um. Klappt es nicht, sagt das Display es, und Du kannst die Angaben am Handy berichtigen.", "The display says ((SETUP_OK)). Switch your phone back to your own Wi-Fi. If it does not work, the display says so, and you can correct the details on the phone."))
          + '<div class="two">' + b.note(t("Dein WLAN fehlt in der Liste?", "Is your Wi-Fi missing from the list?"), t("Das Radio empfängt nur WLAN mit **2,4 GHz**. Schalte es am Router ein, falls dort nur 5 GHz läuft, und tippe auf [[setup.search]].", "The radio only receives Wi-Fi at **2.4 GHz**. Switch it on in the router if only 5 GHz is active there, and tap [[setup.search]]."), "warn")
          + b.note(t("Gut zu wissen", "Good to know"), t("Das WLAN des Radios ist offen. Dein Passwort geht deshalb während der Einrichtung unverschlüsselt durch die Luft, aber nur in diesem Augenblick.", "The Wi-Fi of the radio is open. Your password therefore travels unencrypted during the setup, but only at this moment.")) + "</div>", "wifi")


def speaker(b):
    t = b.t
    pictures = (b.shot("display-menu", "Menü des Radios", "Menu of the radio", [(2, 302, 108, (162, 46, 318, 106))], note=t("Öffne das Menü und tippe auf [[BLUETOOTH]].", "Open the menu and tap [[BLUETOOTH]]."))
                + b.shot("display-bluetooth", "Seite für das Bluetooth-Gerät", "Page for the Bluetooth device", [(3, 150, 184, (2, 194, 157, 238))], note=t("Tippe auf [[BT_FIND]]. Beim ersten Mal steht darüber noch ((BT_NO_DEVICE)).", "Tap [[BT_FIND]]. The first time, it still says ((BT_NO_DEVICE)) above."))
                + b.shot("display-devices", "Liste der gefundenen Geräte", "List of the devices found", [(4, 246, 72, (2, 49, 262, 95))], note=t("Tippe auf Dein Gerät, sobald es erscheint.", "Tap your device as soon as it appears.")))
    b.add(b.title("Lautsprecher verbinden", "Connect the speaker", 4, ("Oder einen Kopfhörer. Das Radio sendet den Ton über Bluetooth.", "Or headphones. The radio sends the sound over Bluetooth.")) + b.steps(
        t("Schalte den Lautsprecher ein und mach ihn **zum Koppeln bereit**. Wie das geht, steht in seiner Anleitung. Er darf dabei nicht mit einem Handy verbunden sein.", "Switch the speaker on and put it into **pairing mode**. Its manual says how. It must not be connected to a phone at that moment."))
          + f'<div class="three">{pictures}</div>' + '<div class="two">' + b.note(t("Etwas Geduld", "A little patience"), t("Die Suche dauert bis zu einer Minute. Danach merkt sich das Radio das Gerät und verbindet sich nach jedem Einschalten von selbst.", "The search takes up to a minute. After that the radio remembers the device and connects by itself every time you switch it on."))
          + b.note(t("Du benutzt einen DAC?", "Do you use a DAC?"), t("Dann überspring diesen Schritt und wähle im Menü [[OUTPUT]] und [[DAC]]. Mehr dazu auf Seite 9.", "Then skip this step and choose [[OUTPUT]] and [[DAC]] in the menu. More about it on page 9.")) + "</div>"
          + b.title("Den ersten Sender hören", "Listen to the first station", 5) + '<div class="three first">' + b.shot("display-stations", "Senderliste", "Station list", [(1, 200, 180, (2, 162, 266, 198))])
          + b.shot("display-main", "Hauptansicht", "Main view", [(2, 213, 190, (162, 194, 265, 238)), (3, 80, 190, (56, 194, 104, 238))])
          + b.note(t("Steht eine gelbe Zeile da?", "Is there a yellow line?"), t("Klappt etwas nicht, erscheint in der Hauptansicht statt des Interpreten eine Meldung in Gelb. Die Zeile darunter sagt, was Du tun kannst.", "If something does not work, a message in yellow appears in the main view in place of the performer. The line below it says what you can do.")) + "</div>" + b.steps(
              t("Geh mit dem Kreuz oben rechts zurück bis zur Senderliste und tippe einen Sender an. Kurz darauf beginnt die Musik. 70 Sender sind schon gespeichert.", "Go back to the station list with the cross at the top right and tap a station. Shortly after that the music begins. 70 stations are already stored."),
              t("Stell die Lautstärke mit **Minus** und **Plus** unten in der Hauptansicht ein. Zuerst steht sie auf 8 von 20.", "Set the volume with **minus** and **plus** at the bottom of the main view. At first it is 8 of 20."),
              t("Das **Quadrat** hält die Musik an, das **Dreieck** startet sie wieder.", "The **square** stops the music, the **triangle** starts it again.")), "speaker")


def operate(b):
    t = b.t
    main = b.shot("display-main", "Hauptansicht mit Nummern an allen Tasten", "Main view with numbers at all keys", [(1, 275, 18), (2, 220, 66), (3, 146, 112), (4, 200, 177), (5, 27, 194), (5, 133, 194), (6, 80, 194), (7, 187, 194), (7, 240, 194), (8, 293, 194)])
    stations = b.shot("display-stations", "Senderliste mit Nummern an allen Tasten", "Station list with numbers at all keys", [(1, 182, 43), (2, 234, 43), (3, 292, 43), (4, 200, 180), (5, 292, 118)])
    menu = b.shot("display-menu", "Menü mit sechs Tasten", "Menu with six keys", [(1, 144, 49), (2, 304, 49), (3, 144, 113), (4, 304, 113), (5, 144, 178), (6, 304, 178)])
    b.add(b.title("Das Radio bedienen", "Using the radio", below=("Drei Ansichten, mehr brauchst Du im Alltag nicht", "Three views, you do not need more in everyday use")) + f'<div class="side main">{main}' + b.steps(
        t("**Stern:** macht den Sender zum Favoriten", "**Star:** makes the station a favourite"),
        t("Interpret und Titel, wenn der Sender sie schickt", "Performer and title, if the station sends them"),
        t("Pegelanzeige: so laut ist der Sender gerade", "Level meter: how loud the station is right now"),
        t("Lautstärke von 0 bis 20", "Volume from 0 to 20"),
        t("**Voriger** und **nächster** Sender", "**Previous** and **next** station"),
        t("**Anhalten** oder **spielen**", "**Stop** or **play**"),
        t("**Leiser** und **lauter**", "Volume **down** and **up**"),
        t("**Liste** aller Sender", "**List** of all stations")) + f'''</div>
<div class="two views"><div><h2>{t("Die Senderliste", "The station list")}</h2>{stations}''' + b.steps(
        t("nur die Favoriten zeigen, noch einmal: alle", "show only the favourites, again: all"),
        t("Menü öffnen", "open the menu"),
        t("zurück zur Hauptansicht", "back to the main view"),
        t("Sender antippen und hören", "tap a station and listen"),
        t("blättern, darunter in die andere Richtung", "turn the page, below it the other way")) + f'''</div><div><h2>{t("Das Menü", "The menu")}</h2>{menu}''' + b.steps(
        t("((OUTPUT)): Bluetooth oder DAC", "((OUTPUT)): Bluetooth or DAC"),
        t("((BLUETOOTH)): Lautsprecher suchen", "((BLUETOOTH)): find a speaker"),
        t("((WIFI)): Empfang, Adresse, neues WLAN", "((WIFI)): reception, address, new Wi-Fi"),
        t("((SETTINGS)): Sprache, Uhr, Helligkeit", "((SETTINGS)): language, clock, brightness"),
        t("((CARD)): eigene Musik", "((CARD)): your own music"),
        t("((INFO)): Version und Verbindungen", "((INFO)): version and connections")) + "</div></div>"
          + b.note(t("Ein- und ausschalten", "Switching on and off"), t("Das Radio hat keinen Schalter, Du ziehst einfach den Stecker. Nach dem Einschalten wartet es mit dem letzten Sender, bis Du auf das **Dreieck** tippst. Es beginnt nicht von selbst zu spielen.", "The radio has no switch, you simply pull the plug. After switching on it waits with the last station until you tap the **triangle**. It does not begin to play by itself.")), "operate")


def card(b):
    t = b.t
    folders = b.shot("display-folders", "Ordner der SD-Karte", "Folders of the SD card", [(1, 209, 100, (224, 82, 262, 118)), (2, 200, 140), (3, 182, 44), (4, 234, 44)])
    player = b.shot("display-player", "SD-Player beim Spielen", "SD player while playing", [(1, 226, 109), (2, 23, 194), (2, 114, 194), (3, 69, 194), (4, 160, 194), (5, 297, 194)])
    b.add(b.title("Eigene Musik von der SD-Karte", "Your own music from the SD card", below=("Spielt auch ohne WLAN", "Also plays without Wi-Fi")) + f"<h2>{t('Karte vorbereiten', 'Prepare the card')}</h2>" + f'''<p>{t("Kopiere Deine **MP3-Dateien** am Rechner auf die Karte, am besten in Ordnern, zum Beispiel einem je Album. Steck die Karte in das Radio, öffne das Menü und tippe auf [[CARD]].", "Copy your **MP3 files** to the card on a computer, preferably in folders, for example one per album. Insert the card into the radio, open the menu and tap [[CARD]].")}</p>'''
          + b.note(t("Die Karte braucht das Format FAT32", "The card needs the format FAT32"), t("Karten bis 32 GB haben es ab Werk meist. Geprüft ist eine Karte mit 32 GB, größere sind nicht geprüft und benutzen meist exFAT, das kann das Radio nicht lesen. Andere Dateien als MP3 übergeht es.", "Cards with up to 32 GB usually have it when they are new. A card with 32 GB has been tested, larger ones have not and usually use exFAT, which the radio cannot read. It ignores all files other than MP3."), "warn")
          + f"<h2>{t('Musik auswählen', 'Choose the music')}</h2>" + f'<div class="side even">{folders}' + b.steps(
              t("**Ganzen Ordner spielen:** Tippe auf das Dreieck neben dem Namen.", "**Play a whole folder:** tap the triangle next to its name."),
              t("**Ordner öffnen:** Tippe auf den Namen. Darin tippst Du einen einzelnen Titel an.", "**Open a folder:** tap its name. Inside, tap a single title."),
              t("**Eine Ebene höher:** der geknickte Pfeil. Er ist grau, wenn es nicht weiter hinauf geht.", "**One level up:** the bent arrow. It is grey if there is nothing above."),
              t("**Menü öffnen**, zum Beispiel für den Rückweg zum Radio.", "**Open the menu**, for example for the way back to the radio.")) + "</div>"
          + f"<h2>{t('Während es spielt', 'While it is playing')}</h2>" + f'<div class="side even">{player}' + b.steps(
              t("**Springen:** Tippe im breiten Balken auf die gewünschte Stelle.", "**Jump:** tap the wide bar at the place you want."),
              t("**Voriger** und **nächster** Titel.", "**Previous** and **next** title."),
              t("**Pause**, danach geht es an derselben Stelle weiter.", "**Pause**, after that it continues at the same place."),
              t("**Zufall:** Leuchtet die Taste gelb, spielt das Radio alle Titel der Karte gemischt, jeden einmal.", "**Shuffle:** if the key is yellow, the radio plays all titles of the card in a random order, each of them once."),
              t("**Ordner** öffnet wieder die Liste der Karte.", "**Folder** opens the list of the card again.")) + "</div>"
          + b.note(t("Zurück zum Radio", "Back to the radio"), t("Solange die Karte gewählt ist, steht im Menü statt [[CARD]] die Taste [[RADIO]]. Sie führt zurück zu den Sendern.", "While the card is selected, the menu shows the key [[RADIO]] in place of [[CARD]]. It leads back to the stations.")), "card")


def web(b):
    t = b.t
    german = b.language == "de"
    tools = ((610, 747), (750, 884), (890, 1054), (1054, 1216)) if german else ((784, 888), (888, 978), (978, 1098), (1098, 1216))
    page = b.shot("web-radio", "Weboberfläche am Rechner", "Web interface on a computer", [(1, 466 if german else 484 + 22, 72), (2, 1140, 108), (3, 222, 294), (4, 1146, 372), (5, 186 if german else 211, 513)] + [(number, right - 12, 530) for number, (_, right) in enumerate(tools, 6)], part=(0, 694), size=None)
    b.add(b.title("Bedienen am Handy oder Rechner", "Using it from a phone or computer", below=("Das Radio hat seine eigene Webseite, eine App ist nicht nötig", "The radio has its own web page, no app is needed")) + f'''<p>{t("Tippe am Radio im Menü auf [[WIFI]]. Dort steht die Adresse, zum Beispiel **http://192.168.1.23**. Gib sie im Browser mit **http://** davor ein. Handy oder Rechner müssen im selben WLAN sein.", "On the radio, tap [[WIFI]] in the menu. It shows the address, for example **http://192.168.1.23**. Enter it in the browser with **http://** in front. The phone or computer has to be in the same Wi-Fi.")}</p>{page}<div class="space"></div>
<div class="columns">''' + b.steps(
        t("**Bereiche:** ((web.radio)), ((web.sound)), ((web.display)) und ((web.system))", "**Areas:** ((web.radio)), ((web.sound)), ((web.display)) and ((web.system))"),
        t("Favorit ein oder aus", "Favourite on or off"),
        t("Zurück, anhalten oder spielen, weiter", "Back, stop or play, next"),
        t("Lautstärke", "Volume"),
        t("Favoriten mit einem Tipp starten", "Start favourites with one tap"),
        t("((web.change)): Name, Adresse und Stern", "((web.change)): name, address and star"),
        t("((web.sort)): Reihenfolge ändern", "((web.sort)): change the order"),
        t("((web.export)): Liste als Datei sichern", "((web.export)): save the list as a file"),
        t("((web.import)): gesicherte Liste laden", "((web.import)): load a saved list")) + "</div>"
          + b.note(t("Kein Passwort", "No password"), t("Jeder in Deinem WLAN kann das Radio über diese Seite bedienen. Mach sie nicht aus dem Internet erreichbar.", "Everyone in your Wi-Fi can operate the radio through this page. Do not make it reachable from the internet."), "warn")
          + f'''<h2>{t("Mit Kabel an die Stereoanlage", "By cable to the stereo")}</h2>
<div class="side dac"><div class="drawing">{b.drawing("dac-wiring")}</div><div><p>{t("Statt Bluetooth geht auch ein **DAC**, ein kleines Modul für den Anschluss an einen Verstärker. Geprüft ist ein Modul mit dem **PCM5102**. Am Board wird nicht gelötet.", "In place of Bluetooth you can use a **DAC**, a small module for the connection to an amplifier. A module with the **PCM5102** has been tested. Nothing is soldered on the board.")}</p>
<p>{t("Zieh zuerst das **USB-Kabel ab** und geh nach der ausführlichen Anleitung vor:", "First **unplug the USB cable** and follow the detailed instructions:")} {b.page_link("docs/INSTALLATION", "DAC anschließen", "Connect a DAC", "dac-anschließen", "connect-a-dac")}</p></div></div>''', "web")


def help_page(b):
    t = b.t
    rows = (
        (t("Das Board fehlt im Fenster des Browsers", "The board is missing from the window of the browser"), t("Nimm ein anderes USB-Kabel, viele führen nur Strom. Hilft das nicht, fehlt am Rechner vielleicht der Treiber für den Baustein CH340.", "Use another USB cable, many only carry power. If that does not help, the computer may lack the driver for the chip CH340.")),
        (t("Die Installation bricht ab", "The installation breaks off"), t("Dem Board schadet das nicht. Steck das Kabel fest ein und klicke auf [[flash.button.retry]].", "This does no harm to the board. Plug the cable in firmly and click [[flash.button.retry]].")),
        (t("Das Display bleibt dunkel", "The display stays dark"), t("Zieh das USB-Kabel ab und steck es wieder ein. Hilft das nicht, wiederhole Schritt 1.", "Unplug the USB cable and plug it in again. If that does not help, repeat step 1.")),
        (t("Falsche Farben oder ein weißes Bild", "Wrong colours or a white picture"), t("Wahrscheinlich hat Dein Board einen anderen Displaybaustein, siehe Seite 2.", "Your board probably has another display controller, see page 2.")),
        (t("Das Radio reagiert neben dem Finger", "The radio reacts next to your finger"), t("Tippe im Menü auf [[SETTINGS]] und [[TOUCH]] und dann noch einmal auf die vier Kreuze.", "In the menu, tap [[SETTINGS]] and [[TOUCH]] and then the four crosses once more.")),
        (t("Der Lautsprecher wird nicht gefunden", "The speaker is not found"), t("Einschalten genügt nicht, er muss zum Koppeln bereit sein. Trenne ihn vorher von Deinem Handy.", "Switching it on is not enough, it has to be in pairing mode. Disconnect it from your phone first.")),
        (t("Es ist nichts zu hören", "There is no sound"), t("Prüfe die Lautstärke am Radio und am Lautsprecher. Sieh im Menü unter [[OUTPUT]] nach, ob der richtige Ausgang gewählt ist.", "Check the volume on the radio and on the speaker. Look in the menu under [[OUTPUT]] whether the right output is chosen.")),
        (t("Der Ton setzt ab und zu aus", "The sound drops out now and then"), t("Stell das Radio näher an Router und Lautsprecher. Sender mit 128 oder 192 kbit/s sind über Bluetooth sicherer als solche mit 320.", "Place the radio closer to the router and the speaker. Over Bluetooth, stations with 128 or 192 kbit/s are safer than those with 320.")),
        (t("((UNPLAYABLE))", "((UNPLAYABLE))"), t("Das Radio spielt nur MP3. Sender, deren Adresse mit https beginnt, spielen nur über den DAC.", "The radio only plays MP3. Stations whose address begins with https only play through the DAC.")),
    )
    table = "".join(f"<tr><td>{what}</td><td>{remedy}</td></tr>" for what, remedy in rows)
    notes = (
        (t("Menü", "Menu"), t("Liste unten rechts, dann Schieberegler oben", "list at the bottom right, then sliders at the top")),
        (t("Zurück", "Back"), t("Kreuz oben rechts", "cross at the top right")),
        (t("Favorit", "Favourite"), t("Stern oben rechts in der Hauptansicht", "star at the top right of the main view")),
        (t("Anderer Lautsprecher", "Another speaker"), t("Menü, ((BLUETOOTH)), ((BT_FIND))", "menu, ((BLUETOOTH)), ((BT_FIND))")),
        (t("Eigene Musik", "Your own music"), t("Menü, ((CARD))", "menu, ((CARD))")),
        (t("Neues WLAN", "New Wi-Fi"), t("Menü, ((WIFI)), ((WIFI_AGAIN))", "menu, ((WIFI)), ((WIFI_AGAIN))")),
        (t("Sprache", "Language"), t("Menü, ((SETTINGS)), ((LANGUAGE))", "menu, ((SETTINGS)), ((LANGUAGE))")),
        (t("Ausschalten", "Switch off"), t("Stecker ziehen", "pull the plug")),
    )
    sheet = "".join(f"<li><b>{what}:</b> {how}</li>" for what, how in notes)
    b.add(b.title("Kleine Hilfe", "A little help", below=("Falls einmal etwas nicht klappt", "In case something does not work")) + f'''<table class="help">{table}</table>
<p class="more">{t("Alle Meldungen und mehr Abhilfe stehen auf der Seite", "All messages and more remedies are on the page")} {b.page_link("docs/TROUBLESHOOTING", "Hilfe", "Troubleshooting")}{t(", alles Weitere in der", ", everything else in the")} {b.page_link("docs/USER-GUIDE", "Bedienung", "User guide")}. {t("Beides findest Du auf der Projektseite:", "You find both on the project page:")} <a href="{PROJECT}">{PROJECT}</a></p>
<div class="sheet"><h2>{t("Spickzettel zum Ausdrucken", "Cheat sheet to print")}</h2><ul>{sheet}</ul>
<p class="line"><b>{t("Adresse des Radios im Browser", "Address of the radio in the browser")}: http://</b><i></i></p>
<p class="line"><b>{t("Mein Lautsprecher", "My speaker")}:</b><i></i></p>
<p class="new">{t("Neue Fassungen installierst Du wie in Schritt 1:", "New versions are installed as in step 1:")} <a href="{FLASHER}">{FLASHER}</a></p></div>''', "help")


CSS = """
@page { size: 210mm 297mm; margin: 0 }
* { box-sizing: border-box; margin: 0; padding: 0 }
html { -webkit-print-color-adjust: exact; print-color-adjust: exact }
body { font: 11pt/1.46 "Noto Sans"; color: #1B2126 }
section { position: relative; width: 210mm; height: 297mm; padding: 15mm 18mm 0; overflow: hidden; break-after: page; background: #fff }
section:last-of-type { break-after: auto }
section:not(.cover)::before { content: ""; position: absolute; left: 0; top: 0; width: 100%; height: 5mm; background: #F2C230 }
a { color: #0B6473; font-weight: 600; text-decoration: underline; text-underline-offset: .5mm; overflow-wrap: anywhere }
footer { position: absolute; left: 18mm; right: 18mm; bottom: 8mm; display: flex; justify-content: space-between; font-size: 8.6pt; color: #55626C; border-top: .35mm solid #D9B02A; padding-top: 1.8mm }
header { display: flex; align-items: center; gap: 4.5mm; margin-bottom: 4.5mm }
header p { font-size: 11.2pt; color: #4B5862; margin: .3mm 0 0 }
h1 { font-size: 21pt; line-height: 1.2; font-weight: 700; color: #11161A }
h2 { font-size: 13pt; line-height: 1.3; font-weight: 700; color: #0B6473; margin: 5mm 0 1.8mm }
p { margin-bottom: 2.4mm }
i { font-style: normal }
b { font-weight: 700 }
.whole { white-space: nowrap }
.number { flex: none; display: inline-flex; align-items: center; justify-content: center; width: 14mm; height: 14mm; border-radius: 2.4mm; background: #F2C230; color: #1A1500; font-size: 22pt; font-weight: 700; line-height: 1 }
.dot { flex: none; display: inline-flex; align-items: center; justify-content: center; width: 5.8mm; height: 5.8mm; border-radius: 50%; background: #C62828; color: #fff; font-size: 9.6pt; line-height: 1; font-weight: 700 }
.dot.on { position: absolute; transform: translate(-50%, -50%); box-shadow: 0 0 0 .5mm #fff }
.frame { position: absolute; border: .7mm solid #C62828; border-radius: 1.4mm; box-shadow: 0 0 0 .35mm #fff, inset 0 0 0 .35mm #fff }
.key { display: inline-block; background: #171C21; color: #fff; font-size: 9.8pt; line-height: 1.3; font-weight: 600; border-radius: 1.2mm; padding: .35mm 1.9mm .45mm; white-space: nowrap }
.steps { list-style: none }
.steps li { display: flex; gap: 2.8mm; margin-bottom: 2.3mm }
.steps li:last-child { margin-bottom: 0 }
.big { display: block; font-size: 13pt }
.glass { position: relative; background: #000; border-radius: 1.8mm }
.glass img { display: block; width: 100%; border-radius: 1.8mm }
figcaption { font-size: 9.8pt; line-height: 1.38; color: #37424B; margin-top: 2mm }
.upper .glass, .upper img { border-radius: 1.8mm 1.8mm 0 0 }
.lower .glass, .lower img { border-radius: 0 0 1.8mm 1.8mm }
.lower .glass { border-top: .9mm dashed #fff; background: #0B0E11 }
.side { display: grid; grid-template-columns: 104mm 1fr; gap: 6.5mm; align-items: start }
.side.even { grid-template-columns: 78mm 1fr }
.first { margin-bottom: 4mm }
.first aside { margin-top: 0 }
.two + header { margin-top: 9mm }
.side.main { grid-template-columns: 108mm 1fr; align-items: center }
.side.main .steps li { margin-bottom: 1.7mm }
.side.phone { grid-template-columns: 1fr 66mm }
.side.dac { grid-template-columns: 100mm 1fr; align-items: center }
.side.gap { margin-top: 4.5mm }
.two { display: grid; grid-template-columns: 1fr 1fr; gap: 0 6mm }
.views { gap: 0 9mm }
.views .glass { margin-bottom: 3mm }
.views .steps li { margin-bottom: 1.2mm }
.three { display: grid; grid-template-columns: 1fr 1fr 1fr; gap: 4mm 5mm }
.steps + .three { margin-top: 4mm }
.columns .steps { columns: 2; column-gap: 7mm }
.columns .steps li { break-inside: avoid; margin-bottom: 1.3mm }
.space { height: 4mm }
aside { display: flex; gap: 2.8mm; background: #EAF6F8; border: .3mm solid #A5D3DB; border-radius: 1.8mm; padding: 2.6mm 3.4mm; margin-top: 4mm; font-size: 10.4pt; line-height: 1.42 }
aside.warn { background: #FDF6DF; border-color: #E2C566 }
.sign { flex: none; display: inline-flex; align-items: center; justify-content: center; width: 5mm; height: 5mm; border-radius: 50%; background: #0B6473; color: #fff; font-size: 9pt; line-height: 1; font-weight: 700; margin-top: .3mm }
.warn .sign { background: #F2C230; color: #1A1500 }
table { border-collapse: collapse; width: 100% }
td { vertical-align: top; padding: 1.9mm 0; border-bottom: .3mm solid #D5DBDF }
.boards td:first-child { width: 66mm; padding-right: 5mm }
.help td { font-size: 10pt; line-height: 1.4; padding: 1.75mm 0 }
.help td:first-child { width: 55mm; padding-right: 5mm; font-weight: 700; color: #0B6473 }
.things { display: grid; grid-template-columns: 1fr 1fr; gap: 3.4mm 6mm }
.things div { display: flex; gap: 3.4mm; align-items: center }
.things p { margin: 0; line-height: 1.38 }
.icon { flex: none; width: 17mm; height: 17mm; background: #F3F5F6; border-radius: 2mm; padding: 1.4mm }
.withback { display: grid; grid-template-columns: 62mm 1fr; gap: 6mm; align-items: center }
.withback .boards td { display: block; width: auto; padding-right: 0 }
.withback .boards td:first-child { border: 0; padding-bottom: 0; width: auto }
.withback .boards td:last-child { padding-top: .4mm }
.back { display: block; width: 100%; max-height: 66mm; object-fit: contain }
.way { display: grid; grid-template-columns: repeat(5, 1fr); gap: 3mm }
.way a { display: flex; flex-direction: column; align-items: center; text-align: center; gap: 1.3mm; text-decoration: none; color: #1B2126; background: #F3F5F6; border-radius: 2mm; padding: 3mm 1.5mm 2.4mm; line-height: 1.3; font-size: 9.8pt }
.way .number { width: 10mm; height: 10mm; font-size: 15pt; border-radius: 1.8mm }
.way a > span { margin-top: auto; color: #4B5862; font-weight: 400; font-size: 9pt }
.address { background: #0B0E11; color: #F4F7F9; border-radius: 1.8mm; padding: 3mm 5mm 3.4mm; margin-bottom: 5mm }
.address span { display: block }
.address a { font-size: 17pt; line-height: 1.35; color: #F2C230 }
.drawing svg { display: block; width: 100% }
.more { margin: 3.5mm 0 0 }
.sheet { border: .6mm dashed #C62828; border-radius: 2.4mm; padding: 4mm 5.5mm; margin-top: 5mm }
.sheet h2 { margin-top: 0 }
.sheet ul { list-style: none; display: grid; grid-template-columns: 1fr 1fr; gap: 1.3mm 7mm; font-size: 10pt; line-height: 1.4 }
.line { display: flex; gap: 2mm; align-items: flex-end; margin: 4.6mm 0 0 }
.line i { flex: 1; border-bottom: .35mm solid #1B2126 }
.new { margin: 4mm 0 0; font-size: 10pt }
.cover { background: #0B0E11; color: #F4F7F9; padding: 0 }
.cover .body { height: 100%; display: flex; flex-direction: column }
.bar { background: #F2C230; color: #1A1500; display: flex; justify-content: space-between; align-items: center; padding: 6mm 18mm; font-size: 24pt; line-height: 1.2; font-weight: 700 }
.bar span:last-child { font-size: 14pt; font-weight: 600 }
.cover h1 { font-size: 46pt; line-height: 1.1; color: #F4F7F9; margin: 15mm 18mm 0 }
.sentence { font-size: 15.5pt; line-height: 1.4; color: #6FD0DE; margin: 4mm 18mm 0; max-width: 150mm }
.hero { flex: 1; min-height: 0; display: flex; align-items: center; justify-content: center; padding: 9mm 18mm }
.board { width: 174mm }
.photo { max-width: 100%; max-height: 100%; border-radius: 2.4mm }
.meters { margin: 0 18mm }
.meter { display: block; width: 100% }
.bottom { margin: 6mm 18mm 13mm; font-size: 12pt; color: #B4BFC7 }
#fit { display: none }
"""

# Measures every page: part of the height that is used, and everything that reaches over the edge, a picture or the footer
MEASURE = """
const mm = document.querySelector('section').offsetWidth / 210, result = [];
for (const page of document.querySelectorAll('section')) {
  const area = page.getBoundingClientRect(), foot = page.querySelector('footer'), end = foot ? foot.getBoundingClientRect().top : area.bottom;
  const over = [];
  let lowest = area.top;
  for (const part of page.querySelectorAll('.body *')) {
    const box = part.getBoundingClientRect();
    if (!box.width) continue;
    lowest = Math.max(lowest, box.bottom);
    if (box.right > area.right - (foot ? 17.5 * mm : -1) || box.left < area.left + (foot ? 17.5 * mm : -1)) over.push(part.className + ' ' + part.textContent.slice(0, 40));
  }
  result.push({ used: (lowest - area.top) / (end - area.top), free: (end - lowest) / mm, over });
}
const missing = [...document.images].filter(image => !image.complete || !image.naturalWidth).map(image => image.getAttribute('src'));
document.getElementById('fit').textContent = JSON.stringify({ pages: result, missing, font: document.fonts.check('12px "Noto Sans"') });
"""


# ===================================================================
# From the pages to the PDF
# ===================================================================

def chrome(folder, *arguments):
    """Runs the browser without a window and returns what it prints."""
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as profile:
        result = subprocess.run([os.environ.get("CHROME", "google-chrome"), "--headless=new", "--no-first-run", "--disable-gpu", "--force-color-profile=srgb", f"--user-data-dir={profile}", *arguments, (folder / "book.html").as_uri()], capture_output=True, timeout=120)
    if result.returncode:
        stop(f"Der Browser meldet einen Fehler:\n{result.stderr.decode('utf-8', 'replace')[-1500:]}")
    return result.stdout.decode("utf-8")


def fix_information(data, date):
    """Replaces name of the browser, date and time in the information of the PDF. The length stays the same, so all positions in the file remain valid."""
    match = re.search(rb"<<(/Title .*?)\n?/Creator \(.*?\)\n/Producer (\(.*?\))\n/CreationDate \(.*?\)\n/ModDate \(.*?\)>>", data, re.S)
    if not match:
        stop("Die Angaben im PDF sehen anders aus als erwartet.")
    fixed = b"<<" + match.group(1) + b"\n/Author (DIYLAB-DE)\n/Creator (first_steps.py)\n/Producer " + match.group(2) + b"\n/CreationDate (" + date + b")\n/ModDate (" + date + b")"
    room = len(match.group()) - len(fixed) - 2
    if room < 0:
        stop("Für die Angaben im PDF ist zu wenig Platz.")
    return data[:match.start()] + fixed + b" " * room + b">>" + data[match.end():]


def make(language, labels, version, folder):
    """Builds the guide in one language and returns (PDF, measured pages)."""
    book = Book(language, labels, version, folder)
    for page in (cover, needed, install, touch, wifi, speaker, operate, card, web, help_page):
        page(book)
    title = "CYD-Radio: " + book.t("Erste Schritte", "First steps")
    text = f'<!doctype html>\n<html lang="{language}"><head><meta charset="utf-8"><title>{title}</title><style>{CSS}</style></head><body>{"".join(book.pages)}<pre id="fit"></pre><script>addEventListener("load", () => {{{MEASURE}}});</script></body></html>\n'
    if unknown := sorted(set(re.findall("[^\\x00-\\x7fäöüÄÖÜß]", re.sub(r"<style>.*?</style>", "", text, flags=re.S)))):
        stop(f"Unerwartete Zeichen im Text: {unknown}")
    (folder / "book.html").write_text(text, encoding="utf-8")
    measured = json.loads(html.unescape(re.search(r'<pre id="fit">(.*?)</pre>', chrome(folder, "--dump-dom"), re.S).group(1)))
    chrome(folder, "--no-pdf-header-footer", "--generate-pdf-document-outline", f"--print-to-pdf={folder / 'book.pdf'}")
    year, month, day = map(int, re.match(r"v(\d+)\.(\d+)\.(\d+)", version).groups())
    return fix_information((folder / "book.pdf").read_bytes(), b"D:20%02d%02d%02d000000Z" % (year, month, day)), measured


def check(language, data, measured, number):
    """Prints how full the pages are and returns everything that is wrong with a book."""
    print(f"{FILES[language]}: {len(data)} Byte, {number} Seiten, unten frei in mm: " + ", ".join(f"{page['free']:.0f}" for page in measured["pages"]))
    problems = [f"Bild fehlt: {name}" for name in measured["missing"]]
    if not measured["font"]:
        problems.append(f"Die Schrift {FONT} fehlt.")
    if len(re.findall(rb"/Type /Page\b", data)) != number:
        problems.append("Das PDF hat eine andere Zahl von Seiten.")
    if len(data) > MAX_SIZE:
        problems.append(f"Die Datei ist größer als {MAX_SIZE} Byte.")
    for index, page in enumerate(measured["pages"], 1):
        if page["free"] < 0 or page["used"] > 1.001:
            problems.append(f"Seite {index} ist um {-page['free']:.1f} mm zu voll.")
        elif page["used"] < MIN_FILL:
            problems.append(f"Seite {index} ist nur zu {page['used']:.0%} gefüllt.")
        problems += [f"Seite {index}, über den Rand: {part}" for part in page["over"]]
    return [f"{language}: {problem}" for problem in problems]


def main():
    parser = argparse.ArgumentParser(description="Kurzanleitung als PDF in beiden Sprachen bauen.")
    parser.add_argument("--keep", type=Path, metavar="DIR", help="Seiten als HTML mit allen Bildern in diesem Ordner ablegen")
    keep = parser.parse_args().keep
    if FONT not in subprocess.run(["fc-list", ":", "family"], capture_output=True, text=True).stdout:
        stop(f"Die Schrift {FONT} ist nicht installiert.")
    labels, version = read_labels(), read_version()
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
        folders = {language: (keep or Path(temporary)).resolve() / language for language in FILES}
        for folder in folders.values():
            folder.mkdir(parents=True, exist_ok=True)
        with ThreadPoolExecutor() as pool:
            books = dict(zip(FILES, pool.map(lambda language: make(language, labels, version, folders[language]), FILES)))
        problems = [problem for language, (data, measured) in books.items() for problem in check(language, data, measured, len(measured["pages"]))]
        for language, (data, _) in books.items():
            if keep or not problems:
                ((folders[language] / FILES[language]) if problems else DOCS / FILES[language]).write_bytes(data)
    if problems:
        stop("\n  ".join(["Nichts nach docs/ geschrieben."] + problems))


if __name__ == "__main__":
    main()
