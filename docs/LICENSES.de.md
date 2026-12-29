# Lizenzen und Herkunft

**Language / Sprache: [English](LICENSES.md) | Deutsch**

[CYD-Radio](../README.de.md) > [Dokumentation](../README.de.md#dokumentation) > Lizenzen und Herkunft

[Quellcode und Bibliotheken](#quellcode-und-bibliotheken) | [Teile des ESP-IDF](#teile-des-esp-idf) | [Web-Flasher](#web-flasher) | [Schriften und Symbole](#schriften-und-symbole) | [Hinweis zum MP3-Dekoder](#hinweis-zum-mp3-dekoder) | [Hinweis zu den Binärbibliotheken](#hinweis-zu-den-binärbibliotheken)

Der Quellcode von CYD-Radio steht unter der **GNU GPL Version 3**, siehe den [vollständigen Lizenztext](../LICENSE). Fremde Teile, die enthalten sind oder beim Bauen geladen werden, behalten ihre Urhebervermerke und ihre eigenen Lizenzen. Diese Übersicht sagt, was in der fertigen Firmware steckt, woher es kommt und welcher beiliegende Text dafür gilt. Die Liste der Teile ist aus der Speicherkarte abgelesen, die beim Bauen entsteht.

## Quellcode und Bibliotheken

| Bestandteil | Herkunft und Lizenz | Beiliegender Text |
|---|---|---|
| CYD-Radio | DIYLAB-DE, GPL-3.0 mit Zusatzerlaubnissen für den Helix MP3-Dekoder und die Binärbibliotheken des ESP-IDF | [GPLv3](../LICENSE), [Zusatzerlaubnisse](../ADDITIONAL-PERMISSION.md) |
| Helix MP3-Dekoder | RealNetworks, RPSL oder RCSL. Er wird beim Bauen als Komponente [chmorgan/esp-libhelix-mp3](https://components.espressif.com/components/chmorgan/esp-libhelix-mp3) 1.0.3 geladen und liegt nicht im Repository | [Helix-Hinweis](licenses/Helix-LICENSE.txt), [RPSL](licenses/Helix-RPSL.txt), [RCSL](licenses/Helix-RCSL.txt) |
| Komponente esp-libhelix-mp3 | Chris Morgan, Apache-2.0 für die Einbindung in das ESP-IDF | [Apache-2.0](licenses/Apache-2.0.txt) |
| ESP-IDF 5.5 | Espressif und Mitwirkende, überwiegend Apache-2.0. Die fremden Teile, die es mitbringt, stehen in der nächsten Tabelle | [Apache-2.0](licenses/Apache-2.0.txt), [ESP-IDF](https://github.com/espressif/esp-idf) |
| Einstellwerte des ILI9341 für Spannungen, Bildrate und Gamma | gebräuchliche Werte, die in vielen offenen Treibern gleich stehen, unter anderem in [Adafruit_ILI9341](https://github.com/adafruit/Adafruit_ILI9341). In `radio/main/lcd.c` stehen nur die Werte, kein fremder Programmtext | keiner |

## Teile des ESP-IDF

Auch das ESP-IDF wird zum Bauen geladen und liegt nicht im Repository. Diese Teile davon gelangen mit einer eigenen Lizenz in die Firmware:

| Bestandteil | Aufgabe im Radio | Herkunft und Lizenz | Beiliegender Text |
|---|---|---|---|
| Funkbibliotheken | WLAN, Bluetooth und Funkhardware | Espressif, Apache-2.0, nur als Binärdateien verfügbar | [Apache-2.0](licenses/Apache-2.0.txt) |
| Bluedroid | Bluetooth, auch die Kompression für die Übertragung | The Android Open Source Project, Broadcom und andere, Apache-2.0 | [Apache-2.0](licenses/Apache-2.0.txt) |
| Xtensa HAL und Startcode | Zugriff auf den Prozessor | Copyright 2003, 2006, 2010 Tensilica Inc., Copyright 1999-2015 Cadence Design Systems, Inc., MIT. Die Bibliothek `libxt_hal.a` gibt es nur als Binärdatei | [MIT](licenses/Xtensa-HAL-LICENSE.txt) |
| FreeRTOS | lässt mehrere Aufgaben nebeneinander laufen | Copyright 2021 Amazon.com, Inc. or its affiliates, Anpassung an den Prozessor Copyright 2015-2019 Cadence Design Systems, Inc., MIT | [MIT](licenses/FreeRTOS-LICENSE.txt) |
| lwIP | Netzwerkprotokolle | Copyright 2001-2004 Swedish Institute of Computer Science und andere, BSD | [BSD](licenses/lwIP-LICENSE.txt) |
| wpa_supplicant | Anmeldung im WLAN | Copyright 2002-2019 Jouni Malinen und Mitwirkende, BSD | [BSD](licenses/wpa_supplicant-LICENSE.txt) |
| Mbed TLS | Verschlüsselung für https | The Mbed TLS Contributors, Apache-2.0 oder GPL-2.0-or-later, hier unter Apache-2.0 verwendet | [Apache-2.0](licenses/Apache-2.0.txt) |
| Liste der Zertifizierungsstellen | prüft die Identität von https-Sendern | Mozilla, MPL-2.0. Die Liste ist die Datei `cacrt_all.pem` im [ESP-IDF](https://github.com/espressif/esp-idf/tree/release/v5.5/components/mbedtls/esp_crt_bundle) | [MPL-2.0](licenses/MPL-2.0.txt) |
| FatFs | liest die SD-Karte | Copyright 2022 ChaN, nach Art der BSD-Lizenz | [FatFs](licenses/FatFs-LICENSE.txt) |
| Treiber für SD-Karten | spricht mit der SD-Karte | Copyright 2006 Uwe Stuehler, Espressif, nach Art der ISC-Lizenz | [ISC](licenses/SD-MMC-LICENSE.txt) |
| http_parser | liest die Anfragen an die Weboberfläche | Joyent, Inc. und andere Mitwirkende an Node, MIT | [MIT](licenses/http_parser-LICENSE.txt) |
| TLSF | verwaltet den Arbeitsspeicher | Copyright 2006-2016 Matthew Conte, BSD-3-Clause | [BSD-3-Clause](licenses/TLSF-LICENSE.txt) |
| fastpbkdf2 | berechnet den Schlüssel für das WLAN | Joseph Birr-Pixton, CC0-1.0 (gemeinfrei) | [CC0-1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| UBSan-Laufzeit | meldet undefiniertes Verhalten, in der Firmware sind nur Spuren davon | Copyright 2016 Linaro Limited, Jiří Zárevúcky, BSD-2-Clause | [BSD-2-Clause](licenses/UBSan-LICENSE.txt) |
| Newlib | C-Standardbibliothek | Red Hat, Inc. und andere, mehrere Lizenzen nach Art der BSD-Lizenz | [Newlib](licenses/Newlib-LICENSE.txt) |
| libgcc und libstdc++ | Hilfsfunktionen des Compilers | Free Software Foundation, GPL-3.0 mit der GCC Runtime Library Exception, die den Einsatz in jedem Programm erlaubt | [Ausnahme](licenses/GCC-exception-3.1.txt), [GPL-3.0](../LICENSE) |

## Web-Flasher

Diese Teile stecken nur in der [Webseite, die die Firmware installiert](DEVELOPMENT.de.md#web-flasher), nicht in der Firmware:

| Bestandteil | Herkunft und Lizenz | Beiliegender Text |
|---|---|---|
| esptool-js 0.7.1 | Copyright 2019 Espressif Systems (Shanghai) CO LTD, [espressif/esptool-js](https://github.com/espressif/esptool-js), Apache-2.0. Überträgt die Firmware auf das Board und liegt unverändert in `webflasher/esptool-js/` | [Apache-2.0](../webflasher/esptool-js/LICENSE), [Herkunft und Prüfsummen](../webflasher/esptool-js/README.md) |
| pako 2.1.0 | Copyright 2014-2017 Vitaly Puzrin und Andrei Tuputcyn, Copyright 1995-2013 Jean-loup Gailly und Mark Adler, [nodeca/pako](https://github.com/nodeca/pako), MIT und Zlib. Packt die Firmware für die Übertragung und ist in esptool-js enthalten | [MIT](../webflasher/esptool-js/pako-LICENSE), [Zlib](../webflasher/esptool-js/pako-zlib-LICENSE) |

## Schriften und Symbole

| Bestandteil | Herkunft und Lizenz | Beiliegender Text |
|---|---|---|
| Adwaita Sans | Copyright 2016 The Inter Project Authors, 2015-2025 Renzhi Li, 2025 Jamie Gravendeel, 2025 Florian Müllner, [GNOME/adwaita-fonts](https://gitlab.gnome.org/GNOME/adwaita-fonts), SIL OFL 1.1. Als Bitmaps in `radio/main/fonts.c` enthalten, erzeugt mit `radio/tools/mkfont.py` | [OFL 1.1](licenses/OFL-1.1.txt) |
| Noto Sans | Copyright 2022 The Noto Project Authors, [notofonts/latin-greek-cyrillic](https://github.com/notofonts/latin-greek-cyrillic), SIL OFL 1.1. Nur in das PDF der Anleitung eingebettet, nicht in der Firmware | [OFL 1.1](licenses/OFL-1.1.txt) |
| Symbole auf dem Display und in der Weboberfläche | eigene Zeichnungen, DIYLAB-DE, GPL-3.0 | [GPLv3](../LICENSE) |

Die Weboberfläche bringt keine Schrift mit, sie benutzt die Schriften Deines Handys oder Rechners.

## Hinweis zum MP3-Dekoder

Die Free Software Foundation führt die RPSL als freie Lizenz, die sich nicht mit der GPL verträgt. CYD-Radio ergänzt die GPL-3.0 deshalb um eine [Zusatzerlaubnis](../ADDITIONAL-PERMISSION.md) nach Abschnitt 7. Sie erlaubt, CYD-Radio zusammen mit dem Helix MP3-Dekoder weiterzugeben, zum Beispiel als fertige Firmware, auch mit einer veränderten Fassung des Dekoders.

Der Dekoder bleibt ein eigener Teil unter seiner eigenen Lizenz, deren Bedingungen weiter einzuhalten sind. Sein Quellcode steht in der Komponente, die beim Bauen geladen wird, die Version steht in `radio/dependencies.lock`.

## Hinweis zu den Binärbibliotheken

Die Firmware enthält Bibliotheken, die das ESP-IDF nur als Binärdateien ohne Quellcode liefert. Das sind die Funkbibliotheken von Espressif für WLAN, Bluetooth und die Funkhardware unter der Apache-2.0 und die Prozessorbibliothek Xtensa HAL von Tensilica und Cadence unter der MIT-Lizenz. Eine zweite [Zusatzerlaubnis](../ADDITIONAL-PERMISSION.md) erlaubt deshalb, CYD-Radio zusammen mit diesen Bibliotheken weiterzugeben, ohne dass deren Quellcode beiliegen muss. Die Datei nennt die Bibliotheken einzeln.

Die beiden Erlaubnisse gelten für keine anderen Bibliotheken. Maßgeblich ist der englische Wortlaut dieser Datei.

[Nach oben](#lizenzen-und-herkunft) | [Dokumentation](../README.de.md#dokumentation) | [Entwicklung](DEVELOPMENT.de.md)
