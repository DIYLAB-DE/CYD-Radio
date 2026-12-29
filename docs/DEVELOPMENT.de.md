# Entwicklung

**Language / Sprache: [English](DEVELOPMENT.md) | Deutsch**

[CYD-Radio](../README.de.md) > [Dokumentation](../README.de.md#dokumentation) > Entwicklung

[Voraussetzungen](#voraussetzungen) | [Bauen und flashen](#bauen-und-flashen) | [Aufbau](#aufbau) | [Werkzeuge](#werkzeuge) | [Web-Flasher](#web-flasher) | [Bilder](#bilder-dieser-beschreibung) | [Anleitung als PDF](#bebilderte-anleitung-als-pdf) | [Serielle Konsole](#serielle-konsole) | [Schnittstelle](#schnittstelle-der-weboberfläche) | [Senderliste](#senderliste) | [Screenshot](#screenshot) | [Formatierung](#formatierung)

Diese Seite ist für alle, die die Firmware bauen oder ändern wollen. Warum die Teile so angeordnet sind, erklärt das [Funktionsprinzip](HOW-IT-WORKS.de.md).

> Alle Kommentare im Code sind englisch. Das Log, die serielle Konsole und die Ausgaben der Werkzeuge sind deutsch.

## Voraussetzungen

- **ESP-IDF 5.5.x**, am besten installiert mit dem [Espressif Installation Manager](https://github.com/espressif/idf-im-ui) (EIM). `tools/idf.sh` aktiviert die neueste dort installierte Version 5.5. Bei einer anderen Installation aktivierst Du vorher deren Umgebung (`. ./export.sh` im Ordner des IDF), `tools/idf.sh` benutzt sie dann. Andere Versionen des IDF werden beim Bauen abgelehnt.
- **Für die Werkzeuge:** Python 3 mit `pyserial` und `gcc` für alles, was am Rechner läuft. Die Tests im Browser brauchen zusätzlich Node.js ab Version 22 und Google Chrome, die Bilder dieser Beschreibung und die bebilderte Anleitung außerdem ImageMagick.
- **Unter Linux** muss das Benutzerkonto in der Gruppe `dialout` sein, damit der serielle Anschluss ohne `sudo` erreichbar ist. Der Name der Gruppe ist je nach Distribution verschieden.

Der MP3-Dekoder wird beim ersten Bauen als Komponente nach `managed_components/` geladen. Dafür braucht der Rechner einmal das Internet.

Die Skripte in `tools/` sind für Linux geschrieben und nur dort benutzt worden. Unter Windows und macOS kannst Du `idf.py` direkt in der aktivierten Umgebung des IDF aufrufen.

## Bauen und flashen

Die Firmware liegt im Ordner `radio/`. Alle Befehle auf dieser Seite werden dort aufgerufen. Der [Web-Flasher](#web-flasher) liegt daneben.

```bash
git clone https://github.com/DIYLAB-DE/CYD-Radio.git
```

```bash
cd CYD-Radio/radio
```

```bash
tools/idf.sh build
```

```bash
tools/idf.sh -p /dev/serial/by-id/usb-1a86_USB_Serial-if00-port0 -b 460800 flash
```

`tools/idf.sh` reicht alle Argumente an `idf.py` weiter. Der Pfad im letzten Befehl ist der, unter dem der USB-Wandler CH340 des Boards unter Linux erscheint. Er trägt keine Seriennummer, mehrere solche Boards lassen sich daran also nicht unterscheiden. Schließe dann nur eines an oder nenne den Anschluss direkt, zum Beispiel `/dev/ttyUSB0`.

Nach Änderungen an `sdkconfig.defaults` zuerst die Datei `sdkconfig` löschen, sonst gelten die alten Werte weiter.

Den Flash teilt `partitions.csv` auf:

| Bereich | Adresse | Größe | Inhalt |
|---|---|---:|---|
| Bootloader | `0x1000` | bis 28 KB | startet das Programm |
| Partitionstabelle | `0x8000` | 4 KB | die hier gezeigte Aufteilung |
| `nvs` | `0x9000` | 92 KB | WLAN, Kopplung, Einstellungen |
| `ota_0` | `0x20000` | 1.920 KB | das Programm, derzeit rund 1.790 KB |
| `ota_1` | `0x200000` | 1.920 KB | für das nächste Programm bei einem Update vorgesehen, noch nicht benutzt |
| `stations` | `0x3E0000` | 64 KB | Senderliste, zwei Plätze mit je 32 KB |
| `otadata` | `0x3F0000` | 8 KB | sagt, welches der beiden Programme startet |

`flash` schreibt Bootloader, Partitionstabelle, `otadata` und Programm. Die Bereiche `nvs` und `stations` bleiben, wie sie sind.

Im Programmbereich sind noch rund 7 % frei. Wer etwas ergänzt, sollte auf die Größe achten, die am Ende des Bauens angezeigt wird.

## Aufbau

| Datei in `main/` | Aufgabe |
|---|---|
| `main.c` | Reihenfolge beim Start |
| `app.c` | Steuerung: Regeln für Wiedergabe, Ausgabe und gespeicherte Werte |
| `ui.c` | Task der Steuerung: Aufträge, Touch und Zeichnen |
| `radio.c` | Wiedergabe: Netz-Task, Dekoder-Task und Puffer |
| `stream.c` | empfängt einen Sender, nimmt Titel und Verpackung heraus |
| `decoder.c` | MP3-Dekoder Helix, Lautstärke, Umrechnung der Abtastrate |
| `player.c`, `folder.c` | SD-Player: Titel, Ordner, nächster Titel, Springen |
| `tags.c`, `shuffle.c` | Angaben in MP3-Dateien, berechnete Zufallsfolge |
| `sdcard.c` | bindet die Karte ein und prüft sie |
| `audio_out.c` | Auswahl der Ausgabe, Treiber für den DAC |
| `bt_audio.c` | Bluetooth-Quelle, Gerätesuche, Tasten und Lautstärke des Geräts |
| `net.c`, `wallclock.c` | WLAN und seine Einrichtung, Uhrzeit und Zeitzonen |
| `web.c`, `www/radio.html`, `www/setup.html` | Webserver und seine beiden Seiten |
| `stations.c`, `exchange.c`, `json.c` | Senderliste im Flash, Export und Import |
| `view.c`, `view_card.c`, `pages.c` | Hauptansicht, SD-Player und Listen, alle übrigen Seiten |
| `gfx.c`, `fonts.c`, `lcd.c`, `touch.c` | Zeichnen, Schriften, Treiber für Display und Touch |
| `text.c`, `utf8.c` | Texte in Deutsch und Englisch, sicheres Kürzen von Texten |
| `settings.c` | alle gespeicherten Werte außer der Senderliste |
| `board.c`, `board.h` | Pins und Unterschiede zwischen Boards, Name und Version |
| `console.c`, `stats.c` | serielle Konsole, Messwerte |

Alle Bedienwege (Touch, Weboberfläche, Konsole, Tasten am Lautsprecher) schicken der Steuerung Aufträge. Nur ihr Task ändert den Zustand.

Der Weg des Tons: `radio.c` empfängt den Sender oder liest die Karte in einem Task und füllt den Puffer für MP3-Daten. Ein zweiter Task dekodiert daraus, rechnet auf 44,1 kHz Stereo um und füllt den Tonpuffer. Von dort holt sich die Ausgabe den Ton in ihrem eigenen Takt. Die Funktion, die ihn an den Bluetooth-Stack liefert, darf nie blockieren.

### Texte und Sprachen

Jeder Text, den man auf dem Display sieht, steht in `text.c`, mit einem Schlüssel und dem deutschen und englischen Wortlaut. Die Weboberfläche hat ihr eigenes Wörterbuch in `www/radio.html` und `www/setup.html`, mit denselben Schlüsseln in beiden Sprachen. `tools/preview.py` prüft, ob die Texte in ihre Felder passen, und zeichnet jede Seite in beiden Sprachen.

Nach einer Änderung an einer Seite der Weboberfläche muss `tools/pack.py` sie neu packen. Die gepackten Dateien gehören zum Quellcode.

### Speicher

Ohne PSRAM ist der Arbeitsspeicher der Engpass. Die wichtigsten Einstellungen sind in `sdkconfig.defaults` kommentiert (kein Bluetooth Low Energy, kleine WLAN-Puffer) und am Anfang von `radio.c` (Größen der Puffer). Selten benutzte Texte und Listen liegen mit `RTC_SLOW_ATTR` im langsamen RTC-Speicher. Gemessene Werte stehen im [Funktionsprinzip](HOW-IT-WORKS.de.md#messwerte).

Wer hier etwas ändert, sollte die Befehle `s` und `t` der Konsole vorher und nachher vergleichen, angehalten und beim Spielen.

## Werkzeuge

| Aufruf | Zweck |
|---|---|
| `tools/idf.sh ...` | aktiviert die Umgebung des IDF und ruft `idf.py` auf |
| `tools/mon.py 5` | liest den seriellen Anschluss 5 Sekunden lang, ohne das Board neu zu starten |
| `tools/mon.py 4 s "sender 3" t` | schickt Befehle an die Konsole und liest danach 4 Sekunden |
| `tools/shot.py picture.png` | holt ein Bild des Displays über den seriellen Anschluss |
| `tools/preview.py` | zeichnet alle Seiten des Displays am Rechner (`tools/out/preview/`) und prüft sie |
| `tools/web.py` | ein nachgebildetes Radio für die Weboberfläche unter `http://localhost:8080` |
| `tools/web_test.py` | prüft den Webserver der Firmware am Rechner |
| `tools/web_browser.mjs` | bedient die Weboberfläche in einem echten Browser und nimmt Bilder auf (`tools/out/web/pictures/`) |
| `tools/stations_test.py` | prüft das Speichern der Senderliste, auch mit Stromausfall an jeder Stelle |
| `tools/exchange_test.py` | prüft Export und Import, auch mit zufälligen Änderungen an den Dateien |
| `tools/card_test.py` | prüft den SD-Player mit einer Karte im Speicher und allen ihren Fehlern |
| `tools/pack.py` | packt die Seiten der Weboberfläche, `--check` vergleicht nur |
| `tools/docs_pictures.py` | erzeugt die Bilder dieser Beschreibung neu |
| `tools/mkfont.py` | erzeugt Schriften und Symbole neu, die Symbole kommen aus `tools/icons.py` |

Die Prüfungen und die Vorschau benutzen den Code der Firmware und ersetzen nur die Hardware und das IDF. Sie brauchen kein Board. `tools/card_test.py` benutzt außerdem das Dateisystem des installierten IDF.

`tools/mon.py` und `tools/shot.py` finden das Board selbst. Mit der Umgebungsvariablen `CYD_PORT` wählst Du einen anderen Anschluss:

```bash
CYD_PORT=/dev/ttyUSB0 tools/mon.py 4 s
```

### Web-Flasher

Die Webseite, die die Firmware aus dem Browser installiert, gehört nicht zur Firmware. Seite und Werkzeug liegen im Hauptordner des Projekts neben `radio/`:

| Ordner oder Aufruf | Zweck |
|---|---|
| `../webflasher/` | die Seite, die Bibliothek [esptool-js](https://github.com/espressif/esptool-js) liegt unverändert bei |
| `../tools/webflasher/webflasher.py build` | prüft den letzten Build und stellt die Seite und die Dateien für das Release zusammen |
| `../tools/webflasher/webflasher.py serve` | liefert die Seite am eigenen Rechner aus, auch mit einem nachgebildeten Board |
| `../tools/webflasher/webflasher.py compare ADDRESS` | vergleicht eine veröffentlichte Seite mit der eigenen |
| `../tools/webflasher/test_webflasher.py` | prüft Werkzeug und Seite mit einem nachgebildeten Board, in Chrome und Firefox, soweit installiert |
| `../tools/webflasher/pictures.py` | erzeugt die Bilder der Seite, auch `tools/docs_pictures.py` ruft es auf |

`build` schreibt nach `tools/webflasher/out/`: die fertige Seite nach `site`, die Dateien `CYD-Radio-<version>-full.bin` und `CYD-Radio-<version>-update.bin` nach `release`. Beide enthalten genau die Bytes, die auch die Seite schreibt. Danach zeigt `serve` die Seite unter `http://localhost:8642/`, dort schreibt sie auf ein angeschlossenes Board. Unter `http://localhost:8642/_sim/` läuft dieselbe Seite mit einem nachgebildeten Board.

Ein Update erkennt die Seite an der Partitionstabelle. Stimmt deren Prüfsumme auf dem Board mit der eigenen überein, schreibt die Seite das Programm nach `ota_0` und setzt danach `otadata` in den Anfangszustand zurück, damit das Board dieses Programm startet und nicht eines in `ota_1`. In jedem anderen Fall leert sie `nvs` und `stations` und schreibt Bootloader, Programm, `otadata` und ganz zuletzt die Partitionstabelle. So gilt ein abgebrochener Versuch beim nächsten Mal wieder als erste Installation. Eine Änderung an `partitions.csv` macht aus jedem Update eine erste Installation.

## Bilder dieser Beschreibung

Ein Befehl erzeugt alle Bilder des Displays, der Weboberfläche und des Web-Flashers in beiden Sprachen und schreibt sie nach `docs/images/`. Das dauert rund eine Minute:

```bash
tools/docs_pictures.py
```

Die Bilder zeigen die echten Seiten der Firmware mit erfundenen Sendern, Geräten und Netzen. Das Display ist dreifach vergrößert, ohne Unschärfe, aus jedem Bildpunkt wird ein Quadrat aus neun. Mit `display`, `web` oder `flasher` als Argument entsteht nur dieser Teil. Ein neues Bild braucht eine Zeile in den Tabellen am Anfang des Skripts, beim Web-Flasher in `../tools/webflasher/pictures.py`.

Die Zeichnungen zum Anschluss des DAC (`dac-wiring-*.svg`) sind von Hand geschrieben. Die Schaubilder stehen im Text der Seiten und werden von GitHub gezeichnet.

## Bebilderte Anleitung als PDF

Ein Befehl erzeugt die Anleitung für die ersten Schritte in beiden Sprachen und schreibt [CYD-Radio-First-Steps.pdf](CYD-Radio-First-Steps.pdf) und [CYD-Radio-Erste-Schritte.pdf](CYD-Radio-Erste-Schritte.pdf) nach `docs/`. Das dauert wenige Sekunden:

```bash
../tools/first-steps/first_steps.py
```

Die Texte stehen im Skript, Deutsch und Englisch nebeneinander. Die Namen der Tasten stehen nicht darin, sie kommen aus `main/text.c`, den Seiten in `main/www/` und `../webflasher/texts.js`. Die Bilder kommen aus `docs/images/`. Liegen dort die Fotos `radio.jpg` und `radio-back.jpg`, zeigt die Anleitung sie auf der Titelseite und neben den Hinweisen zum richtigen Board. Nach einer Änderung an einer dieser Quellen oder an der Version rufst Du den Befehl noch einmal auf.

Das Werkzeug braucht Google Chrome, ImageMagick und die Schrift [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic). Ist eine Seite zu voll, fehlt ein Bild oder gibt es einen Namen nicht, hält es an und lässt die Dateien in `docs/` unverändert. Mit demselben Browser und denselben Schriften entstehen immer dieselben Dateien. Mit `--keep DIR` bleiben die Seiten zusätzlich als HTML in einem Ordner liegen.

## Serielle Konsole

115200 Baud, `hilfe` zeigt die Liste der Befehle. Befehle, Log und Antworten sind deutsch. Solange der DAC spielt, kommt am Rechner nichts Lesbares an, weil der Ton denselben Pin benutzt (`GPIO1`). Befehle empfängt das Radio auch in dieser Zeit.

| Befehl | Wirkung |
|---|---|
| `s` | Zustand von WLAN, Ausgabe und Wiedergabe, freier Speicher |
| `t` | Tasks mit Stack-Reserve und Rechenzeit |
| `start`, `stopp`, `vor`, `zurück` | Wiedergabe starten und anhalten, vor und zurück |
| `sender`, `sender 3` | Senderliste zeigen, den Sender auf Platz 3 spielen |
| `url http://...` | eine Adresse spielen, die nicht in der Liste steht |
| `laut 0-20` | Lautstärke |
| `ausgabe dac`, `ausgabe bt` | Tonausgabe |
| `stumm an`, `stumm aus` | digitale Stille liefern, für Messungen |
| `suche`, `liste`, `wahl 1`, `vergessen` | Bluetooth-Geräte suchen, auflisten, auswählen und vergessen |
| `zufall an`, `zufall aus`, `karte` | Zufall auf der SD-Karte, Karte prüfen |
| `seite menü` | eine Seite des Displays öffnen |
| `tap X Y` | einen Tipp auf das Display nachahmen |
| `sprache de`, `sprache en`, `drehen` | Sprache, Bild drehen |
| `shot` | den Inhalt des Displays senden, benutzt von `tools/shot.py` |
| `kalweg` | die Einstellung des Touch löschen |
| `neustart` | neu starten |

Das Log enthält den Namen des WLANs und Adressen von Geräten. Entferne beides, bevor Du eine Aufzeichnung veröffentlichst.

## Schnittstelle der Weboberfläche

| Pfad | Inhalt |
|---|---|
| `GET /` | die Seite |
| `GET /api/state` | Zustand als JSON |
| `GET /api/stations` | Namen, Kurznamen und Favoriten aller Plätze |
| `GET /api/station?3` | ein Platz mit seiner Adresse, gezählt ab 1 |
| `GET /api/devices`, `GET /api/networks` | Ergebnisse der Suche nach Bluetooth-Geräten und nach Netzen |
| `GET /api/zones`, `GET /api/info` | Zeitzonen, Version und Daten des Geräts |
| `GET /api/export` | Senderliste als Datei, Format siehe [Senderliste](#senderliste) |
| `GET /api/screenshot` | Inhalt des Displays, siehe [Screenshot](#screenshot) |
| `POST /api/do` | ein Befehl mit bis zu zwei Zahlen, siehe unten |
| `POST /api/edit` | einen Platz ändern: je eine Zeile für die Nummer der Liste, Platz, Favorit (`0` oder `1`), Kurzname, Name und Adresse. Drei leere Texte leeren den Platz |
| `POST /api/order` | sortieren: Nummer der Liste, dann die 70 bisherigen Plätze in neuer Reihenfolge, durch Leerzeichen getrennt |
| `POST /api/device` | das Bluetooth-Gerät mit dieser Adresse wählen |
| `POST /api/wifi` | neues WLAN: Name und Passwort in je einer Zeile |
| `POST /api/import` | eine Datei prüfen, siehe [Senderliste](#senderliste) |

Die Befehle für `/api/do`:

| Befehl | Wirkung |
|---|---|
| `play 1`, `play 0` | Wiedergabe starten und anhalten |
| `step 1`, `step -1` | vor und zurück |
| `station 3` | den Sender auf Platz 3 spielen |
| `volume 9` | Lautstärke von 0 bis 20 |
| `favourite 3 1`, `favourite 3 0` | Platz 3 zum Favoriten machen oder nicht |
| `bluetooth 1`, `bluetooth 0` | Ton über Bluetooth oder über den DAC |
| `scan 1`, `scan 0`, `forget` | Gerätesuche starten und beenden, Gerät vergessen |
| `shuffle 1`, `shuffle 0` | Zufall auf der SD-Karte |
| `language 0`, `language 1` | Deutsch, Englisch |
| `zone N`, `brightness N`, `rotated 0` oder `1` | Zeitzone, Helligkeit von 10 bis 100, Bild gedreht |
| `apply ID`, `discard ID` | einen geprüften Import übernehmen oder verwerfen |
| `restart` | neu starten |

Jede Anfrage mit `POST` muss die Kopfzeile `X-CYD-Radio` tragen, ihr Inhalt spielt keine Rolle. `Host` muss die Adresse des Radios oder ein Name ohne Punkt sein, und `Origin`, falls vorhanden, muss dazu passen. So sieht ein Befehl aus einem eigenen Programm aus:

```bash
curl -H "X-CYD-Radio: 1" -d "volume 6" http://192.168.1.23/api/do
```

Die Adresse ist ein Beispiel, die Deines Radios steht im Menü unter **WLAN**. Die Antwort ist der neue Zustand. Bei einem Fehler enthält die Antwort das Feld `error`: 400 bei einer falschen Anfrage, 403 bei fremder Herkunft, 404 bei einem unbekannten Pfad, 409, wenn das Radio es gerade nicht kann oder sich die Liste inzwischen geändert hat, und 503, wenn für einen Screenshot der Speicher nicht reicht.

Während das WLAN eingerichtet wird, sind nur die Seite, der Zustand, die Suche nach Netzen, die Sprache und das WLAN erreichbar. Die Weboberfläche hat kein Passwort, und das Passwort für das WLAN geht unverschlüsselt durch die Luft. Was das für Dich bedeutet, steht unter [Sicherheit](WEB-INTERFACE.de.md#sicherheit).

## Senderliste

Die Liste hat 70 Plätze. Die Datei für Export und Import ist JSON:

```json
{
  "format": "RetroRadioTab5-Sender",
  "version": 1,
  "stations": [
    {
      "slot": 1,
      "shortName": "Example",
      "name": "Example Radio",
      "url": "http://example.com/radio.mp3",
      "preset": true
    }
  ]
}
```

| Feld | Inhalt |
|---|---|
| `slot` | Platz von 1 bis 70 |
| `shortName` | bis 23 Byte |
| `name` | bis 63 Byte |
| `url` | bis 255 Byte, beginnt mit `http://` oder `https://` |
| `preset` | Favorit, ja oder nein |

Gezählt werden Bytes in UTF-8, ein Umlaut belegt also zwei. Das Format hat feste Namen, damit sich Listen mit anderen Radios austauschen lassen, die es benutzen. `format` ist deshalb immer gleich, und der Import nimmt zwei weitere Kennungen dieser Familie an. Sender, die dieses Radio nicht spielen kann, bleiben ebenfalls erhalten und werden unverändert exportiert. Eine Datei darf bis zu 64 KB groß sein.

Ein Import hat zwei Schritte. `POST /api/import` prüft die Datei, während sie ankommt, schreibt die Liste auf den freien Platz im Flash und antwortet mit einer Nummer und einer Zusammenfassung. Erst `apply` mit dieser Nummer macht sie gültig. Bis dahin gilt die alte Liste.

Im Flash gibt es zwei Plätze mit je 32 KB. Der Kopf mit der Prüfsumme wird zuletzt geschrieben, bis dahin gilt der alte Platz, auch nach einem Stromausfall. Eine Änderung der Favoriten wird als Vermerk von 16 Byte angehängt. Ist gar keine Liste gespeichert, übernimmt das Radio die eingebaute. Eine Liste, die Du selbst geleert hast, bleibt leer.

## Screenshot

Das Bild wird aus dem Speicher des Displays zurückgelesen und zeigt deshalb auch Zeichenfehler. Vertauschte oder umgekehrte Farben und das wirkliche Aussehen auf dem Glas sind darin nicht zu sehen.

`GET /api/screenshot` liefert 240 Zeilen mit je 320 Bildpunkten, von links oben nach rechts unten, in Gruppen. Jede Gruppe beginnt mit einem Byte `n`. Unter 128 folgen `n + 1` verschiedene Bildpunkte. Ab 128 folgt ein einziger, der `n - 126`-mal vorkommt. Ein Bildpunkt hat zwei Byte, fünf Bit Rot, sechs Grün, fünf Blau, das niedrige Byte zuerst. Die PNG-Datei erstellt der Browser daraus.

Die Steuerung liest je zwei Zeilen, dazwischen kümmert sie sich um Display und Touch. Ändert sich das Display in dieser Zeit, kann das Bild Teile beider Zustände enthalten.

## Formatierung

Einrückung und Klammern legt `.clang-format` fest. `clang-format` gehört zu den Werkzeugen des IDF (esp-clang). Fehlt es, installiert `idf_tools.py install esp-clang` es nach.

```bash
~/.espressif/tools/esp-clang/*/esp-clang/bin/clang-format -i main/radio.c
```

`main/fonts.c` und `main/fonts.h` sind erzeugte Dateien. Sie entstehen mit `tools/mkfont.py` und werden nicht von Hand geändert.

[Nach oben](#entwicklung) | [Dokumentation](../README.de.md#dokumentation) | [Funktionsprinzip](HOW-IT-WORKS.de.md) | [Lizenzen](LICENSES.de.md)
