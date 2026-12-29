# Installation

**Language / Sprache: [English](INSTALLATION.md) | Deutsch**

[CYD-Radio](../README.de.md) > [Dokumentation](../README.de.md#dokumentation) > Installation

[Was Du brauchst](#was-du-brauchst) | [Web-Flasher](#installieren-mit-dem-web-flasher) | [esptool](#installieren-mit-esptool) | [Selbst bauen](#selbst-bauen) | [DAC anschließen](#dac-anschließen) | [Erster Start](#erster-start) | [WLAN](#wlan-einrichten) | [Lautsprecher](#lautsprecher-koppeln) | [SD-Karte](#sd-karte-vorbereiten)

**Der kurze Weg mit vielen Bildern:** Die Anleitung [Erste Schritte (PDF)](CYD-Radio-Erste-Schritte.pdf) führt vom neuen Board bis zum ersten Sender. Diese Seite erklärt jeden Schritt ausführlicher und beschreibt auch die anderen Wege.

## Was Du brauchst

- **Das Board ESP32-2432S028R** mit dem Displaybaustein ILI9341. Andere Boards sind ungetestet, siehe die Tabelle oben auf der [Startseite](../README.de.md).
- **Ein USB-Kabel, das Daten überträgt.** Viele Ladekabel führen nur Strom. Die ursprüngliche Fertigung des Boards hat eine Micro-USB-Buchse.
- **Einen Rechner** für die Installation. Danach braucht das Radio nur noch Strom, zum Beispiel von einem USB-Netzteil.
- **Ein WLAN bei 2,4 GHz.**
- **Einen Bluetooth-Lautsprecher oder Kopfhörer**, oder einen [DAC](#dac-anschließen) und eine Stereoanlage.
- **Eine SD-Karte**, nur wenn Du eigene Musik spielen willst.

Es gibt drei Wege, die Firmware zu installieren:

| Weg | Für wen |
|---|---|
| [Web-Flasher](#installieren-mit-dem-web-flasher) | für alle empfohlen, braucht nur einen Browser |
| [esptool](#installieren-mit-esptool) | wenn Du lieber mit der Kommandozeile arbeitest |
| [Selbst bauen](#selbst-bauen) | wenn Du die Firmware ändern willst |

## Installieren mit dem Web-Flasher

Der Web-Flasher ist eine Webseite, die die fertige Firmware aus dem Browser auf das Board schreibt. Du musst keine Datei herunterladen und brauchst außer dem Browser kein Programm.

Nötig ist ein Rechner mit einer aktuellen Fassung von **Chrome**, **Edge** oder **Firefox**. Mit Safari, Handy oder Tablet geht es nicht.

**[Web-Flasher für CYD-Radio](https://diylab-de.github.io/CYD-Radio/)**

### Schritt für Schritt

1. Schließe das Board mit einem USB-Datenkabel an den Rechner an und öffne die Seite. Die Sprache stellst Du oben rechts um.
2. Klicke auf **Verbinden**. Der Browser zeigt ein Fenster mit den Anschlüssen. Wähle den des Boards und bestätige. In seinem Namen steht meist `CH340`, das ist der USB-Wandler auf dem Board, oder `USB Serial`.
3. Die Seite prüft das Board. Hat es einen anderen Chip oder weniger als 4 MB Flash, sagt sie es und lässt alles, wie es ist. Den Displaybaustein kann sie nicht erkennen, vergleiche deshalb selbst die Nummer auf der Rückseite des Boards.
4. Lies, was die Seite vorhat, und klicke auf **Update installieren** oder **Löschen und installieren**. Erst dann schreibt sie auf das Board.
5. Lass das Kabel stecken und die Seite offen, bis **Fertig** erscheint. Das dauert weniger als eine Minute.

<img src="images/flasher-start-de.png" alt="Anfang des Web-Flashers mit dem Hinweis auf das getestete Board, den Schritten und der Taste zum Verbinden" width="480">

Nach der ersten Installation geht es weiter mit [Erster Start](#erster-start). Nach einem Update startet das Radio mit allen Deinen Einstellungen neu, die Wiedergabe ist zuerst angehalten.

### Was mit den gespeicherten Daten geschieht

Die Seite erkennt selbst, ob CYD-Radio schon auf dem Board ist, und sagt es Dir, bevor sie schreibt. Sie vergleicht dafür, wie der Flash des Boards aufgeteilt ist.

| | Update | Erste Installation |
|---|---|---|
| Wann | CYD-Radio ist schon auf dem Board | das Board ist neu oder trägt ein anderes Programm |
| WLAN, Bluetooth-Gerät, Senderliste und Einstellungen | bleiben erhalten | werden gelöscht, das Radio beginnt von vorn |
| Senderliste vorher exportieren | nicht nötig | nur, wenn auf dem Board schon ein CYD-Radio läuft |

<img src="images/flasher-update-de.png" alt="Der Web-Flasher hat ein Board mit CYD-Radio gefunden und bietet das Update an" width="480">

Vor einer ersten Installation musst Du bestätigen, dass das Board gelöscht werden darf, bis dahin ist die Taste gesperrt. Eine Kopie des bisherigen Programms legt die Seite nicht an.

<img src="images/flasher-first-de.png" alt="Der Web-Flasher kündigt die erste Installation an und fragt, ob das Board gelöscht werden darf" width="480">

Kündigt die Seite eine erste Installation an, obwohl auf dem Board CYD-Radio läuft, klicke auf **Abbrechen** und [exportiere zuerst Deine Senderliste](WEB-INTERFACE.de.md#export-und-import). Das kann vorkommen, wenn eine neue Fassung den Flash anders aufteilt.

Willst Du auf einem Board mit CYD-Radio ganz von vorn beginnen, benutze [esptool](#erste-installation). Der Web-Flasher bietet dort nur das Update an.

### Wenn die Installation abbricht

Wird das Kabel gezogen oder die Seite geschlossen, während sie schreibt, startet das Radio danach möglicherweise nicht. Dem Board schadet das nicht: Schließe es wieder an und klicke auf **Erneut versuchen**, oder öffne die Seite noch einmal. War es ein Update, bleiben die gespeicherten Daten auch dann erhalten.

Meldet die Seite, dass die Übertragung abgebrochen ist, macht sie den nächsten Versuch von selbst langsamer. Er dauert rund zwei Minuten. Alle Meldungen und was dagegen hilft, stehen unter [Hilfe](TROUBLESHOOTING.de.md#meldungen-im-web-flasher).

## Installieren mit esptool

Das Programm `esptool` von Espressif schreibt die Firmware von der Kommandozeile aus. Es braucht Python 3. Installiere es einmal:

```bash
python3 -m pip install esptool
```

### Board prüfen

Schließe das Board an und frage seinen Flash ab:

```bash
esptool flash-id
```

Die Ausgabe muss einen **ESP32** nennen und die Zeile `Detected flash size: 4MB` enthalten. Den Displaybaustein erkennt man hier nicht.

Sind mehrere Boards angeschlossen, nenne den Anschluss, zum Beispiel `esptool --port /dev/ttyUSB0 flash-id` unter Linux oder `esptool --port COM5 flash-id` unter Windows. Der Anschluss gehört vor das Kommando, auch bei den Befehlen weiter unten. Findet der Rechner gar keinen Anschluss, siehe [Hilfe](TROUBLESHOOTING.de.md#installieren).

> Die `esptool`-Befehle auf dieser Seite sind für Version 5 geschrieben. Version 4 heißt `esptool.py` und schreibt die Kommandos mit Unterstrich: `flash_id`, `write_flash`, und `--erase-all` bleibt gleich.

### Datei auswählen

Das [neueste Release](https://github.com/DIYLAB-DE/CYD-Radio/releases/latest) enthält zwei Dateien. Welche Du brauchst, hängt davon ab, ob CYD-Radio schon auf dem Board ist.

| Datei | Verwendung | Adresse | Gespeicherte Daten |
|---|---|---|---|
| `CYD-Radio-v26.12.29-full.bin` | erste Installation oder Neuanfang | `0x0` | werden gelöscht |
| `CYD-Radio-v26.12.29-update.bin` | neue Fassung auf einem Board, auf dem CYD-Radio schon läuft | `0x20000` | bleiben erhalten |

Gespeicherte Daten sind das WLAN, das gekoppelte Bluetooth-Gerät, die Senderliste, die Einstellung des Touch und alle übrigen Einstellungen.

### Erste Installation

```bash
esptool --baud 460800 write-flash --erase-all 0x0 CYD-Radio-v26.12.29-full.bin
```

Die Option `--erase-all` löscht zuerst den ganzen Flash, damit nichts von einem früheren Programm übrig bleibt. Die Datei selbst reicht über alle Bereiche, die das Radio benutzt, sie löscht die gespeicherten Daten also auch ohne diese Option. War das Radio schon auf dem Board, exportiere vorher Deine Senderliste, siehe [Weboberfläche](WEB-INTERFACE.de.md#export-und-import).

### Update

```bash
esptool --baud 460800 write-flash 0x20000 CYD-Radio-v26.12.29-update.bin
```

Benutze hier kein `--erase-all`, es würde die gespeicherten Daten löschen. Die Adresse muss stimmen: Die Update-Datei enthält nur das Programm und beginnt nicht bei `0x0`.

Nach dem Schreiben startet das Board von selbst neu. Bricht die Übertragung ab, lass `--baud 460800` weg, dann ist sie langsamer, aber weniger anspruchsvoll.

## Selbst bauen

Zum Bauen brauchst Du ESP-IDF 5.5 und den Quellcode des Radios:

```bash
git clone https://github.com/DIYLAB-DE/CYD-Radio.git
```

```bash
cd CYD-Radio/radio
```

Unter Linux genügen danach zwei Befehle:

```bash
tools/idf.sh build
```

```bash
tools/idf.sh -b 460800 flash
```

`flash` schreibt das Programm und die Aufteilung des Flashs und lässt die gespeicherten Daten stehen. Was dafür installiert sein muss und wie die Skripte arbeiten, steht unter [Entwicklung](DEVELOPMENT.de.md#voraussetzungen).

## DAC anschließen

Dieser Abschnitt ist nur für Dich, wenn der Ton per Kabel an eine Stereoanlage oder an Aktivboxen gehen soll. Für Bluetooth brauchst Du keine zusätzliche Hardware.

Ein DAC ist ein kleines Modul, das aus dem digitalen Ton des Radios ein Signal für einen Verstärker macht. Geprüft ist ein Modul mit dem **PCM5102** von Adafruit. Module mit demselben Chip von anderen Herstellern sollten genauso funktionieren, sind aber nicht ausprobiert. Die beiden Buchsen des Boards reichen aus, am Board wird nicht gelötet. Je nach Modul muss dessen Stiftleiste angelötet werden.

![Anschluss: 3V3, GPIO27, GPIO22 und GND von der Buchse CN1, GPIO1 von der Buchse P1](images/dac-wiring-de.svg)

| Buchse am Board | Pin | Geht am DAC an | Andere Namen auf Modulen |
|---|---|---|---|
| CN1 | `3V3` | `VIN`, Versorgung | `VCC` |
| CN1 | `GND` | `GND`, Masse | |
| CN1 | `IO22` (GPIO22) | `BCK`, Bittakt | `BCLK` |
| CN1 | `IO27` (GPIO27) | `WSEL`, links/rechts | `LRC`, `LRCK`, `LCK` |
| P1 | `TX` (GPIO1) | `DIN`, Tondaten | `SDIN` |

### Schritt für Schritt beim DAC

1. **Zieh das USB-Kabel ab.** Verbinde und löse Adern nur, wenn das Board keinen Strom hat.
2. Verbinde die vier Adern der Buchse **CN1** und die eine Ader der Buchse **P1** wie in der Tabelle. Es gilt die Beschriftung auf dem Board, nicht die Farbe der Adern. Du brauchst zwei Kabel, die in diese kleinen vierpoligen Buchsen passen.
3. Die übrigen Adern von **P1** bleiben frei. Eine davon führt 5 Volt (`VIN`), isoliere ihr Ende, damit es nichts berührt.
4. Hat das Modul einen Pin `SCK` oder `MCK`: Diesen Takt liefert das Radio nicht. Verbinde `SCK` mit `GND`, damit der PCM5102 den Takt selbst erzeugt. Am Modul von Adafruit darf der Pin frei bleiben.
5. Prüfe jede Ader noch einmal, vor allem Versorgung und Masse.
6. Verbinde den Ausgang des Moduls mit einem Eingang für Abspielgeräte am Verstärker, oft mit AUX oder LINE IN beschriftet. Für Kopfhörer oder für Lautsprecher ohne Verstärker ist der Ausgang nicht gemacht.
7. Dreh den Verstärker leise, steck das USB-Kabel ein und stell das Radio auf den DAC um: Menü, **Ton**, **DAC**.

Beim Wechsel zum DAC beginnt das Radio leise, damit nichts überraschend laut wird. Danach stellst Du die Lautstärke am Verstärker und am Radio ein.

> `GPIO1` ist zugleich die Leitung, über die das Board Meldungen an den Rechner sendet. Solange der DAC spielt, kommt dort nichts Lesbares an. Scheitert die Installation einer neuen Fassung mit angeschlossenem DAC, trenne den Strom und zieh für die Installation die Ader von **P1** ab.

## Erster Start

Das Radio startet auf **Englisch**. Steht das Bild bei Dir auf dem Kopf, lässt es sich später unter **Settings**, **Rotate picture** drehen.

### Touch einstellen

Zuerst zeigt das Radio nacheinander vier Kreuze. Tippe jeweils genau auf die Mitte, mit einem Stift, der nicht kratzt, und halte kurz. Ein Stift ist hier genauer als ein Finger. Das ist nur einmal nötig, die Werte werden gespeichert.

<img src="images/display-touch-de.png" alt="Kreuz zum Einstellen des Touch mit der Anweisung, mit einem Stift auf die Mitte zu tippen" width="480">

### Sprache umstellen

1. Nach dem Touch erscheint die Anleitung für das WLAN. Du kannst sie mit dem Kreuz oben rechts schließen und das WLAN später einrichten.
2. Tippe in der Hauptansicht unten rechts auf die Liste und dann oben auf das Menüsymbol.
3. Wähle **Settings**, dann **Language** und **Deutsch**.

<img src="images/display-language-de.png" alt="Auswahl zwischen Deutsch und English" width="480">

Die Weboberfläche benutzt dieselbe Einstellung, beide wechseln immer gemeinsam. Die deutschen Seiten dieser Dokumentation zeigen die deutschen Texte des Radios.

## WLAN einrichten

Ohne gespeichertes WLAN zeigt das Radio die Anleitung sofort. Später findest Du sie im Menü unter **WLAN**.

<img src="images/display-wifi-setup-de.png" alt="Display während der Einrichtung mit dem Namen des WLANs und der Adresse" width="480">

1. Wähle am Handy das WLAN **CYD-Radio**. Es hat kein Passwort. Meldet das Handy, dass dieses WLAN kein Internet hat, bleib trotzdem verbunden.
2. Öffne im Browser die Adresse `http://192.168.4.1`.
3. Tippe in der Liste auf Dein Netz. Fehlt es, tippe auf **WLANs suchen** oder gib den Namen ein.
4. Gib das Passwort ein und tippe auf **Verbinden**.

<img src="images/web-setup-de.png" alt="Einrichtungsseite am Handy mit einer Liste der Netze und einem Feld für das Passwort" width="320">

Stimmt alles, meldet das Display **Verbunden. Das Radio ist bereit**. Nach einigen Sekunden schließt das Radio sein eigenes WLAN. Stell das Handy wieder auf Dein Netz um. Die Adresse der Weboberfläche steht im Menü unter **WLAN**.

Klappt es nicht, sagt das Display es. Das WLAN des Radios bleibt offen, und Du kannst die Angaben auf der Seite berichtigen.

**Wenn Dein Router nur bekannte Geräte zulässt:** Trage dort zuerst die MAC-Adresse des Radios ein. Sie steht während der Einrichtung auf dem Display.

**Was Du wissen solltest:** Das WLAN des Radios ist offen, Dein Passwort geht während der Einrichtung also unverschlüsselt durch die Luft. Das betrifft nur diesen Augenblick. Richte das Radio dort ein, wo niemand mithört, oder benutze ein Gastnetz.

## Lautsprecher koppeln

1. Mach den Lautsprecher oder Kopfhörer zum Koppeln bereit. Wie das geht, steht in seiner Anleitung. Er darf nicht mit einem Handy verbunden sein.
2. Öffne am Radio das Menü, wähle **Bluetooth** und dann **Gerät suchen**.
3. Geräte erscheinen in der Liste, sobald sie gefunden sind. Die Suche dauert bis zu einer Minute.
4. Tippe auf Dein Gerät.

<img src="images/display-devices-de.png" alt="Liste der gefundenen Bluetooth-Geräte" width="480">

Das Radio merkt sich das Gerät und verbindet sich nach jedem Start von selbst mit ihm. Die Suche gibt es auch in der Weboberfläche.

Wähle danach einen Sender aus der Liste. Die Lautstärke steht zuerst auf 8 von 20. Wie es weitergeht, steht unter [Bedienung](USER-GUIDE.de.md).

## SD-Karte vorbereiten

Die Karte muss mit **FAT32** formatiert sein. Karten mit bis zu 32 GB sind das ab Werk meist, größere benutzen meist exFAT, das kann das Radio nicht lesen. Geprüft ist eine SanDisk Ultra mit 32 GB, größere Karten sind nicht geprüft.

Kopiere Deine MP3-Dateien am Rechner auf die Karte, am besten in Ordnern, zum Beispiel einem je Album. Das Radio spielt nur MP3-Dateien, alle anderen übergeht es. Es liest die Karte nur und ändert nie etwas daran.

Steck die Karte ein und wähle im Menü **SD-Karte**. Wie der Player funktioniert, steht unter [Bedienung](USER-GUIDE.de.md#sd-player).

[Nach oben](#installation) | [Dokumentation](../README.de.md#dokumentation) | [Bedienung](USER-GUIDE.de.md) | [Hilfe](TROUBLESHOOTING.de.md)
