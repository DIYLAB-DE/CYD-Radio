# Weboberfläche

**Language / Sprache: [English](WEB-INTERFACE.md) | Deutsch**

[CYD-Radio](../README.de.md) > [Dokumentation](../README.de.md#dokumentation) > Weboberfläche

[Öffnen](#öffnen) | [Hören](#hören) | [Senderliste](#senderliste) | [Export und Import](#export-und-import) | [Ton](#ton) | [Display und Screenshot](#display-und-screenshot) | [WLAN](#wlan) | [Zeitzone, Info und Neustart](#zeitzone-info-und-neustart) | [Sicherheit](#sicherheit)

## Öffnen

Handy oder Rechner müssen im selben WLAN sein wie das Radio. Die Adresse steht am Radio im Menü unter **WLAN**, zum Beispiel `http://192.168.1.23`. Gib sie im Browser mit `http://` davor ein. In vielen Heimnetzen geht auch der Name `http://cyd-radio`.

![Weboberfläche am Rechner mit laufendem Sender, Favoriten und allen Sendern](images/web-radio-de.png)

Die Seite hat vier Bereiche: **Radio**, **Ton**, **Display** und **System**. Die Tasten dafür stehen oben. Oben rechts siehst Du den Zustand von Bluetooth und WLAN. Geprüft ist die Seite in Chrome, an einem echten Handy bisher nur das Sortieren.

<img src="images/web-phone-de.png" alt="Weboberfläche am Handy" width="320">

Was Du hier änderst, ändert sich auch auf dem Display des Radios und umgekehrt. Die Seite fragt das Radio alle fünf Sekunden, eine Änderung am Gerät erscheint also manchmal einen Moment später.

## Hören

Der laufende Sender steht immer oben. Die Pfeile gehen zum vorigen und zum nächsten Sender, die Taste dazwischen hält die Wiedergabe an und startet sie. Die Lautstärke hat 20 Schritte, tippe auf ein Segment oder benutze Minus und Plus. Der Stern macht den Sender zum Favoriten.

Darunter stehen die **Favoriten** als Tasten mit ihren Kurznamen, dann **alle Sender**. Ein Tipp startet einen Sender.

Ist am Radio die SD-Karte gewählt, zeigt die Seite Titel und Album, und eine vierte Taste schaltet die Zufallswiedergabe ein und aus. Ordner und Titel wählst Du auf dem Display des Radios. Ein Tipp auf einen Sender führt zurück zum Radio.

![Weboberfläche, während die SD-Karte spielt](images/web-card-de.png)

## Senderliste

Die Liste hat 70 feste Plätze. Im neuen Radio sind alle belegt. Das Suchfeld findet Sender nach ihrem Namen.

### Bearbeiten

**Bearbeiten** ergänzt jede Zeile um einen Stern und einen Stift. Der Stern ändert die Favoriten sofort. Der Stift öffnet den Sender.

![Senderliste beim Bearbeiten, mit Stern und Stift in jeder Zeile](images/web-edit-de.png)

- Der **Name** steht auf dem Display und in den Listen.
- Die **Adresse** beginnt mit `http://` oder `https://`. Möglich ist die Adresse eines MP3-Streams oder einer Wiedergabeliste (`.m3u`, `.pls`).
- Der **Kurzname** steht auf der Taste bei den Favoriten. Er darf leer bleiben.
- **Platz leeren** entfernt den Sender. Leere Plätze werden beim Wechseln übersprungen.

Umlaute, Buchstaben mit Akzent und Zeichen anderer Schriften brauchen mehr Platz als einfache, die Grenzen der Felder sind damit früher erreicht.

**Welche Adresse?** Das Radio spielt MP3. Viele Sender, die AAC senden, bieten auch einen MP3-Stream an, seine Adresse steht meist auf ihrer Webseite. Hörst Du über Bluetooth, nimm eine Adresse mit `http://` und am besten 128 oder 192 kbit/s. Adressen mit `https://` spielen nur über den [DAC](INSTALLATION.de.md#dac-anschließen).

Änderst Du die Adresse des Senders, der gerade spielt, startet das Radio ihn sofort neu.

### Sortieren

**Sortieren** öffnet die Liste zum Verschieben. Zieh einen Sender am Griff an die neue Stelle. Oder tippe einen Sender an und dann seinen neuen Platz. **Speichern** übernimmt die neue Reihenfolge, **Abbrechen** verwirft sie. Der laufende Sender spielt weiter.

![Sortieren der Senderliste](images/web-sort-de.png)

Wurde die Liste inzwischen an anderer Stelle geändert, zum Beispiel an einem zweiten Handy, sagt die Seite es. So überschreibt keine Änderung die andere.

## Export und Import

**Exportieren** speichert die Senderliste als Datei auf Deinem Handy oder Rechner. Das ist Deine Sicherung, zum Beispiel vor einer neuen ersten Installation.

**Importieren** lädt eine solche Datei. Die Seite prüft sie zuerst und zeigt, wie viele Sender und Favoriten sie enthält und welche Plätze sich ändern. Erst **Übernehmen** ersetzt die bisherige Liste. Stimmt etwas mit der Datei nicht, nennt die Seite den Grund, und die Liste bleibt, wie sie ist.

- Die Datei hat ein gemeinsames Format für 70 Sender, das auch andere Radios benutzen können. Der Austausch mit einem anderen Gerät ist noch nicht geprüft.
- Sender, die dieses Radio nicht spielen kann, bleiben unverändert in der Liste und im Export.
- Bei mehr als zehn Favoriten gibt die Seite beim Exportieren einen Hinweis, denn andere Radios lehnen eine solche Liste möglicherweise ab.

## Ton

![Bereich für den Ton mit der Auswahl der Ausgabe und dem Bluetooth-Gerät](images/web-sound-de.png)

- **Tonausgabe** wechselt zwischen Bluetooth und DAC.
- **Gerät suchen** sucht bis zu einer Minute nach Lautsprechern und Kopfhörern. Mach das Gerät vorher zum Koppeln bereit und tippe es in der Liste an.
- **Vergessen** entfernt das Gerät.

## Display und Screenshot

![Bereich für das Display mit Screenshot, Helligkeit, Bildlage und Sprache](images/web-display-de.png)

Die Seite zeigt ein echtes Bild des Displays, zurückgelesen aus dem Display selbst. **Neu aufnehmen** macht ein neues, **Als PNG speichern** legt es ab. Das dauert rund zwei Sekunden und unterbricht den Ton nicht. Ist das Radio zu beschäftigt, sagt es das, versuch es dann etwas später noch einmal.

Daneben stellst Du die Helligkeit ein, drehst das Bild um 180 Grad und wechselst die Sprache. Es ist dieselbe Sprache wie auf dem Display.

<img src="images/web-phone-display-de.png" alt="Derselbe Bereich auf dem Handy" width="320">

## WLAN

![Bereich für das System mit WLAN, Zeitzone und Info](images/web-system-de.png)

Unter **System** öffnet **Anderes WLAN** das Formular für ein anderes Netz. Tippe auf **WLANs suchen** oder gib den Namen ein, trage das Passwort ein und tippe auf **Verbinden**.

![Formular für ein anderes WLAN mit den gefundenen Netzen](images/web-wifi-de.png)

- Die Suche unterbricht den Ton für rund drei Sekunden, weil die Antenne so lange auf anderen Kanälen hört.
- Klappt es mit dem neuen Netz nicht, kehrt das Radio in das bisherige zurück. Diese Rückkehr ist am Board noch nicht geprüft. Richte das WLAN im Zweifel [am Display](USER-GUIDE.de.md#in-ein-anderes-wlan-wechseln) ein.
- Im neuen Netz hat das Radio meist eine andere Adresse. Du findest sie auf seinem Display unter **WLAN**.

## Zeitzone, Info und Neustart

Die **Zeitzone** ist dieselbe Einstellung wie auf dem Display. **Info** zeigt die Version, die Adresse, die MAC-Adresse und die Zahl der MP3-Dateien auf der Karte. **Radio neu starten** schaltet das Radio aus und wieder ein, alle Einstellungen bleiben erhalten.

## Sicherheit

- **Es gibt kein Passwort.** Jeder in Deinem WLAN kann das Radio bedienen. In einem gemeinsam genutzten WLAN kann ein Gastnetz es von anderen trennen.
- **Mach das Radio nicht aus dem Internet erreichbar.** Richte keine Portweiterleitung dorthin ein.
- **Fremde Webseiten können das Radio nicht steuern.** Es nimmt Änderungen nur von seiner eigenen Seite an. Warum das nötig ist, erklärt das [Funktionsprinzip](HOW-IT-WORKS.de.md#wer-etwas-ändern-darf).
- **Die Übertragung ist nicht verschlüsselt.** Trägst Du hier ein neues WLAN ein, geht das Passwort durch Dein jetziges Netz. Das Radio zeigt es nie wieder an und schreibt es nicht in sein Log.

[Nach oben](#weboberfläche) | [Dokumentation](../README.de.md#dokumentation) | [Bedienung](USER-GUIDE.de.md) | [Hilfe](TROUBLESHOOTING.de.md)
