# Funktionsprinzip

**Language / Sprache: [English](HOW-IT-WORKS.md) | Deutsch**

[CYD-Radio](../README.de.md) > [Dokumentation](../README.de.md#dokumentation) > Funktionsprinzip

[Das Problem](#das-problem) | [Überblick](#überblick) | [Antenne](#eine-antenne-für-zwei-funksysteme) | [WLAN](#der-weg-ins-wlan) | [Speicher](#wohin-der-speicher-geht) | [Weg des Tons](#der-weg-des-tons) | [Sender](#den-sender-empfangen) | [Bluetooth-Quelle](#das-radio-als-bluetooth-quelle) | [DAC](#der-dac-als-zweiter-weg) | [Zwei Taktgeber](#zwei-taktgeber) | [Dekoder](#der-dekoder-nur-bei-bedarf) | [Speicher am Stück](#speicher-am-stück) | [Senderwechsel](#sender-wechseln-ohne-aufzuräumen) | [Funkstörung](#wenn-die-funkverbindung-stockt) | [SD-Karte](#musik-von-der-sd-karte) | [Stille Reserven](#stille-reserven) | [Display](#ein-display-ohne-bildspeicher) | [Weboberfläche](#eine-weboberfläche-ohne-beiwerk) | [https und AAC](#warum-https-den-dac-braucht-und-aac-fehlt) | [Messwerte](#messwerte)

Diese Seite erklärt die Gedanken hinter dem Radio, Programmierkenntnisse sind dafür nicht nötig. Bei den wichtigen Zahlen steht, woher sie kommen: am Board **gemessen**, **berechnet** oder aus dem **Quellcode**. 1 KB sind 1.024 Byte.

## Das Problem

CYD-Radio muss sechs Dinge gleichzeitig tun:

1. einen MP3-Stream über **WLAN** empfangen oder von der **SD-Karte** lesen, ohne Unterbrechung,
2. die MP3-Daten zu Ton **dekodieren**,
3. diesen Ton gleichmäßig abliefern, über **Bluetooth** oder an einen **DAC**,
4. das **Display** zeichnen und auf den **Touch** achten,
5. eine **Weboberfläche** bereitstellen,
6. und trotzdem sofort reagieren, wenn jemand eine Taste drückt.

Ein Handy schafft das mühelos, es hat aber auch mehrere Gigabyte Arbeitsspeicher. Der ESP32 auf dem Cheap Yellow Display hat 520 KB. Viele Boards mit diesem Chip tragen zusätzlich einen Speicherbaustein mit mehreren Megabyte (PSRAM). Dieses hat keinen.

Die Rechenzeit ist nicht das Problem. Selbst bei 320 kbit/s belegt der Dekoder nur rund ein Fünftel von einem der beiden Prozessorkerne. Knapp ist der **Arbeitsspeicher**, und gleich danach die **eine Antenne**, die sich WLAN und Bluetooth teilen müssen. Fast alles auf dieser Seite handelt davon, mit wenig Speicher auszukommen, ohne dass man es dem Ton anmerkt.

## Überblick

```mermaid
flowchart TB
    TCH[Touch] --> CTL
    WEB[Weboberfläche] --> CTL
    KEY[Tasten am Lautsprecher] --> CTL
    CON[Serielle Konsole] --> CTL
    CTL["Steuerung<br>ein Task entscheidet"]
    CTL --> RAD["Wiedergabe<br>Sender oder SD-Karte, Puffer, Dekoder"]
    CTL --> OUT["Tonausgabe<br>Bluetooth oder DAC"]
    CTL --> NET["WLAN<br>Heimnetz oder Einrichtung"]
    CTL --> UI[Display]
    CTL --> SET["Gespeicherte Werte<br>und Senderliste"]
    RAD -->|Ton| OUT
```

Es gibt vier Wege, das Radio zu bedienen, aber nur eine Stelle, die seinen Zustand ändert. Touch, Weboberfläche, Tasten am Lautsprecher und Konsole geben nur Aufträge ab, zum Beispiel "nächster Sender" oder "Lautstärke 9". Ein einziger Task, die Steuerung, erledigt sie nacheinander. So können zwei Quellen nie im selben Augenblick dasselbe ändern, und keine davon braucht eine eigene Logik.

Die Arbeit ist auf die beiden Prozessorkerne verteilt. WLAN und Bluetooth laufen auf Kern 0. Musik holen, dekodieren, Steuerung und Display laufen auf Kern 1.

## Eine Antenne für zwei Funksysteme

WLAN und Bluetooth benutzen beide das Band bei 2,4 GHz. Der ESP32 hat dafür nur ein Funkteil und eine Antenne. Er kann also nicht beide im selben Augenblick bedienen, sondern schaltet sehr schnell hin und her. Die Zeit verteilt ein Teil der WLAN- und Bluetooth-Bibliotheken von Espressif.

Das hat Folgen:

- **Jede Seite bekommt nur einen Teil der Zeit.** Was in der Zwischenzeit nicht ankommt, muss noch einmal gesendet werden.
- **Störungen auf einer Seite treffen die andere.** Ist der Lautsprecher am Rand seiner Reichweite, wiederholt Bluetooth seine Pakete und belegt die Antenne länger.
- **Auch der Betrieb anderer Geräte zählt.** Schickte ein Rechner im selben WLAN 100 Pakete je Sekunde an alle Geräte, fehlten einem Sender mit 320 kbit/s über Bluetooth rund 4,7 von 12 Sekunden Ton. Bei 25 Paketen je Sekunde fehlte nichts. Über den DAC, also ohne Bluetooth, fehlte auch bei 100 nichts (alles gemessen).
- **Eine Suche nach Netzen unterbricht den Ton** für rund drei Sekunden, weil die Antenne dafür auf anderen Kanälen hören muss. Das Radio sucht deshalb nur, wenn Du es verlangst.

Diese Grenze hebt kein Programm auf. Es kann nur dafür sorgen, dass kurze Lücken überbrückt werden und längere keinen Schaden anrichten. Wer 320 kbit/s ohne Aussetzer hören will, ist mit dem DAC besser bedient.

## Der Weg ins WLAN

Beim Einschalten prüft das Radio, ob es ein Netz kennt.

**Wenn ja**, meldet es sich wie ein gewöhnliches Gerät unter dem Namen `cyd-radio` an. Es sucht auf allen Kanälen und nimmt den Zugangspunkt mit dem stärksten Signal, das ist wichtig in einem Haus mit mehreren Zugangspunkten gleichen Namens. Reißt die Verbindung ab, versucht es das Radio nach drei Sekunden wieder, so oft wie nötig. Die Wiedergabe wartet so lange und geht dann von selbst weiter.

**Wenn nein**, wird es selbst zum Zugangspunkt mit dem Namen **CYD-Radio**. Der ESP32 kann gleichzeitig Zugangspunkt und Gerät in einem anderen Netz sein, und die Einrichtung braucht beides: Dein Handy bleibt mit dem Radio verbunden, während das Radio nach Netzen sucht und das Passwort ausprobiert.

```mermaid
sequenceDiagram
    participant P as Handy
    participant R as Radio
    participant H as Heimnetz
    P->>R: verbindet sich mit "CYD-Radio", öffnet 192.168.4.1
    R->>H: sucht nach Netzen
    R-->>P: Seite mit bis zu 12 Netzen
    P->>R: Netz und Passwort
    R->>H: bis zu drei Versuche
    alt verbunden
        H-->>R: Adresse im Heimnetz
        Note over R: meldet es auf dem Display,<br>schließt dann sein eigenes WLAN
    else nicht verbunden
        Note over R: meldet es auf dem Display,<br>sein eigenes WLAN bleibt offen
    end
```

Während der Einrichtung spielt nichts, der Speicher für den Dekoder steht also den beiden Netzen zur Verfügung. Die Zugangsdaten speichert der WLAN-Treiber von Espressif. Das Radio reicht das Passwort weiter und leert danach den Puffer, in dem es ankam.

**Geschwindigkeit wird gegen Speicher getauscht.** Ein Sender mit 128 kbit/s liefert 16 KB je Sekunde, viel weniger, als WLAN schafft. Der Treiber bekommt deshalb kleine Puffer: vier feste und bis zu acht zusätzliche für den Empfang. Das Zusammenfassen mehrerer Pakete zu einem großen, das WLAN schnell macht, ist abgeschaltet, ebenso das neuere Netzwerkprotokoll IPv6.

## Wohin der Speicher geht

520 KB klingen nach genug für ein Radio. Das meiste davon ist aber schon vergeben, bevor etwas spielt:

| Teil | Größe | Herkunft der Zahl |
|---|---:|---|
| Gesamter Arbeitsspeicher des ESP32 | 520 KB | Datenblatt |
| Zwischenspeicher für Programmcode aus dem Flash | 64 KB | Dokumentation von Espressif |
| Bereich für Programmteile, die nicht aus dem Flash laufen dürfen | 128 KB, davon 118,4 KB belegt | Ausgabe beim Bauen |
| Für die Bluetooth-Hardware reservierter Bereich | 54,8 KB | Einstellungen beim Bauen |
| Feste Variablen aller Programmteile | 54,9 KB | Ausgabe beim Bauen |
| **Frei mit WLAN und Weboberfläche, Ton über den DAC, nichts spielt** | **rund 119 KB** | gemessen |
| **Dasselbe mit verbundenem Bluetooth anstelle des DAC** | **rund 67 KB** | gemessen |

Bluetooth kostet also rund 52 KB, solange es läuft, zusätzlich zu seinem reservierten Bereich. Der Rest muss für alles reichen, was noch fehlt: den Dekoder mit 31 KB, die Verbindung zum Sender, die Datenpakete, die in beiden Funksystemen unterwegs sind, und jede Anfrage an die Weboberfläche.

```mermaid
%%{init: {"flowchart": {"rankSpacing": 26}}}%%
flowchart TB
    A["520 KB im Chip"] --> B["fest: Zwischenspeicher, Programmteile,<br>Bluetooth-Hardware, Variablen"]
    B --> C["WLAN, Puffer für den Ton,<br>Steuerung, Webserver"]
    C --> D["119 KB frei mit dem DAC"]
    C --> E["67 KB frei mit Bluetooth"]
    D -->|ein Sender mit 320 kbit/s spielt| F["rund 79 KB frei,<br>zeitweise 71 KB"]
    E -->|ein Sender mit 320 kbit/s spielt| G["rund 40 KB frei,<br>zeitweise 19 KB"]
```

Es zählt der niedrigste Wert und nicht der Durchschnitt, denn diese Augenblicke entscheiden, ob das Radio stabil läuft. Wurde gleichzeitig die Weboberfläche stark benutzt, fiel der freie Speicher über Bluetooth kurz auf 7 KB (gemessen), ohne dass eine Anforderung scheiterte.

Zum Vergleich: Eine Sekunde fertiger Ton ist 172 KB groß (44.100 Werte, zwei Kanäle, je zwei Byte). Ein vollständiges Bild des Displays hat 150 KB. Mit Bluetooth passt beides nicht ein einziges Mal in den freien Speicher.

## Der Weg des Tons

```mermaid
flowchart TB
    ST[Sender] -->|MP3 über WLAN| NT
    SD[SD-Karte] -->|MP3-Datei| NT["Netz-Task<br>Kern 1"]
    NT --> B1[("MP3-Puffer<br>8 KB")]
    B1 --> DT["Dekoder-Task<br>Kern 1"]
    DT --> B2[("Tonpuffer<br>9 KB, 52 ms")]
    B2 --> BS["Bluetooth-Stack<br>Kern 0"]
    B2 --> I2S["I2S-Ausgabe<br>für den DAC"]
    BS -->|Pakete durch die Luft| SP[Lautsprecher]
    I2S -->|Kabel| DAC[DAC]
```

1. Der **Netz-Task** verbindet sich mit dem Sender, folgt Umleitungen, liest Wiedergabelisten und trennt die Titel vom Ton. Ist die SD-Karte gewählt, liest derselbe Task die Datei. Er legt die MP3-Daten in den ersten Puffer.
2. Der **MP3-Puffer** fasst 8 KB. Bei 128 kbit/s ist das eine halbe Sekunde Musik, bei 320 kbit/s ein Fünftel. Er überbrückt Lücken im Empfang.
3. Der **Dekoder-Task** nimmt die MP3-Daten in kleinen Stücken von 256 Byte, macht daraus Ton und rechnet jede Abtastrate auf 44,1 kHz Stereo um.
4. Der **Tonpuffer** fasst 9 KB. Das sind zwei MP3-Rahmen oder 52 Millisekunden.
5. Die **Ausgabe** holt sich den Ton dort ab, entweder der Bluetooth-Stack oder der Treiber für den DAC.

Die wichtigste Entscheidung ist, wo der Vorrat liegt. Er liegt **vor** dem Dekoder, dort ist die Musik noch komprimiert. Eine halbe Sekunde mit 128 kbit/s braucht da 8 KB. Hinter dem Dekoder wäre dieselbe halbe Sekunde elfmal so groß, rund 86 KB (berechnet).

Selbst diese 8 KB sind ein Kompromiss. Ein Puffer von 16 KB würde doppelt so lange überbrücken. In einem Vergleich mit einem Sender mit 320 kbit/s fiel der freie Speicher damit aber auf rund 8 KB, und die Lücken wurden nicht weniger. Mit 8 KB lag der niedrigste Wert im selben Ablauf bei rund 14 KB (beides gemessen).

Nach einem Senderwechsel füllt das Radio zuerst zwei Drittel des MP3-Puffers, bei 128 kbit/s rund eine Drittelsekunde. Erst dann beginnt der Ton. Das ist das kurze **Lädt...** auf dem Display. Über Bluetooth dauerte es vom Start bis zum ersten Ton im Mittel rund eine Sekunde (gemessen bei 128 kbit/s).

## Den Sender empfangen

Für das Radio ist ein Sender eine Adresse. Zwischen dieser Adresse und den ersten MP3-Daten liegen einige Schritte, um die sich ein kleines, eigens geschriebenes Empfangsprogramm kümmert:

1. **Verbinden und anfordern.** Das Radio fordert die Adresse an wie ein Browser eine Seite. In einer zusätzlichen Zeile bittet es den Sender, auch die Titel zu schicken. Steht die Verbindung nach 8 Sekunden nicht, gibt es diesen Versuch auf.
2. **Der Spur folgen.** Viele Adressen führen nicht zur Musik, sondern zu einer Umleitung oder zu einer Wiedergabeliste (`.m3u`, `.pls`), in der die eigentliche Adresse steht. Das Radio folgt ihnen, bis zu sechs Adressen nacheinander.
3. **Das Format prüfen.** Der Sender nennt die Art seiner Daten vor den Daten selbst. Ist es kein MP3, lehnt das Radio ihn mit einer Meldung ab, bevor Tondaten in den Puffer kommen.
4. **Die Titel herausnehmen.** Die Titel stehen mitten in der Musik. Am Anfang sagt der Sender, nach wie vielen Byte jeweils ein Titelblock folgt. Das erste Byte des Blocks nennt seine Länge, und die ist meist null, weil der Titel noch derselbe ist. Das Radio muss genau zählen. Läge es um ein Byte daneben, landete der Titel im Dekoder und die Musik im Titel.
5. **Die Verpackung entfernen.** Manche Server zerlegen den Strom in Stücke und schreiben vor jedes die Länge. Auch diese Längen nimmt das Radio heraus.

Das alles geht mit einem Empfangspuffer von 1 KB. Der Netz-Task wartet nie länger als eine halbe Sekunde am Stück auf Daten, dann sieht er nach, ob es einen neuen Auftrag gibt. Kommt 12 Sekunden lang nichts, schließt er die Verbindung und baut sie neu auf.

**Ein einziges verlorenes Paket** genügte früher für eine Lücke. Der Sender muss es noch einmal schicken, und den Verlust bemerkte er oft erst nach rund 0,4 Sekunden. Der Vorrat reicht bei 320 kbit/s aber nur für eine Viertelsekunde. Das Radio teilt dem Sender deshalb genau mit, welche Pakete angekommen sind (selektive Bestätigung, SACK). Der Ersatz kommt dann meist nach rund 0,1 Sekunden (gemessen), und der Vorrat reicht.

## Das Radio als Bluetooth-Quelle

Bluetooth kennt für Musik zwei Rollen. Die **Senke** empfängt und spielt: Lautsprecher, Kopfhörer, Autoradios. Die **Quelle** sendet, und das ist meistens ein Handy. Das Radio nimmt den Platz des Handys ein. Das ist mehr als nur die umgekehrte Richtung, denn die Quelle sucht, ruft an, komprimiert den Ton und hält den Takt.

**Suchen und koppeln.** Auf Wunsch sucht das Radio bis zu einer Minute lang, in Durchgängen von je rund zehn Sekunden. Es zeigt nur Geräte, die sich als Audiogeräte ausgeben, höchstens acht. Wählst Du eines aus, tauschen beide Schlüssel aus und erkennen sich von da an wieder. Das Radio hat keine Möglichkeit, eine Zahl zu vergleichen, deshalb koppelt es ohne Bestätigung. Fragt ein altes Gerät nach einer Zahl, antwortet es mit 0000.

**Verbinden.** Der Weg vom Einschalten bis zum ersten Ton:

```mermaid
sequenceDiagram
    participant R as Radio
    participant S as Lautsprecher
    Note over R: 2 Sekunden nach dem Start
    R->>S: Anruf, höchstens 15 Sekunden
    S-->>R: Funkverbindung, dann Audioverbindung
    R->>S: Tonkanal öffnen
    S-->>R: offen
    Note over R: wartet auf den Tipp auf "Spielen",<br>holt dann den Sender
    loop solange Musik spielt
        R->>S: Tonpakete
    end
    S-->>R: Tasten und Lautstärke, jederzeit
```

Antwortet der Lautsprecher nicht, macht das Radio 8 bis 12 Sekunden Pause, bevor es wieder anruft. Diese Pause hat einen Grund. Viele Lautsprecher rufen beim Einschalten das Gerät an, mit dem sie zuletzt verbunden waren. Rufen beide im selben Augenblick an, können sich die Anrufe gegenseitig blockieren. In der Pause ist der Lautsprecher an der Reihe.

**Zum zweiten Mal komprimieren.** Bluetooth sendet den fertigen Ton nicht so, wie er ist, sondern komprimiert, und das Format, das jeder Bluetooth-Lautsprecher versteht, heißt SBC. Der Bluetooth-Stack komprimiert den Ton deshalb noch einmal. Jede Sekunde Musik geht zweimal über die eine Antenne, einmal herein und einmal hinaus.

**Lautstärke und Tasten.** Neben dem Ton gibt es einen zweiten Kanal für die Steuerung. Lässt der Lautsprecher es zu, stellt das Radio dessen Lautstärke selbst ein und sendet den Ton mit vollem Pegel. Dafür verteilt es seine 20 Schritte auf den Bereich von 0 bis 127, den Bluetooth benutzt. Sonst macht es den Ton selbst leiser. Änderst Du die Lautstärke am Lautsprecher, übernimmt das Radio sie. Die Tasten für Start, Pause, Stopp, vor und zurück kommen als Aufträge bei der Steuerung an, genau wie ein Tipp auf das Display.

## Der DAC als zweiter Weg

Ein DAC macht aus Zahlen eine Spannung, mit der ein Verstärker etwas anfangen kann. Er wird mit drei Signaladern angeschlossen, das Verfahren heißt I2S:

```mermaid
flowchart LR
    ESP["ESP32"] -->|"Bittakt, GPIO22"| D["DAC<br>PCM5102"]
    ESP -->|"links/rechts, GPIO27"| D
    ESP -->|"Tondaten, GPIO1"| D
    D -->|"Line-Signal"| AMP["Verstärker oder<br>Aktivboxen"]
```

Der Chip hat dafür ein eigenes Bauteil, das sich den Ton selbst aus dem Speicher holt. Das Radio hält ihm vier kleine Stücke von je 5,8 Millisekunden bereit und füllt sie reihum nach. Keine Funkverbindung ist beteiligt, nichts wird noch einmal komprimiert, und nichts muss wiederholt werden.

Das macht den DAC in jeder Hinsicht zum bequemeren Weg: Rund 40 KB Speicher mehr sind frei, die Antenne gehört dem WLAN allein, und Sender mit https werden möglich. Der Preis dafür sind ein Modul und fünf Adern.

**Es läuft immer nur eine Ausgabe.** Wechselst Du von Bluetooth zum DAC, beendet das Radio Bluetooth ganz und bekommt dessen Speicher zurück. Wechselst Du zurück, gibt es die Pins frei und startet Bluetooth wieder. Ein Neustart ist nicht nötig.

**Eine Ader hat zwei Aufgaben.** Die Buchsen des Boards bieten nicht viele freie Pins. `GPIO1` ist eigentlich die Leitung, über die das Board Meldungen an den Rechner sendet. Solange der DAC spielt, trägt sie den Ton, und die Konsole ist stumm. Sie trägt die Daten und nie den Takt, weil der ESP32 dort beim Einschalten Meldungen ausgibt. Ohne Takt sollte der DAC sie nicht beachten.

**Er beginnt leise.** Am DAC hängt möglicherweise ein Verstärker, und das Radio weiß nicht, wie laut der eingestellt ist. Nach dem Einschalten beginnt es deshalb höchstens mit Schritt 7 von 20.

## Zwei Taktgeber

Der Sender schickt seine Musik nach seiner eigenen Uhr. Die Ausgabe nimmt den Ton nach einer anderen ab: 176.400 Byte in jeder Sekunde. Beide Uhren wissen nichts voneinander. Wer gibt also den Takt vor?

**Die Ausgabe.** Die Kette wird von hinten gezogen und nicht von vorn geschoben:

- Bluetooth oder der DAC holt Ton aus dem Tonpuffer, wenn er gebraucht wird. Die Funktion dafür wartet nie. Fehlt etwas, liefert sie Stille, und das Radio zählt eine Lücke. Warten würde den ganzen Bluetooth-Stack aufhalten.
- Ist im Tonpuffer Platz, arbeitet der Dekoder-Task weiter. Ist er voll, wartet der Task.
- Ist im MP3-Puffer Platz, arbeitet der Netz-Task weiter. Ist er voll, liest er nicht mehr aus dem Netz oder von der Karte.
- Dann füllt sich das Empfangsfenster der Verbindung, 5.760 Byte groß, und das Netzwerkprotokoll TCP sagt dem Sender, dass er warten soll.

So wandert der Takt der Ausgabe durch alle Stufen zurück bis zum Sender, ohne dass ein Teil die Zeit messen oder eine Geschwindigkeit nachstellen muss. Das Radio hält nie mehr Daten, als in seine Puffer passen.

In der anderen Richtung hilft der Vorrat. Kommen 300 Millisekunden lang keine Daten, hält das Radio den Ton an, sammelt wieder zwei Drittel des Puffers und spielt weiter.

## Der Dekoder nur bei Bedarf

MP3 teilt Musik in Rahmen von 1.152 Werten je Kanal. Bei 44,1 kHz sind das 26 Millisekunden. Der Dekoder, Helix, nimmt einen Rahmen nach dem anderen und berechnet daraus den Ton, nur mit ganzen Zahlen. Danach bringt das Radio alles in dieselbe Form: Mono geht auf beide Kanäle, andere Abtastraten werden auf 44,1 kHz umgerechnet. Im selben Durchgang merkt es sich den Pegel für die Anzeige und macht den Ton leiser, wenn das Gerät das nicht selbst kann.

Der MP3-Dekoder braucht mit rund 31 KB von allen Teilen den meisten Speicher. Er wird nur belegt, solange etwas spielt.

**Ein Platz, den kaum jemand brauchen kann.** Im Speicherbereich für Programmcode sind noch rund 9 KB frei. Er hat eine Eigenheit: Dort lassen sich nur ganze Gruppen von vier Byte lesen und schreiben, bei allem anderen stürzt das Programm ab. Für die meisten Daten taugt er deshalb nicht. Rund 21 KB des Dekoders bestehen aber aus genau solchen ganzen Zahlen. Das Radio legt davon so viel dorthin, wie passt, und genau so viel mehr bleibt vom normalen Speicher frei.

Fällt ein Sender aus, versucht es das Radio wieder, zuerst nach einer halben Sekunde, später nach 2, 5 und 15 Sekunden. Bei Pausen bis zu zwei Sekunden bleibt der Dekoder, damit es sofort weitergehen kann. Bei längeren gibt das Radio seinen Speicher frei.

## Speicher am Stück

Die Summe des freien Speichers ist nur die halbe Wahrheit. Ein Speicherblock muss **am Stück** verfügbar sein. Im Betrieb werden ständig Teile belegt und freigegeben, dabei entstehen Löcher, wie auf einem Parkplatz, auf dem insgesamt Platz für drei Autos ist, aber nicht für einen Bus.

Auf diese Stücke kommt es an:

| Wofür | Größe am Stück | Herkunft der Zahl |
|---|---:|---|
| MP3-Puffer und Tonpuffer | 8 und 9 KB | Quellcode |
| ein Tonpaket für Bluetooth | 4.112 Byte | Quellcode des ESP-IDF |
| größtes freies Stück, DAC, nichts spielt | 108 KB | gemessen |
| größtes freies Stück, Bluetooth, nichts spielt | 62 bis 64 KB | gemessen |
| größtes freies Stück, Bluetooth, Sender mit 320 kbit/s | 28 bis 38 KB | gemessen |
| dasselbe bei stark benutzter Weboberfläche | mindestens 19 KB | gemessen |

Damit große Stücke erhalten bleiben, hält sich das Radio an einige Regeln:

- **Große Puffer kommen zuerst.** Sie werden einmal beim Start belegt, vor allem anderen, und ändern nie ihre Größe.
- **Auf dem Weg des Tons wird nichts belegt.** Spielt ein Sender einmal, arbeiten Netz-Task, Dekoder und Ausgabe mit dem, was sie schon haben.
- **Der Dekoder wartet auf Ruhe.** Gleich nach dem Öffnen des Tonkanals zum Lautsprecher stauen sich kurz Pakete. Ein Sender startet deshalb frühestens eine Sekunde danach.

## Sender wechseln, ohne aufzuräumen

Wenn Du den Sender wechselst, sind vier Dinge im Gang: Eine Netzwerkverbindung ist offen, Daten sind unterwegs, der Dekoder steckt mitten in einem Rahmen, und die Ausgabe holt weiter Ton ab. Naheliegend wäre es, beide Tasks zu beenden und neue zu starten. Das ist heikel. Ein von außen beendeter Task lässt zurück, was er gerade hielt: Speicher, eine offene Verbindung, eine Sperre, die niemand mehr öffnet.

Das Radio benutzt stattdessen **Generationen**. Jeder Auftrag hat eine Nummer.

```mermaid
sequenceDiagram
    participant C as Steuerung
    participant N as Netz-Task
    participant D as Dekoder-Task
    C->>N: neue Adresse, Auftrag 8
    Note over N: arbeitete an Auftrag 7,<br>schließt seine Verbindung selbst
    N->>D: MP3-Puffer leeren, neu beginnen
    D-->>N: erledigt
    Note over N: verbindet sich mit dem neuen Sender
    N->>D: MP3-Daten durch den Puffer
```

Die Steuerung legt nur die neue Adresse ab und erhöht die Nummer. Sie wartet nicht. Der Netz-Task vergleicht seine Nummer bei jedem Schritt mit der aktuellen. Weichen sie voneinander ab, ist seine Arbeit überholt. Er beendet die Verbindung selbst und geordnet, lässt den Dekoder-Task den Puffer leeren und beginnt mit der neuen Adresse. Beide Tasks leben vom Einschalten bis zum Ausschalten. Keiner wird je gelöscht, also kann auch nichts zurückbleiben.

Das geht auch, wenn Du zehnmal schnell auf die Taste tippst. Der Sender startet erst 0,7 Sekunden nach dem letzten Tipp, und nur die letzte Nummer zählt. Titel auf der SD-Karte und Sprünge im Titel nehmen denselben Weg.

## Wenn die Funkverbindung stockt

Der schwierigste Fall ist nicht der Start und nicht der Senderwechsel, sondern eine schlechte Bluetooth-Verbindung. Pakete müssen wiederholt werden, und irgendwann kommt nichts mehr durch. Der Sender schickt inzwischen weiter.

**Was den Speicher füllt.** Der Bluetooth-Stack erzeugt Pakete in festem Takt, egal ob sie durchkommen. Für jedes fordert er 4.112 Byte an. Werden die Pakete nicht gesendet, stellt er sie in eine Warteschlange, bis zu 27 davon (Quellcode). Das wären 108 KB, mehr als frei ist.

**Die Bremse.** Jedes Mal, wenn der Bluetooth-Stack Ton haben will, prüft das Radio zuerst zwei Dinge:

- Sind schon mehr als drei Tonpakete im Speicher?
- Sind weniger als 12 KB Speicher frei?

Trifft eines zu, liefert es nichts. Der Stack erzeugt in diesem Takt kein Paket, und seine Warteschlange wächst nicht weiter. Wie viele Pakete er hält, verrät der Stack nicht. Das Radio zählt sie selbst: Es beobachtet alle Speicheranforderungen und erkennt die Pakete an ihrer Größe.

Solange es stockt, fehlt der Ton, daran kann kein Programm etwas ändern. Die Bremse sorgt dafür, dass dem Radio der Speicher nicht ausgeht und es weiterspielt, sobald die Verbindung wieder steht. Wie sich die heutige Fassung verhält, wenn die Verbindung ganz abreißt, ist am Board noch nicht geprüft.

## Musik von der SD-Karte

Die Karte hat viele Tausend Mal mehr Platz als das Radio Arbeitsspeicher. Eine Liste aller Titel, wie ein Rechner sie anlegen würde, kommt nicht infrage: Bei 60 Byte je Name brauchten schon tausend Titel rund 60 KB (berechnet). Das Radio kommt deshalb ohne aus.

**Die Karte ist nur eingebunden, wenn sie gebraucht wird.** So lange kostet sie 7,6 KB (gemessen). Sobald Du zu den Sendern zurückkehrst, ist dieser Speicher wieder frei.

**Der nächste Titel wird gesucht, nicht nachgeschlagen.** Das Radio merkt sich nur, wo es gerade ist. Für den nächsten Titel geht es den Ordner einmal durch und behält den Namen, der im Alphabet als nächster kommt. Ist der Ordner zu Ende, geht es im nächsten weiter. Das macht es, während der laufende Titel noch spielt, immer nur einige Dateien auf einmal, damit der Ton nie warten muss. In einer Prüfung mit zwölf Titeln nacheinander gab es dazwischen keine einzige Lücke (gemessen).

**Die Liste arbeitet genauso.** Im Speicher sind nur die fünf Zeilen, die Du siehst. Beim Blättern liest das Radio den Ordner erneut. Auf einer Karte mit 103 Ordnern dauerte das Öffnen 4 bis 19 Millisekunden (gemessen). Mit Hunderten von Titeln in einem Ordner dauert es länger, gemessen ist das nicht.

### Fortschritt und Springen

Eine MP3-Datei sagt nicht, wie lange sie spielt, und eine Stelle in der Datei ist nicht einfach eine Stelle in der Musik.

```mermaid
flowchart TB
    T["Tipp auf den Balken:<br>3:20 von 4:05"] --> Q{"Steht im ersten Rahmen<br>eine Übersicht?"}
    Q -->|ja| X["Stelle in ihrer Tabelle<br>mit 100 Einträgen nachsehen"]
    Q -->|nein| P["Stelle aus Größe<br>und Datenrate berechnen"]
    X --> F["von dort den Anfang<br>des nächsten Rahmens suchen"]
    P --> F
    F --> G["Puffer leeren,<br>von dort spielen"]
```

Bei fester Datenrate ist die Rechnung genau. Bei wechselnder brauchen leise Stellen weniger Platz als laute, und die halbe Datei ist nicht das halbe Lied. Viele Dateien enthalten deshalb im ersten Rahmen eine Übersicht (Xing) mit 100 Einträgen, nach der sich das Radio richtet. Es lädt die Tabelle nicht, sondern liest nur die Einträge, die es braucht. Fehlt sie, muss der Durchschnitt genügen, und der Sprung ist ungenauer.

Tippst Du mehrmals schnell, wartet das Radio 0,4 Sekunden und führt nur den letzten Sprung aus.

### Zufall ohne Liste

Alle Titel in zufälliger Reihenfolge spielen, jeden genau einmal: Dafür braucht man sonst eine gemischte Liste oder wenigstens einen Vermerk für jeden Titel, der schon dran war. Das Radio braucht beides nicht, es berechnet die Reihenfolge.

Stell Dir die Titel als nummerierte Karten in einer Reihe vor. In jeder Runde wählt das Radio zufällig einen Punkt in der Reihe und spiegelt sie dort: Die Karte links tauscht den Platz mit der, die rechts gleich weit entfernt liegt, aber nur, wenn eine zufällige Entscheidung für dieses Paar es so will. Nach 64 solchen Runden ist gründlich gemischt. Weil beide Karten eines Paares immer gleich entscheiden, geht keine verloren und keine kommt doppelt vor. Und weil sich jede Runde auch rückwärts rechnen lässt, funktioniert auch die Taste für den vorigen Titel.

Dafür merkt sich das Radio eine zufällige Startzahl, die Zahl der Titel und bis zu 16 Titel, die Du dazwischen angetippt hast. Das ist alles, egal wie groß die Karte ist. Die Datei mit der berechneten Nummer sucht es im Hintergrund, während der laufende Titel spielt, das dauerte zwischen 23 Millisekunden und rund einer Sekunde (gemessen mit 882 Titeln).

## Stille Reserven

### Der langsame Speicher für den Schlaf

Der ESP32 hat weitere 8 KB Speicher, die in den 520 KB nicht vorkommen. Sie gehören zur Uhr des Chips (RTC) und sollen einige Werte behalten, während er schläft. Das Radio schläft nie, also ist dieser Bereich frei. Er ist aber langsam.

Für Tondaten käme er nicht infrage. Bei Texten spielt es keine Rolle. Titel, Adressen, die Liste der gefundenen Bluetooth-Geräte und der Antwortpuffer des Webservers liegen deshalb dort. 5,6 der 8 KB sind belegt (Ausgabe beim Bauen).

### Die Senderliste bleibt im Flash

70 Sender mit Name, Kurzname und Adresse können 24 KB belegen. Die Liste bleibt deshalb dort, wo sie gespeichert ist, im Flash. Das Radio liest einen Namen in dem Augenblick, in dem es ihn zeichnet, und eine Adresse, wenn es den Sender startet. Arbeitsspeicher belegt die Liste nicht.

Das Speichern ist heikler, denn Flash lässt sich nur in Blöcken von 4 KB löschen. Das Radio macht es so:

- Es gibt Platz für zwei vollständige Listen. Die neue wird immer auf den freien Platz geschrieben.
- Der Kopf mit einer Prüfsumme kommt zuletzt. Bis dahin gilt die alte Liste. Fällt dazwischen der Strom aus, ist nichts verloren.
- Ein Favorit braucht keine neue Liste. Er wird nur als kurzer Vermerk von 16 Byte angehängt. Erst nach 254 solchen Vermerken wird die Liste neu geschrieben.

## Ein Display ohne Bildspeicher

Ein vollständiges Bild des Displays hat 320 x 240 Bildpunkte mit je 2 Byte, das sind 150 KB. Üblich ist, ein solches Bild im Speicher zu halten und als Ganzes zu übertragen. Hier geht das nicht.

Das Radio hat nur einen Streifen von vier Zeilen, 2,5 KB. Es zeichnet jedes Feld Streifen für Streifen, Hintergrund und Text in einem Zug, und schickt jeden Streifen sofort ans Display. Nichts wird erst gelöscht und dann neu gezeichnet, deshalb flackert nichts. Für jede Fläche merkt es sich, was zuletzt gezeichnet wurde. Hat sich nichts geändert, wird nichts übertragen. Wechselt der Titel, wird nur die Titelzeile neu gezeichnet. Deshalb hat das Display auch keine Animationen. Nur die Pegelanzeige bewegt sich, und auch dort werden nur die Segmente gezeichnet, die sich ändern. Eine ganze Seite dauert angehalten rund 50 Millisekunden und rund 75, während der DAC spielt (gemessen).

**Der Screenshot** hat dasselbe Problem umgekehrt: Es gibt kein Bild im Speicher, das man senden könnte. Das Radio liest es deshalb aus dem Display selbst zurück, dessen Steuerbaustein einen eigenen Bildspeicher hat. Je zwei Zeilen werden geholt und an den Browser geschickt, der daraus eine PNG-Datei macht. Zwischen den Zeilen kümmert sich das Radio weiter um den Touch. Das Bild ist also keine Kopie dessen, was das Programm zeichnen wollte, sondern das, was wirklich auf dem Display ist.

**Der Touch** ist eine Schicht, die dort leitet, wo sie gedrückt wird. Eine solche Messung ist nie ganz ruhig. Das Radio misst siebenmal und nimmt den mittleren Wert. Eine einzelne Messung, die weit danebenliegt, zählt nicht.

## Eine Weboberfläche ohne Beiwerk

Die Weboberfläche ist eine einzige Seite ohne fremde Dateien. Sie ist 72 KB groß und liegt gepackt mit 19 KB vor. Sie gehört zum Programm im Flash und wird direkt von dort gesendet. Was der Browser tun kann, tut der Browser: sortieren, suchen, übersetzen und die Bilddatei erstellen.

Seine Antworten schreibt das Radio in einen Puffer von 1,5 KB, den sich alle Anfragen teilen. Was länger ist, steht nie als Ganzes im Speicher: Die Seite und die Senderliste gehen in Stücken von 1 KB aus dem Flash ins Netz, und eine importierte Liste wird Stück für Stück geprüft und in den Flash geschrieben, so wie sie ankommt.

### Vom Klick zum Ton

Ein Klick auf **Nächster Sender** schickt dem Radio einen kurzen Befehl. Der Webserver führt ihn nicht selbst aus. Er gibt ihn als Auftrag an die Steuerung weiter, genau wie der Touch. Die Antwort enthält schon den neuen Zustand. Davon abgesehen fragt die Seite alle fünf Sekunden nach, und gar nicht, solange sie verdeckt ist. Deshalb zeigt sie auch, was am Gerät oder am Lautsprecher geändert wurde. Die Befehle stehen unter [Entwicklung](DEVELOPMENT.de.md#schnittstelle-der-weboberfläche), auch eigene Programme können sie benutzen.

### Der Ton hat Vorrang

Der Webserver ist ein einziger Task, der eine Anfrage nach der anderen beantwortet und höchstens zwei Verbindungen offen hält. Vor jedem Stück von 1 KB prüft er, ob mindestens 24 KB Speicher frei sind, sonst wartet er. Lädt eine Seite beim Spielen etwas langsamer, liegt es daran. Der Ton soll nicht leiden, weil jemand die Seite öffnet.

### Wer etwas ändern darf

Die Weboberfläche hat kein Passwort, jeder im Heimnetz kann das Radio also bedienen. Eines ist trotzdem gesperrt. Ohne Schutz könnte jede Webseite aus dem Internet, die in Deinem Browser offen ist, dem Radio heimlich Befehle schicken.

Das Radio prüft deshalb bei jeder Änderung drei Dinge: ob die Anfrage ein zusätzliches Kennzeichen trägt, das fremde Seiten nicht setzen dürfen, ob sie von der eigenen Seite des Radios kommt, und ob sie das Radio unter seiner eigenen Adresse oder einem einfachen Namen anspricht. Die letzte Prüfung verhindert, dass eine fremde Seite ihren eigenen Namen auf das Radio umleitet.

Bearbeiten zwei Leute gleichzeitig die Senderliste, überschreibt der langsamere den schnelleren nicht. Jede Fassung der Liste hat eine Nummer. Ist die Nummer einer Änderung überholt, lehnt das Radio sie ab.

## Warum https den DAC braucht und AAC fehlt

**https** ist verschlüsselt, und Verschlüsselung braucht Speicher: für die Schlüssel, für die Prüfung des Zertifikats und für ganze verschlüsselte Blöcke, die vollständig da sein müssen, bevor man sie lesen kann. Mit dem DAC ist genug davon da. Beim Spielen bleiben rund 63 KB frei, mindestens 46 KB, und fünf geprüfte Sender liefen ohne Lücken (gemessen).

Über Bluetooth geht das nicht. In einer Prüfung mit einem echten Bluetooth-Gerät fiel der Ton meistens fast ganz aus, weil zu wenig Speicher frei war. Das Radio versucht es deshalb gar nicht erst. Es lehnt solche Sender über Bluetooth mit der Meldung **Er spielt nur über den DAC** ab. Das ist ehrlicher als ein Sender, der stottert.

**AAC** bräuchte einen zweiten Dekoder. Auch das wurde gemessen, getrennt vom Radio:

| Dekoder | Speicher |
|---|---:|
| MP3, eingebaut | rund 31 KB |
| einfaches AAC (AAC-LC) | rund 28 KB, berechnet |
| sparsames AAC (HE-AAC) | rund 79 KB, gemessen |

HE-AAC passt zusammen mit Bluetooth nicht in den Speicher. AAC-LC allein könnte den Platz des MP3-Dekoders einnehmen, dann würde das Radio aber einen Teil der AAC-Sender spielen und den anderen nicht. In dieser Fassung bleibt es bei MP3. Andere Formate lehnt das Radio mit einer klaren Meldung ab, statt still zu bleiben.

## Messwerte

Alle Werte stammen vom Board. Es sind einzelne Messungen aus den Tagen vor dem ersten Release, zum Teil mit leicht unterschiedlichen Fassungen der Firmware. Sie schwanken mit dem Sender, dem Empfang und den Geräten.

**Ton über Bluetooth:**

| Zustand | Frei | Niedrigster Wert |
|---|---:|---:|
| Verbunden, nichts spielt | 67 KB | 52 KB |
| Sender mit 320 kbit/s, nach einer und zwei Minuten | 40 KB | 19 bis 20 KB |
| Sender mit 320 kbit/s, Seite zwölfmal nacheinander geladen | 36 KB | 14 KB |
| Weboberfläche stark benutzt, mit Screenshots und Senderwechseln | nicht gemessen | 7 bis 9 KB |
| MP3-Datei von der SD-Karte mit benutzter Weboberfläche | nicht gemessen | 10 bis 11 KB |

**Ton über den DAC:**

| Zustand | Frei | Niedrigster Wert |
|---|---:|---:|
| Nichts spielt | 119 KB | nicht gemessen |
| Sender mit 320 kbit/s | 78 bis 79 KB | 71 bis 74 KB |
| Sender mit 320 kbit/s, Seite, Zustand und Liste zwölfmal geladen | 75 KB | 63 KB |
| Sender mit https | 63 KB | 55 KB |
| Sender mit https und benutzter Weboberfläche | 61 KB | 46 KB |
| MP3-Datei von der SD-Karte mit 320 kbit/s | 80 KB | 79 KB |

**Rechenzeit** mit einem Sender mit 320 kbit/s:

| Aufgabe | Anteil an einem Prozessorkern |
|---|---:|
| Dekoder | 20 bis 22 % |
| Bluetooth | rund 26 % des anderen Kerns |

**Aussetzer über Bluetooth bei 320 kbit/s:** In einem Lauf von 75 Minuten fehlten zusammen 6,8 Sekunden Ton. Bei viel Betrieb im WLAN war es deutlich mehr, siehe [Eine Antenne](#eine-antenne-für-zwei-funksysteme). Mit 128 und 192 kbit/s fehlte in je einer Minute nichts.

Die aktuellen Werte kannst Du auf der [seriellen Konsole](DEVELOPMENT.de.md#serielle-konsole) selbst ablesen: `s` zeigt den Speicher, `t` die Tasks.

[Nach oben](#funktionsprinzip) | [Dokumentation](../README.de.md#dokumentation) | [Entwicklung](DEVELOPMENT.de.md) | [Hilfe](TROUBLESHOOTING.de.md)
