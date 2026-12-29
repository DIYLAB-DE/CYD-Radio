# Hilfe

**Language / Sprache: [English](TROUBLESHOOTING.md) | Deutsch**

[CYD-Radio](../README.de.md) > [Dokumentation](../README.de.md#dokumentation) > Hilfe

[Installieren](#installieren) | [Meldungen auf dem Display](#meldungen-auf-dem-display) | [Touch und Bild](#touch-und-bild) | [WLAN](#wlan) | [Bluetooth](#bluetooth) | [DAC](#dac) | [Ton](#ton) | [SD-Karte](#sd-karte) | [Weboberfläche](#weboberfläche) | [Häufige Fragen](#häufige-fragen) | [Es hilft nichts](#es-hilft-nichts)

## Installieren

| Was Du siehst | Ursache und Abhilfe |
|---|---|
| Das Board fehlt in der Liste des Browsers, oder `esptool` findet keinen Anschluss | Oft führt das Kabel nur Strom, nimm ein anderes. Fehlt das Board auch mit einem guten Kabel, installiere den Treiber für seinen USB-Wandler CH340 |
| Unter Linux antwortet das Board nie, oder `esptool` meldet `Permission denied` | Dein Benutzerkonto darf nicht auf den Anschluss zugreifen. Auf vielen Distributionen hilft `sudo usermod -aG dialout $USER`, danach neu anmelden. Ein Browser aus Flatpak oder Snap kann zusätzlich gesperrt sein, nimm dann einen aus den Paketen der Distribution |
| `esptool` meldet `Failed to connect` | Schließe andere Programme, die den Anschluss benutzen. Hilft das nicht, zieh das Kabel ab, halte die Taste **BOOT** auf dem Board gedrückt, steck das Kabel wieder ein und lass die Taste los. Starte die Installation dann noch einmal |
| Die Installation scheitert, seit ein DAC angeschlossen ist | Zieh den Strom ab und nimm für die Installation die Ader von Buchse **P1** ab. Sie liegt auf derselben Leitung wie der USB-Wandler |
| Die Übertragung bricht ab | Nimm ein anderes Kabel oder einen anderen USB-Anschluss. Klicke im Web-Flasher auf **Erneut versuchen**, der nächste Versuch läuft von selbst langsamer. Lass bei `esptool` die Angabe `--baud 460800` weg |
| Das Display bleibt nach der Installation dunkel, oder das Board startet immer wieder neu | Zieh das Board ab und steck es wieder ein. Hilft das nicht, wiederhole die [erste Installation](INSTALLATION.de.md#erste-installation) und achte auf die Adresse `0x0` |
| Nach einem Update mit `esptool` geht nichts mehr | Die Update-Datei gehört an die Adresse `0x20000`. Wurde sie woandershin geschrieben, hilft nur die erste Installation, sie löscht die gespeicherten Daten |

### Meldungen im Web-Flasher

| Meldung | Was Du tun kannst |
|---|---|
| **Dieser Browser kann nicht auf das Board zugreifen** | Öffne die Seite am Rechner in einer aktuellen Fassung von Chrome, Edge oder Firefox |
| **Es wurde kein Anschluss gewählt** | Das Fenster des Browsers wurde ohne Auswahl geschlossen. Klicke auf **Erneut versuchen** und wähle den Anschluss des Boards |
| **Das Board antwortet nicht** | Schließe andere Programme, die den Anschluss benutzen, zum Beispiel einen seriellen Monitor. Hilft das nicht, benutze die Taste **BOOT** wie oben beschrieben |
| **Auf diesem Board sitzt ein ...** | Das Board hat einen anderen Chip. CYD-Radio läuft nur auf Boards mit dem einfachen ESP32 |
| **Dieses Board hat ... MB Flash-Speicher, CYD-Radio braucht 4 MB** | Die Firmware passt nicht auf dieses Board |
| **Wahrscheinlich ist es ein anderes Board** | Der Flash ist größer als beim ESP32-2432S028R. Klicke auf **Abbrechen**, wenn mehrere Boards angeschlossen sind und Du das falsche gewählt hast |
| **Die Größe des Flash-Speichers ließ sich nicht lesen** | Versuche es noch einmal, am besten mit einem anderen Kabel |
| **Die Firmware ließ sich nicht finden**, **nicht vollständig laden**, **ist beschädigt** | Prüfe die Internetverbindung, lade die Seite neu und versuche es noch einmal. Auf das Board wurde nichts geschrieben |
| **Die Übertragung ist abgebrochen**, **Die Verbindung zum Board ist weg** | Steck das Kabel fest ein oder nimm ein anderes, dann klicke auf **Erneut versuchen** |
| **Auf dem Board steht nicht das, was geschrieben wurde** | Versuche es noch einmal, am besten mit einem anderen Kabel. Kommt die Meldung immer wieder, ist vielleicht der Flash des Boards defekt |

Eine abgebrochene Installation schadet dem Board nicht, Du kannst sie beliebig oft wiederholen. Bei einem unerwarteten Fehler hilft das Protokoll ganz unten auf der Seite. Es enthält die MAC-Adresse des Boards, entferne sie, bevor Du es veröffentlichst.

## Meldungen auf dem Display

Meldungen erscheinen in der Hauptansicht anstelle von Interpret und Titel. Klappt etwas nicht, ist die erste Zeile gelb, und die zweite sagt, was Du tun kannst.

| Meldung | Bedeutung | Was zu tun ist |
|---|---|---|
| **Noch kein WLAN eingerichtet** | es ist kein Netz gespeichert | WLAN einrichten, siehe [Installation](INSTALLATION.de.md#wlan-einrichten) |
| **WLAN wird verbunden...**, **Keine Verbindung zum WLAN** | das Radio erreicht das gespeicherte Netz nicht und versucht es weiter | bleibt es dabei, siehe [WLAN](#wlan) |
| **Noch kein Bluetooth-Gerät gewählt** | es ist kein Lautsprecher ausgewählt | im Menü **Bluetooth** öffnen und **Gerät suchen** wählen |
| **Bluetooth wird verbunden...** | das Radio ruft den Lautsprecher an | einen Augenblick warten |
| **Bluetooth-Gerät nicht erreichbar** | der Lautsprecher antwortet nicht | das Gerät einschalten und näher heranholen, siehe [Bluetooth](#bluetooth) |
| **Das Radio gibt keinen Ton aus** | die Tonausgabe ließ sich nicht starten | das Radio aus- und wieder einschalten |
| **Kein Sender gewählt** | in der Liste ist nichts ausgewählt | unten rechts die Liste öffnen und einen Sender wählen |
| **Verbindet...**, **Lädt...** | der Sender wird geöffnet | einen Augenblick warten |
| **Dieser Sender spielt hier nicht** mit **Er sendet kein MP3** | der Sender benutzt ein anderes Format, meistens AAC | eine MP3-Adresse des Senders suchen |
| **Dieser Sender spielt hier nicht** mit **Seine Adresse ist nicht gültig** | die Adresse ist falsch | sie in der [Weboberfläche](WEB-INTERFACE.de.md#bearbeiten) berichtigen |
| **Dieser Sender spielt hier nicht** mit **Er spielt nur über den DAC** | die Adresse beginnt mit `https://`, und der Ton geht über Bluetooth | eine Adresse mit `http://` suchen oder einen DAC benutzen |
| **Sender nicht gefunden** | der Name des Servers ist unbekannt | die Adresse prüfen. Sind alle Sender betroffen, fehlt die Verbindung zum Internet |
| **Sender nicht erreichbar** | der Server antwortet nicht | später versuchen oder die Adresse prüfen |
| **Der Sender meldet einen Fehler** | der Server antwortet, liefert aber keinen Ton | die Adresse ist oft veraltet, die aktuelle suchen |
| **Der Sender liefert nichts** | die Verbindung steht, aber es kommen keine Daten | später versuchen |
| **Verbindung zum Sender getrennt** | der Sender hat die Verbindung beendet | das Radio verbindet sich von selbst wieder |
| **Keine sichere Verbindung möglich** | die Verschlüsselung mit einem Sender mit `https://` kam nicht zustande | später versuchen oder eine Adresse mit `http://` suchen |
| **Der Sender startet nicht** | der Speicher reichte für den Start nicht | das Radio versucht es von selbst noch einmal. Bleibt es dabei, aus- und wieder einschalten |

Nach einem Fehler wartet das Radio zwischen einer halben Sekunde und 15 Sekunden bis zum nächsten Versuch. Kann es einen Sender gar nicht spielen, versucht es ihn nicht noch einmal, denn das würde nichts ändern.

Die Meldungen des SD-Players stehen unter [SD-Karte](#sd-karte).

## Touch und Bild

**Das Radio reagiert neben meinem Finger.** Wähle im Menü **Einstellungen** und dann **Touch einstellen**. Tippe mit einem stumpfen Stift auf die vier Kreuze und halte jedes Mal kurz. Kommst Du nicht mehr auf diese Seite, weil nichts da ist, wo es sein sollte, setzt die erste Installation auch den Touch zurück. Sie löscht alle gespeicherten Daten.

**Eine Taste reagiert nicht.** Der Touchscreen braucht Druck, und nur ein Finger zählt. Drücke etwas fester oder nimm den Fingernagel.

**Das Bild steht auf dem Kopf.** Wähle im Menü **Einstellungen** und dann **Bild drehen**.

**Das Bild ist gespiegelt, die Farben sind falsch, oder es bleibt weiß.** Dein Board hat wahrscheinlich einen anderen Display-Baustein. Geprüft ist das Radio nur auf dem ESP32-2432S028R mit dem ILI9341. Woran Du es erkennst, steht auf der [Startseite](../README.de.md).

## WLAN

**Mein Netz steht nicht in der Liste.** Der ESP32 empfängt nur WLAN mit 2,4 GHz. Ist an Deinem Router nur 5 GHz eingeschaltet, findet das Radio das Netz nicht. Den Namen eines versteckten Netzes kannst Du auch von Hand eintippen. Die Liste fasst bis zu 12 Netze.

**Die Verbindung scheitert, obwohl das Passwort stimmt.** Groß- und Kleinschreibung zählen, auch im Namen. Lässt Dein Router nur bekannte Geräte zu, gib dort die MAC-Adresse des Radios frei. Sie steht bei der Einrichtung auf dem Display und unter **Info**. Netze, die außer dem Passwort auch einen Benutzernamen verlangen, wie in vielen Firmen und Hochschulen, werden nicht unterstützt.

**Die Seite `http://192.168.4.1` öffnet sich nicht.** Prüfe, ob das Handy noch mit dem WLAN **CYD-Radio** verbunden ist. Manche Handys verlassen ein WLAN ohne Internet von selbst. Schalte dann für die Einrichtung die mobilen Daten aus. Die Adresse beginnt mit `http://`, nicht mit `https://`. Das WLAN des Radios können höchstens zwei Geräte gleichzeitig benutzen.

**Das Netz bei mir hat sich geändert.** Siehe [Bedienung](USER-GUIDE.de.md#in-ein-anderes-wlan-wechseln).

## Bluetooth

**Mein Lautsprecher erscheint nicht in der Suche.** Er muss zum Koppeln bereit sein, Einschalten allein genügt nicht. Ist er mit einem Handy verbunden, sehen ihn andere oft nicht, trenne ihn also zuerst dort. Die Liste fasst bis zu acht Geräte.

**Er wird gefunden, verbindet sich aber nicht.** Lösche die Kopplung am Gerät, wähle auf der Seite **Bluetooth** des Radios **Vergessen** und suche noch einmal. Ein Gerät, das nach einer PIN fragt, bekommt vom Radio `0000`.

**Nach dem Einschalten bleibt es bei "Bluetooth wird verbunden...".** Manche Lautsprecher verbinden sich zuerst mit dem Handy, mit dem sie zuletzt benutzt wurden. Trenne ihn dort. Geht es nach einer Minute immer noch nicht, schalte den Lautsprecher aus und wieder ein.

**Mein Handy erscheint nicht in der Liste.** Handys senden Ton, sie nehmen keinen an. Das Radio braucht einen Lautsprecher oder Kopfhörer.

**Die Lautstärketasten des Lautsprechers ändern die Anzeige nicht.** Nicht jedes Gerät meldet seine Lautstärke. Das Radio macht den Ton dann selbst leiser, und beide Regler arbeiten unabhängig voneinander.

## DAC

**Über den DAC ist nichts zu hören.** Prüfe in dieser Reihenfolge:

1. Ist im Menü unter **Ton** der **DAC** gewählt?
2. Ist die Lautstärke des Radios über 0, und ist am Verstärker der richtige Eingang gewählt?
3. Sitzen alle fünf Adern so, wie es die Tabelle in der [Installation](INSTALLATION.de.md#dac-anschließen) zeigt? Zieh das USB-Kabel ab, bevor Du sie anfasst.
4. Hat das Modul einen Pin `SCK` oder `MCK`, ist er mit `GND` verbunden?

**Nach dem Einschalten ist der DAC leiser als vorher.** Das soll so sein. Das Radio beginnt höchstens mit Schritt 7 von 20, weil es nicht weiß, wie laut der Verstärker eingestellt ist.

**Am Rechner kommt nichts Lesbares mehr an.** Solange der DAC spielt, benutzt er die Leitung für die Meldungen an den Rechner. Das ist normal.

## Ton

**Der Ton setzt über Bluetooth ab und zu aus.** Dafür gibt es drei häufige Ursachen:

1. Schwaches WLAN. Wie gut der Empfang ist, zeigt das Menü unter **WLAN**. Ist er schwach, stell das Radio näher an den Router.
2. Schwaches Bluetooth. Wände und Menschen sind dem Signal im Weg. Stell das Radio näher an den Lautsprecher.
3. Ein Sender mit hoher Datenrate. Bei 320 kbit/s sind über Bluetooth Aussetzer möglich, vor allem bei viel Betrieb im WLAN. Eine Adresse desselben Senders mit 128 oder 192 kbit/s macht es dem Radio leichter. Über den DAC sind 320 kbit/s kein Problem.

WLAN und Bluetooth teilen sich auf diesem Board eine Antenne. Warum das so empfindlich ist, beschreibt das [Funktionsprinzip](HOW-IT-WORKS.de.md#eine-antenne-für-zwei-funksysteme).

**Der Sender spielt laut Anzeige, aber es ist nichts zu hören.** Prüfe, ob die Lautstärke auf 0 steht, am Radio und am Lautsprecher. Bleibt die Pegelanzeige dunkel, sendet der Sender vielleicht Stille, oder er benutzt MP3 ohne Angabe der Datenrate ("Free Format"), das überspringt das Radio.

**Der Senderwechsel dauert einen Augenblick.** Das Radio wartet 0,7 Sekunden, ob Du weiterschaltest, dann verbindet es sich und sammelt zuerst einen kleinen Vorrat.

**Der Ton setzt aus, wenn ich nach Netzen suche.** Das ist normal. Während der Suche hört die Antenne auf anderen Kanälen, der kleine Vorrat läuft leer.

## SD-Karte

| Meldung | Bedeutung | Was zu tun ist |
|---|---|---|
| **Keine SD-Karte** | das Radio erkennt keine Karte | die Karte ganz hineinschieben. Solange diese Seite offen ist, sucht das Radio weiter danach |
| **Karte nicht lesbar** | die Karte hat ein Format, das das Radio nicht kennt, meistens exFAT | sie mit FAT32 formatieren, siehe [Installation](INSTALLATION.de.md#sd-karte-vorbereiten). Das löscht alles darauf |
| **Keine MP3-Dateien** | auf der Karte ist keine MP3-Datei | MP3-Dateien darauf kopieren. Andere Formate werden nicht gespielt |
| **Keine Musik in diesem Ordner** | weder im Ordner noch in den Ordnern darunter liegen MP3-Dateien | einen anderen Ordner wählen |
| **Titel nicht spielbar** | die Datei ist beschädigt oder trotz ihres Namens keine MP3-Datei | das Radio macht nach zwei Sekunden mit dem nächsten Titel weiter |
| **Titel nicht gefunden** | die Datei ist nicht mehr an ihrem Platz | einen anderen Titel aus der Liste wählen |
| **SD-Karte nicht mehr da** | die Karte wurde herausgenommen oder antwortet nicht mehr | sie wieder einstecken |
| **Ordner zu Ende**, **Ende der SD-Karte** | alles ist gespielt | das Dreieck beginnt wieder von vorn |

**Die angezeigte Länge stimmt nicht, oder ein Sprung landet neben der Stelle.** Bei Dateien mit wechselnder Datenrate braucht das Radio die Übersicht, die die meisten Programme an den Anfang der Datei schreiben. Fehlt sie, kann es nur mit dem Durchschnitt rechnen.

**Die Titel stehen in der falschen Reihenfolge.** Das Radio sortiert nach dem Dateinamen, nicht nach der Titelnummer in den Angaben der Datei. Setze die Nummer an den Anfang der Dateinamen. Eine führende Null ist nicht nötig, `2` kommt vor `10`.

## Weboberfläche

**Die Seite öffnet sich nicht.** Handy und Radio müssen im selben WLAN sein. Ein Gastnetz ist meistens vom übrigen Netz getrennt. Die Adresse kann sich geändert haben, die aktuelle steht im Menü unter **WLAN**. Tippe `http://` davor, manche Browser versuchen sonst zuerst `https://`.

**Die Seite ist langsam oder zeigt "Keine Verbindung zum Radio."** Das Radio bearbeitet eine Anfrage nach der anderen und kümmert sich zuerst um den Ton. Schließe andere Fenster, in denen die Seite offen ist.

**"Die Senderliste wurde inzwischen geändert."** Die Liste wurde an einer anderen Stelle geändert. Die Seite hat die neue schon geladen, wiederhole Deine Änderung.

**"Das Radio ist gerade zu beschäftigt für einen Screenshot."** Beim Spielen ist nicht genug Speicher frei. Versuche es nach einem Augenblick noch einmal oder halte die Wiedergabe an.

## Häufige Fragen

**Kann ich den Lautsprecheranschluss auf dem Board benutzen?** Nein. Diese Firmware benutzt den Verstärker auf dem Board nicht. Der Ton geht über Bluetooth oder an einen DAC.

**Läuft es auf einem CYD mit anderem Display oder in anderer Größe?** Das ist nicht geprüft, und es gibt dafür keine Unterstützung. Was darüber bekannt ist, steht auf der [Startseite](../README.de.md).

**Läuft es mit einem Akku?** Das ist nicht geprüft. Das Board braucht 5 Volt, üblicherweise über seine USB-Buchse.

**Warum spielt es nach dem Einschalten nicht von selbst?** Das ist so vorgesehen. Der letzte Sender ist ausgewählt, ein Tipp auf das Dreieck genügt.

**Braucht das Radio ein Konto oder eine App?** Nein. Es verbindet sich direkt mit dem Sender, den Du gewählt hast. Die Weboberfläche kommt vom Radio selbst.

**Wie setze ich alles zurück?** Wiederhole die [erste Installation](INSTALLATION.de.md#erste-installation) mit `esptool` und `--erase-all`. Das löscht WLAN, Kopplung, Senderliste und Einstellungen. Der Web-Flasher eignet sich dafür nicht, er lässt die gespeicherten Daten auf einem Board mit CYD-Radio stehen.

**Wie bekomme ich die ursprüngliche Senderliste zurück?** Nur, indem Du alles zurücksetzt. Exportiere die Liste vor größeren Änderungen in der [Weboberfläche](WEB-INTERFACE.de.md#export-und-import).

## Es hilft nichts

Sieh Dir die [Grenzen](../README.de.md#grenzen-dieser-fassung) und die offenen Meldungen im [Projekt auf GitHub](https://github.com/DIYLAB-DE/CYD-Radio/issues) an. Für eine neue Meldung helfen die Version (Menü, **Info**), die Adresse des Senders, das Modell des Lautsprechers und das, was auf dem Display steht. Mehr verrät das Log des seriellen Anschlusses, siehe [Entwicklung](DEVELOPMENT.de.md#serielle-konsole). Es ist deutsch und enthält den Namen Deines WLANs und Adressen von Geräten, entferne sie also, bevor Du es veröffentlichst.

[Nach oben](#hilfe) | [Dokumentation](../README.de.md#dokumentation) | [Installation](INSTALLATION.de.md) | [Bedienung](USER-GUIDE.de.md)
