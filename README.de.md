# CYD-Radio

**Language / Sprache: [English](README.md) | Deutsch**

[Web-Flasher](https://diylab-de.github.io/CYD-Radio/) | [Erste Schritte (PDF)](docs/CYD-Radio-Erste-Schritte.pdf) | [Installation](docs/INSTALLATION.de.md) | [Bedienung](docs/USER-GUIDE.de.md) | [Weboberfläche](docs/WEB-INTERFACE.de.md) | [Funktionsprinzip](docs/HOW-IT-WORKS.de.md) | [Hilfe](docs/TROUBLESHOOTING.de.md)

CYD-Radio macht aus dem "Cheap Yellow Display" ein Internetradio mit Touchscreen. Das gelbe Board ist die ganze Hardware: Es holt den Sender über WLAN, dekodiert ihn, **sendet** den Ton über Bluetooth an Deinen Lautsprecher oder Kopfhörer, spielt MP3-Dateien von einer SD-Karte und liefert gleichzeitig seine eigene Weboberfläche. Wer lieber ein Kabel benutzt, schließt ein kleines DAC-Modul an und hört über die Stereoanlage.

## Installieren: [Web-Flasher im Browser öffnen](https://diylab-de.github.io/CYD-Radio/)

## Erste Schritte: [bebilderte Anleitung öffnen (PDF)](docs/CYD-Radio-Erste-Schritte.pdf)

Schließe das Board per USB an einen Rechner an, öffne den Web-Flasher und folge den Schritten. Außer dem Browser brauchst Du kein Programm. Die Anleitung zeigt mit vielen Bildern den ganzen Weg vom neuen Board bis zum ersten Sender und die wichtigsten Tasten auf einem Spickzettel zum Ausdrucken. Alle Wege zur Firmware beschreibt die Seite [Installation](docs/INSTALLATION.de.md#installieren-mit-dem-web-flasher).

[<img src="docs/images/radio.jpg" alt="CYD-Radio spielt einen Sender, angeschlossen ist ein DAC-Modul, dahinter sitzt ein Stofftiger" width="720">](docs/USER-GUIDE.de.md)

> **Getestet ist nur ein Board:** das **ESP32-2432S028R** mit 2,8 Zoll großem Display, Touchscreen und dem Displaybaustein **ILI9341**. Die Nummer steht auf der Rückseite. Andere Boards der Reihe und Fertigungen mit dem Displaybaustein ST7789 sind **ungetestet**, sie zeigen möglicherweise falsche Farben oder gar kein Bild.

| So erkennst Du Dein Board | Was das bedeutet |
|---|---|
| `ESP32-2432S028R` auf der Rückseite, **eine** USB-Buchse (Micro-USB) | die ursprüngliche Fertigung, meist mit dem ILI9341. Das ist die getestete |
| dieselbe Nummer, aber **zwei** USB-Buchsen (Micro-USB und USB-C) | oft eine spätere Fertigung mit dem ST7789, **ungetestet** |
| eine andere Nummer, zum Beispiel `ESP32-2432S024R` oder `ESP32-3248S035R` | ein anderes Board der Reihe, **ungetestet** |

Die Zahl der USB-Buchsen ist ein Hinweis und kein Beweis, denn Händler nennen den Displaybaustein nicht. Die Fertigungen vergleichen die [Sammlung der CYD-Gemeinschaft](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/cyd.md) und die [Boardbeschreibungen von rzeldent](https://github.com/rzeldent/platformio-espressif32-sunton).

Auf dieser Seite: [Was daran besonders ist](#was-daran-besonders-ist) | [Was es kann](#was-es-kann) | [Bilder](#bilder) | [Schnellstart](#schnellstart) | [Die Geschichte des CYD](#die-geschichte-des-cyd) | [So funktioniert es](#so-funktioniert-es) | [Dokumentation](#dokumentation) | [Grenzen](#grenzen-dieser-fassung) | [Lizenz](#lizenz)

## Was daran besonders ist

Ein ESP32 kann Internetradio spielen, und er kann Ton über Bluetooth senden. Er kann auch eine Oberfläche mit Touch zeigen, eine SD-Karte lesen und einem Browser antworten. Schwierig ist, all das auf einem Board zu tun, das keinen zusätzlichen Arbeitsspeicher hat. Das müssen sich die Aufgaben teilen:

| Was da ist | Wie viel |
|---|---|
| Arbeitsspeicher des Chips | 520 KB, ohne den zusätzlichen Speicherbaustein (PSRAM), den viele andere Boards tragen |
| Frei mit verbundenem WLAN und Bluetooth, nichts spielt | rund 67 KB, gemessen |
| Frei, während ein Sender mit 320 kbit/s über Bluetooth spielt | 35 bis 40 KB, zeitweise nur 19 KB, gemessen |
| Zum Vergleich: eine Sekunde fertiger Ton | 172 KB, berechnet |
| Zum Vergleich: ein vollständiges Bild des Displays | 150 KB, berechnet |
| Antennen für WLAN und Bluetooth | eine, beide wechseln sich ab |
| Flash für Programm, Sender und Einstellungen | 4 MB |

Weder eine Sekunde Ton noch ein einziges Bild passt in den freien Speicher. Dass es trotzdem geht, liegt an vielen kleinen Entscheidungen:

- **Der Vorrat liegt dort, wo er klein ist.** Das Radio hebt die Musik auf, solange sie noch als MP3 komprimiert ist. Als fertiger Ton sind nur 52 Millisekunden da.
- **Das Display wird ohne Bildspeicher gezeichnet.** Ein Streifen von vier Zeilen genügt, 2,5 KB statt 150.
- **70 Sender belegen keinen Arbeitsspeicher.** Die Liste bleibt im Flash und wird direkt von dort gelesen. Für die Seite der Weboberfläche gilt dasselbe.
- **Die SD-Karte spielt ohne Liste.** Reihenfolge, Ordner und sogar die zufällige Folge werden berechnet, wenn sie gebraucht werden, egal ob zehn Titel auf der Karte sind oder zehntausend.
- **Bluetooth läuft nur, wenn es gebraucht wird.** Mit einem DAC bleibt sein Speicher frei, und genau das macht Sender mit https möglich.
- **Die Zahlen lassen sich nachprüfen.** Das [Funktionsprinzip](docs/HOW-IT-WORKS.de.md) sagt, woher sie stammen: am Board gemessen, berechnet oder im Quellcode gelesen. Was nicht geprüft ist, steht ebenfalls da, unter [Grenzen](#grenzen-dieser-fassung).

## Was es kann

- **Internetradio in MP3** mit dem Titel des laufenden Stücks, wenn der Sender ihn schickt. 70 Sender sind schon gespeichert, jeden davon kannst Du ändern.
- **Ton über Bluetooth** an einen Lautsprecher oder Kopfhörer: suchen, antippen, fertig. Danach verbindet sich das Radio von selbst.
- **Ton über einen DAC**, wenn Du lieber ein Kabel benutzt: fünf Adern zu einem Modul mit dem PCM5102, ohne Löten am Board. Siehe [DAC anschließen](docs/INSTALLATION.de.md#dac-anschließen).
- **Eigene Musik von der SD-Karte**: ganze Ordner abspielen, im Titel springen, alle Titel zufällig hören. Das geht auch ohne WLAN.
- **Bedienung über den Touch** mit großen Tasten, Senderliste, Favoriten und großer Uhr.
- **Weboberfläche** für Handy und Rechner: Radio bedienen, Sender bearbeiten, sortieren, exportieren und importieren, Screenshot speichern.
- **Einrichtung ohne Rechner**: Das Radio öffnet ein eigenes WLAN, Du trägst Dein Netz am Handy ein.
- **Deutsch und Englisch**, umschaltbar am Gerät und in der Weboberfläche.
- **Ruhige Anzeige** ohne Animationen. Nur die Pegelanzeige bewegt sich mit dem Ton.

## Bilder

Die Bilder des Displays sind am PC mit dem Zeichencode des Radios entstanden, dreifach vergrößert. Alle zeigen Beispieldaten. Ein Klick auf ein Bild öffnet es in voller Größe.

| Sender hören | Sender auswählen | Menü |
|---|---|---|
| [![Hauptansicht beim Spielen](docs/images/display-main-de.png)](docs/images/display-main-de.png) | [![Senderliste mit Favoriten](docs/images/display-stations-de.png)](docs/images/display-stations-de.png) | [![Menü mit Ton, Bluetooth, WLAN, Einstellungen, SD-Karte und Info](docs/images/display-menu-de.png)](docs/images/display-menu-de.png) |
| **SD-Karte spielen** | **Ordner auswählen** | **Lautsprecher suchen** |
| [![SD-Player mit Fortschrittsbalken](docs/images/display-player-de.png)](docs/images/display-player-de.png) | [![Ordner der SD-Karte mit je einer Abspieltaste](docs/images/display-folders-de.png)](docs/images/display-folders-de.png) | [![Liste der gefundenen Bluetooth-Geräte](docs/images/display-devices-de.png)](docs/images/display-devices-de.png) |

| Weboberfläche am Rechner | Am Handy |
|---|---|
| [<img src="docs/images/web-radio-de.png" alt="Weboberfläche mit laufendem Sender, Favoriten und allen Sendern" width="560">](docs/images/web-radio-de.png) | [<img src="docs/images/web-phone-de.png" alt="Weboberfläche am Handy" width="220">](docs/images/web-phone-de.png) |

## Schnellstart

1. **Firmware installieren.** Schließe das Board per USB an einen Rechner an und öffne den [Web-Flasher](https://diylab-de.github.io/CYD-Radio/). Die anderen Wege stehen unter [Installation](docs/INSTALLATION.de.md).
2. **Touch einstellen.** Das Radio startet auf Englisch und zeigt nacheinander vier Kreuze. Tippe jedes mit einem Stift an und halte kurz.
3. **WLAN einrichten.** Wähle am Handy das WLAN **CYD-Radio**, öffne dort im Browser `http://192.168.4.1`, wähle Dein Netz und gib das Passwort ein.
4. **Ton auswählen.** Mach den Lautsprecher oder Kopfhörer zum Koppeln bereit. Tippe am Display unten rechts auf die Liste, dann oben auf das Menüsymbol, auf **Bluetooth** und **Gerät suchen**, und wähle das Gerät aus.
5. **Hören.** Geh zurück zur Hauptansicht und tippe auf das Dreieck, oder wähle einen Sender aus der Liste.

Auf Deutsch stellst Du im Menü unter **Settings** und **Language** um.

| Taste in der Hauptansicht | Wirkung |
|---|---|
| Pfeile mit Strich | voriger oder nächster Sender |
| Quadrat oder Dreieck | anhalten oder spielen |
| Minus und Plus | Lautstärke |
| Liste | alle Sender, von dort geht es ins Menü |
| Stern oben rechts | macht den laufenden Sender zum Favoriten |

## Die Geschichte des CYD

Das Board hat einen eher sperrigen Namen: ESP32-2432S028R. Im Mai 2023 schlug Brian Lough vor, es "Cheap Yellow Display" zu nennen, kurz CYD, und legte auf GitHub eine [Sammlung mit Informationen und Beispielen](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display) an. Schon die [erste Fassung der Beschreibung](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/commit/94d1a4a5) nennt den Gedanken dahinter: Die Hardware war gut und kostete mit Versand rund 15 Dollar, eine Dokumentation gab es aber kaum, nur einen Verweis auf ein Archiv mit Dateien. Diese Lücke sollte eine Gemeinschaft zusammen füllen.

Das hat geklappt. Im Oktober 2023 [berichtete Hackaday](https://hackaday.com/2023/10/28/cheap-yellow-display-builds-community-through-hardware) über das Board und über das Wissen, das dazu gesammelt wurde. Im August 2025 [zählte Elektor es](https://www.elektormagazine.com/news/cheap-yellow-display-board) zu den meistbesprochenen ESP32-Boards der letzten Jahre und bot es zusammen mit einem Buch von mehr als 200 Seiten an.

Für die Beliebtheit gibt es gute Gründe:

- **Alles ist auf einem Board.** ESP32, Display, Touch, Kartenschacht und USB sind schon verbunden. Bis zum ersten Programm muss nichts gelötet werden.
- **Es ist günstig genug zum Ausprobieren.** Rund 15 Dollar kostete ein kleiner Rechner mit farbigem Touchscreen, als die Sammlung begann.
- **Man ist damit nicht allein.** Die [Liste der Projekte](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PROJECTS.md) hat mehr als 50 Einträge, darunter Anzeigen für Musikdienste und 3D-Drucker, Wetterstationen, Bedienfelder für das vernetzte Zuhause und Emulatoren für alte Heimcomputer und Konsolen.
- **Es bringt weiter auf neue Ideen.** Allein 2026 zeigte Hackaday es als [Taschenkalender](https://hackaday.com/2026/09/26/cheap-yellow-display-dreams-of-pda), als [Lexikon ohne Internet](https://hackaday.com/2026/08/29/wikipedia-on-a-cheap-yellow-display) und als [winzigen Fernseher](https://hackaday.com/2026/09/17/your-cyd-is-now-a-telly).

Auch seine Schwachstelle ist bekannt: Es hat keinen zusätzlichen Arbeitsspeicher. Manche [löten deshalb einen Speicherbaustein an](https://hackaday.com/2026/05/30/cheap-yellow-display-with-boosted-psram-turned-snazzy-emulator-station). CYD-Radio geht den anderen Weg und kommt mit dem aus, was da ist.

## So funktioniert es

```mermaid
%%{init: {"flowchart": {"rankSpacing": 32, "nodeSpacing": 36, "subGraphTitleMargin": {"top": 4, "bottom": 18}}}}%%
flowchart TB
    ST([Sender im Internet]) -->|MP3 über WLAN| NET
    SD([SD-Karte]) -->|MP3-Dateien| NET
    subgraph BOARD["Cheap Yellow Display mit dem ESP32"]
        NET["Musik holen<br>Titel herauslesen"] --> B1[("MP3-Puffer<br>8 KB")]
        B1 --> DEC["MP3 dekodieren<br>44,1 kHz Stereo"]
        DEC --> B2[("Tonpuffer<br>9 KB, 52 ms")]
        B2 --> OUT{"Tonausgabe"}
        TCH[Touch] --> CTL["Steuerung<br>eine Stelle entscheidet"]
        CTL --> DSP[Display]
        CTL <--> WEB[Webserver]
        CTL -->|welcher Sender, welcher Titel| NET
    end
    OUT -->|über Bluetooth| SP(["Lautsprecher,<br>Kopfhörer"])
    OUT -->|über fünf Adern| DAC(["DAC und Stereoanlage"])
    WEB <-->|Webseite über WLAN| PH([Handy oder Rechner])
```

**WLAN und die gemeinsame Antenne.** WLAN und Bluetooth benutzen dasselbe Band bei 2,4 GHz, und der Chip hat dafür nur eine Antenne. Er schaltet so schnell hin und her, dass beide gleichzeitig zu laufen scheinen. Was dazwischen verloren geht, wird noch einmal gesendet. Mehr dazu: [Eine Antenne](docs/HOW-IT-WORKS.de.md#eine-antenne-für-zwei-funksysteme), [Der Weg ins WLAN](docs/HOW-IT-WORKS.de.md#der-weg-ins-wlan)

**Musik holen und einen Vorrat halten.** Ein Sender ist ein Download ohne Ende. Das Radio fordert ihn an wie ein Browser eine Seite und liest die Titel heraus, die zwischen dem Ton stehen. Die MP3-Daten kommen in einen Puffer von 8 KB. Bei 128 kbit/s ist das eine halbe Sekunde Musik, genug für kurze Lücken. Titel von der SD-Karte gehen denselben Weg. Mehr dazu: [Der Weg des Tons](docs/HOW-IT-WORKS.de.md#der-weg-des-tons), [Den Sender empfangen](docs/HOW-IT-WORKS.de.md#den-sender-empfangen)

**MP3 dekodieren.** Der Dekoder macht aus den komprimierten Daten fertigen Ton, egal was der Sender schickt. Die Rechenzeit ist nicht das Problem, dafür reicht rund ein Fünftel von einem der beiden Prozessorkerne. Der Dekoder braucht aber 31 KB Arbeitsspeicher und wird deshalb nur geladen, solange etwas spielt. Mehr dazu: [Der Dekoder nur bei Bedarf](docs/HOW-IT-WORKS.de.md#der-dekoder-nur-bei-bedarf)

**Zwei Wege nach draußen.** Über Bluetooth übernimmt das Radio die Rolle eines Handys: Es sucht den Lautsprecher, koppelt sich mit ihm, komprimiert den Ton noch einmal und sendet ihn. Über den DAC schickt es den fertigen Ton durch Kabel an ein Modul, das daraus ein Signal für die Stereoanlage macht. Es läuft immer nur einer der beiden Wege. Mehr dazu: [Das Radio als Bluetooth-Quelle](docs/HOW-IT-WORKS.de.md#das-radio-als-bluetooth-quelle), [Der DAC als zweiter Weg](docs/HOW-IT-WORKS.de.md#der-dac-als-zweiter-weg)

**SD-Karte.** Fortschrittsbalken, Springen und Zufallswiedergabe kommen ohne eine Liste der Titel im Arbeitsspeicher aus. Das Radio findet sich mit sehr kleinen Merkzetteln auf der Karte zurecht. Mehr dazu: [Musik von der SD-Karte](docs/HOW-IT-WORKS.de.md#musik-von-der-sd-karte)

**Steuerung, Display und Weboberfläche.** Touch, Weboberfläche und die Tasten am Lautsprecher geben nur Nachrichten ab, eine einzige Stelle im Programm entscheidet. Auf dem Display werden nur die Felder gezeichnet, die sich geändert haben. Die Weboberfläche kommt direkt aus dem Flash. Mehr dazu: [Überblick](docs/HOW-IT-WORKS.de.md#überblick), [Ein Display ohne Bildspeicher](docs/HOW-IT-WORKS.de.md#ein-display-ohne-bildspeicher), [Eine Weboberfläche ohne Beiwerk](docs/HOW-IT-WORKS.de.md#eine-weboberfläche-ohne-beiwerk)

## Dokumentation

| Thema | Seite |
|---|---|
| Vom neuen Board bis zum ersten Sender, mit vielen Bildern | [Erste Schritte (PDF)](docs/CYD-Radio-Erste-Schritte.pdf) |
| Board, Firmware, DAC, erster Start, WLAN und Lautsprecher | [Installation](docs/INSTALLATION.de.md) |
| Tasten, Ansichten, SD-Player und Menü | [Bedienung](docs/USER-GUIDE.de.md) |
| Senderliste, Favoriten, Export und Import, Screenshot | [Weboberfläche](docs/WEB-INTERFACE.de.md) |
| WLAN, Bluetooth, Weboberfläche, SD-Karte und MP3 gleichzeitig auf einem kleinen Chip | [Funktionsprinzip](docs/HOW-IT-WORKS.de.md) |
| Bauen, Aufbau des Codes, Werkzeuge, Schnittstelle | [Entwicklung](docs/DEVELOPMENT.de.md) |
| Was in jeder Fassung neu ist, auf Englisch | [Changelog](CHANGELOG.md) |
| Wenn etwas nicht funktioniert | [Hilfe](docs/TROUBLESHOOTING.de.md) |
| Herkunft und Lizenzen fremder Teile | [Lizenzen](docs/LICENSES.de.md) |

## Grenzen dieser Fassung

- **Getestet ist nur ein Board**, das ESP32-2432S028R mit dem ILI9341. Siehe die Tabelle oben auf dieser Seite.
- **Nur MP3.** Sender in AAC, HLS oder anderen Formaten lehnt das Radio mit einer Meldung ab, sie bleiben in der Liste. Auch der SD-Player spielt nur MP3-Dateien.
- **Sender mit 320 kbit/s können über Bluetooth aussetzen**, vor allem bei viel Betrieb im WLAN. Über den DAC haben sie dieses Problem nicht. Mit 128 und 192 kbit/s fehlte über Bluetooth in Prüfungen von je einer Minute kein Ton.
- **https nur über den DAC.** Über Bluetooth reicht der Arbeitsspeicher dafür nicht, das Radio sagt es dann.
- **Der Lautsprecheranschluss des Boards wird nicht benutzt.** Ton gibt es über Bluetooth oder einen DAC. Geprüft ist ein Modul mit dem PCM5102, andere Module nicht.
- **SD-Karte mit FAT32.** Geprüft ist eine SanDisk Ultra mit 32 GB. Größere Karten sind nicht geprüft und müssen meist neu formatiert werden, weil sie ab Werk exFAT benutzen.
- **Noch keine Updates über die Weboberfläche.** Neue Fassungen werden per USB installiert.
- **Die Weboberfläche hat kein Passwort.** Jeder in Deinem WLAN kann das Radio bedienen. Es gehört nicht ins Internet, richte also keine Portweiterleitung dorthin ein.
- **Das WLAN der Einrichtung ist offen.** Dein WLAN-Passwort geht während der Einrichtung unverschlüsselt durch die Luft.
- **Nur 2,4 GHz.** WLAN bei 5 GHz kennt der ESP32 nicht.
- **Die Installation ist nur mit Firefox unter Linux ausprobiert.** Dort klappen die erste Installation auf einem vollständig gelöschten Board und Updates mit dem Web-Flasher. Chrome und Edge sind nicht mit einem echten Board ausprobiert, Windows und macOS auch nicht.
- **Nicht alles ist geprüft.** Offen sind zum Beispiel das Spielen über viele Stunden, Ordner mit Hunderten von Titeln, das Ziehen der Karte beim Spielen und die Weboberfläche in anderen Browsern als Chrome. Benutzt wurde bisher nur ein Bluetooth-Lautsprecher.
- **Die serielle Konsole und das Log sind deutsch.** Sie sind für die Entwicklung gedacht und werden zum Hören nicht gebraucht.

## Lizenz

Der Quellcode von CYD-Radio steht unter der [GPL-3.0](LICENSE) mit [Zusatzerlaubnissen](ADDITIONAL-PERMISSION.md). Sie erlauben die Weitergabe zusammen mit dem Helix MP3-Dekoder und mit den Bibliotheken für WLAN, Bluetooth und Prozessor, die das ESP-IDF nur als Binärdateien liefert. Bibliotheken und Schriften behalten ihre eigenen Lizenzen, siehe [Lizenzen](docs/LICENSES.de.md).

[Nach oben](#cyd-radio) | [Installation](docs/INSTALLATION.de.md) | [Bedienung](docs/USER-GUIDE.de.md) | [Funktionsprinzip](docs/HOW-IT-WORKS.de.md)
