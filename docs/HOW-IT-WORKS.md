# How it works

**Language / Sprache: English | [Deutsch](HOW-IT-WORKS.de.md)**

[CYD-Radio](../README.md) > [Documentation](../README.md#documentation) > How it works

[The problem](#the-problem) | [Overview](#overview) | [Antenna](#one-antenna-for-two-radio-systems) | [Wi-Fi](#getting-into-the-wi-fi) | [Memory](#where-the-memory-goes) | [Path of the sound](#the-path-of-the-sound) | [Stream](#fetching-the-stream) | [Bluetooth source](#the-radio-as-a-bluetooth-source) | [DAC](#the-dac-as-the-second-way) | [Two clocks](#two-clocks) | [Decoder](#the-decoder-only-when-it-is-needed) | [Memory in one piece](#memory-in-one-piece) | [Changing stations](#changing-stations-without-tidying-up) | [Radio trouble](#when-the-radio-link-stalls) | [SD card](#music-from-the-sd-card) | [Hidden reserves](#hidden-reserves) | [Display](#a-display-without-a-picture-memory) | [Web interface](#a-web-interface-without-extras) | [https and AAC](#why-https-needs-the-dac-and-aac-is-missing) | [Measured values](#measured-values)

This page explains the ideas behind the radio, without requiring any knowledge of programming. The numbers that matter are marked with their origin: **measured** on the board, **calculated**, or taken from the **source code**. 1 KB is 1,024 bytes.

## The problem

CYD-Radio has to do six things at the same time:

1. receive an MP3 stream over **Wi-Fi** or read it from the **SD card**, without a break,
2. **decode** the MP3 data into sound,
3. deliver this sound in an even rhythm, over **Bluetooth** or to a **DAC**,
4. draw the **display** and watch the **touch**,
5. serve a **web interface**,
6. and still react at once when someone presses a key.

A phone does this without effort, but it has several gigabytes of memory. The ESP32 on the Cheap Yellow Display has 520 KB. Many boards with this chip carry an additional memory chip of several megabytes (PSRAM). This one does not.

The computing power is not the difficulty. Even at 320 kbit/s the decoder takes up only about a fifth of one of the two processor cores. The bottleneck is **memory**, and right after it the **one antenna** that Wi-Fi and Bluetooth have to share. Nearly everything on this page is about getting by with little memory without the sound noticing.

## Overview

```mermaid
flowchart TB
    TCH[Touch] --> CTL
    WEB[Web interface] --> CTL
    KEY[Keys on the speaker] --> CTL
    CON[Serial console] --> CTL
    CTL["Controller<br>one task decides"]
    CTL --> RAD["Playback<br>station or SD card, buffers, decoder"]
    CTL --> OUT["Sound output<br>Bluetooth or DAC"]
    CTL --> NET["Wi-Fi<br>home network or setup"]
    CTL --> UI[Display]
    CTL --> SET["Stored values<br>and station list"]
    RAD -->|sound| OUT
```

There are four ways to operate the radio, but only one place that changes its state. The touch, the web interface, the speaker keys and the console only drop off orders such as "next station" or "volume 9". A single task, the controller, carries them out one after the other. This way two sources can never change the same thing at the same moment, and none of them needs its own logic.

The work is split between the two processor cores. Wi-Fi and Bluetooth run on core 0. Fetching the music, decoding, the controller and the display run on core 1.

## One antenna for two radio systems

Wi-Fi and Bluetooth both use the band at 2.4 GHz. The ESP32 has only one radio unit and one antenna for them. It can therefore not serve both at the same moment, it switches back and forth very quickly. A part of Espressif's Wi-Fi and Bluetooth libraries distributes the time.

This has consequences:

- **Each side only gets a part of the time.** What is not received in the meantime has to be sent again.
- **Trouble on one side affects the other.** If the speaker is at the edge of its range, Bluetooth repeats its packets and takes up more of the antenna.
- **Traffic of other devices counts as well.** When a computer in the same Wi-Fi sent 100 packets per second to all devices, a station with 320 kbit/s over Bluetooth lost about 4.7 of 12 seconds of sound. With 25 packets per second nothing was missing. Over the DAC, without Bluetooth, nothing was missing even with 100 (all measured).
- **A search for networks interrupts the sound** for about three seconds, because the antenna has to listen on other channels. The radio therefore only searches when you ask it to.

No program can remove this limit. It can only make sure that short gaps are bridged and that longer ones cause no damage. If you want to listen to 320 kbit/s without interruptions, the DAC is the better way.

## Getting into the Wi-Fi

When it is switched on, the radio checks whether it knows a network.

**If it does**, it joins as an ordinary device under the name `cyd-radio`. It searches all channels and picks the access point with the strongest signal, which matters in a house with several access points of the same name. If the connection is lost, it tries again after three seconds, as often as necessary. Playback waits for that long and then continues by itself.

**If it does not**, it becomes an access point itself, with the name **CYD-Radio**. The ESP32 can be an access point and a device in another network at the same time, and the setup needs both: your phone stays connected to the radio while the radio searches for networks and tries out the password.

```mermaid
sequenceDiagram
    participant P as Phone
    participant R as Radio
    participant H as Home network
    P->>R: joins "CYD-Radio", opens 192.168.4.1
    R->>H: searches for networks
    R-->>P: page with up to 12 networks
    P->>R: network and password
    R->>H: up to three attempts to join
    alt joined
        H-->>R: address in the home network
        Note over R: says so on the display,<br>then closes its own Wi-Fi
    else not joined
        Note over R: says so on the display,<br>its own Wi-Fi stays open
    end
```

During the setup nothing plays, so the memory for the decoder is available for the two networks. The credentials are stored by Espressif's Wi-Fi driver. The radio passes the password on and then clears the buffer in which it arrived.

**Speed is traded for memory.** A station with 128 kbit/s delivers 16 KB per second, far less than Wi-Fi can carry. The driver therefore gets small buffers: four fixed and up to eight additional ones for receiving. Combining several packets into one large one, which makes Wi-Fi fast, is switched off, and so is the newer network protocol IPv6.

## Where the memory goes

520 KB sound like enough for a radio. But most of it is already taken before anything plays:

| Part | Size | Origin of the number |
|---|---:|---|
| Total memory of the ESP32 | 520 KB | data sheet |
| Cache for program code from the flash | 64 KB | Espressif documentation |
| Area for program parts that must not run from the flash | 128 KB, 118.4 KB of it used | build output |
| Area reserved for the Bluetooth hardware | 54.8 KB | build settings |
| Fixed variables of all program parts | 54.9 KB | build output |
| **Free with Wi-Fi and web interface, sound over the DAC, nothing playing** | **about 119 KB** | measured |
| **The same with Bluetooth connected in place of the DAC** | **about 67 KB** | measured |

Bluetooth therefore costs about 52 KB while it is running, on top of its reserved area. What is left has to be enough for everything that is still missing: the decoder with 31 KB, the connection to the station, the data packets in transit in both radio systems and every request to the web interface.

```mermaid
%%{init: {"flowchart": {"rankSpacing": 26}}}%%
flowchart TB
    A["520 KB in the chip"] --> B["fixed: cache, program parts,<br>Bluetooth hardware, variables"]
    B --> C["Wi-Fi, buffers for the sound,<br>controller, web server"]
    C --> D["119 KB free with the DAC"]
    C --> E["67 KB free with Bluetooth"]
    D -->|a station with 320 kbit/s plays| F["about 79 KB free,<br>at times 71 KB"]
    E -->|a station with 320 kbit/s plays| G["about 40 KB free,<br>at times 19 KB"]
```

The lowest value counts and not the average, because those moments decide whether the radio runs stably. When the web interface was used heavily at the same time, the free memory over Bluetooth fell to 7 KB for a moment (measured), without a request for memory failing.

For comparison: one second of finished sound is 172 KB in size (44,100 samples, two channels, two bytes each). A complete picture of the display is 150 KB. With Bluetooth, neither would fit into the free memory even once.

## The path of the sound

```mermaid
flowchart TB
    ST[Station] -->|MP3 over Wi-Fi| NT
    SD[SD card] -->|MP3 file| NT["Network task<br>core 1"]
    NT --> B1[("MP3 buffer<br>8 KB")]
    B1 --> DT["Decoder task<br>core 1"]
    DT --> B2[("Sound buffer<br>9 KB, 52 ms")]
    B2 --> BS["Bluetooth stack<br>core 0"]
    B2 --> I2S["I2S output<br>for the DAC"]
    BS -->|packets over the air| SP[Speaker]
    I2S -->|wires| DAC[DAC]
```

1. The **network task** connects to the station, follows redirects, reads playlists and separates the song titles from the sound data. If the SD card is selected, the same task reads the file. It puts the MP3 data into the first buffer.
2. The **MP3 buffer** holds 8 KB. At 128 kbit/s this is half a second of music, at 320 kbit/s a fifth. It bridges gaps in the reception.
3. The **decoder task** takes the MP3 data in small pieces of 256 bytes, turns them into sound and converts every sample rate to 44.1 kHz stereo.
4. The **sound buffer** holds 9 KB. That is two MP3 frames or 52 milliseconds.
5. The **output** fetches the sound there, either the Bluetooth stack or the driver for the DAC.

The most important decision is where the reserve is. It is **in front of** the decoder, where the music is still compressed. Half a second at 128 kbit/s takes up 8 KB there. Behind the decoder the same half second would be eleven times as large, around 86 KB (calculated).

Even these 8 KB are the result of a trade-off. A buffer of 16 KB would bridge twice the time. In a comparison with a station at 320 kbit/s, however, the free memory fell to about 8 KB with it, and it did not reduce the gaps. With 8 KB the lowest value in the same sequence was about 14 KB (both measured).

After a station change the radio first fills two thirds of the MP3 buffer, about a third of a second at 128 kbit/s. Only then does the sound start. This is the short **Loading...** on the display. Over Bluetooth it took about one second on average from the start to the first sound (measured at 128 kbit/s).

## Fetching the stream

To the radio, a station is an address. Between this address and the first MP3 data there are a few steps, and a small stream client written for this radio takes care of them:

1. **Connect and request.** The radio requests the address just as a browser requests a page. In one additional line it asks the station to send the song titles as well. If the connection is not up after 8 seconds, it gives up this attempt.
2. **Follow the trail.** Many addresses do not lead to the music, but to a redirect or to a playlist (`.m3u`, `.pls`) that contains the real address. The radio follows them, up to six addresses in a row.
3. **Check the format.** The station names the type of its data before the data itself. If it is not MP3, the radio rejects the station with a message before any sound data gets into the buffer.
4. **Take out the titles.** The song titles are in the middle of the music. At the start the station says after how many bytes a title block follows each time. The first byte of the block states its length, and it is usually zero because the song has not changed. The radio has to count exactly. If it were one byte off, the title would end up in the decoder and the music in the title.
5. **Remove the packaging.** Some servers cut the stream into pieces and write the length in front of each one. These lengths are taken out as well.

All this works with a receive buffer of 1 KB. The network task never waits for data longer than half a second at a time, then it checks whether there is a new order. If nothing arrives for 12 seconds, it closes the connection and connects again.

**A single lost packet** used to be enough for a gap. The station has to send it again, and it often noticed the loss only after about 0.4 seconds. The reserve lasts for only a quarter of a second at 320 kbit/s. The radio therefore tells the station exactly which packets have arrived (selective acknowledgement, SACK). The replacement then usually comes after about 0.1 seconds (measured), and the reserve is sufficient.

## The radio as a Bluetooth source

Bluetooth knows two roles for music. The **sink** receives and plays: speakers, headphones, car radios. The **source** sends, and usually that is a phone. The radio takes the place of the phone. This is more than the opposite direction, because it is the source that searches, calls, compresses the sound and keeps the rhythm.

**Searching and pairing.** On request the radio searches for up to a minute, in passes of about ten seconds each. It only lists devices that describe themselves as audio devices, eight at most. When you choose one, both exchange keys and recognise each other from then on. The radio has no way to compare a number, so it pairs without a confirmation. If an old device asks for a number, it answers 0000.

**Connecting.** The path from switching on to the first sound:

```mermaid
sequenceDiagram
    participant R as Radio
    participant S as Speaker
    Note over R: 2 seconds after the start
    R->>S: call, 15 seconds at most
    S-->>R: radio link, then audio connection
    R->>S: open the audio channel
    S-->>R: open
    Note over R: waits for a tap on "play",<br>then fetches the station
    loop as long as music plays
        R->>S: audio packets
    end
    S-->>R: keys and volume, at any time
```

If the speaker does not answer, the radio pauses for 8 to 12 seconds before it calls again. There is a reason for this break. Many speakers call the device they were last connected to when they are switched on. If both call at the same moment, the two calls can block each other. During the pause the speaker has its turn.

**Compressing a second time.** Bluetooth does not send the finished sound as it is, but compressed, and the format that every Bluetooth speaker understands is called SBC. The Bluetooth stack therefore compresses the sound again. The one antenna handles every second of music twice, once when it comes in and once when it goes out.

**Volume and keys.** Next to the sound there is a second channel for control. If the speaker permits it, the radio sets the volume of the speaker itself and sends the sound at full level. For this it spreads its 20 steps over the range from 0 to 127 that Bluetooth uses. Otherwise it lowers the sound itself. When you change the volume on the speaker, the radio adopts it. The keys for play, pause, stop, next and previous arrive as orders at the controller, just like a tap on the display.

## The DAC as the second way

A DAC turns numbers into a voltage that an amplifier can use. It is connected with three signal wires, and the method is called I2S:

```mermaid
flowchart LR
    ESP["ESP32"] -->|"bit clock, GPIO22"| D["DAC<br>PCM5102"]
    ESP -->|"left/right, GPIO27"| D
    ESP -->|"sound data, GPIO1"| D
    D -->|"line signal"| AMP["Amplifier or<br>active speakers"]
```

The chip has a separate unit for this that fetches the sound from the memory by itself. The radio keeps four small pieces of 5.8 milliseconds each ready for it and refills them in turn. No radio link is involved, nothing is compressed again, and nothing has to be repeated.

This makes the DAC the more comfortable way in every respect: about 40 KB more memory is free, the antenna belongs to the Wi-Fi alone, and stations with https become possible. The price is a module and five wires.

**Only one output runs at a time.** When you change from Bluetooth to the DAC, the radio ends Bluetooth completely and gets its memory back. When you change back, it releases the pins and starts Bluetooth again. A restart is not necessary.

**One wire has two jobs.** The sockets of the board do not offer many free pins. `GPIO1` is actually the line over which the board sends messages to the computer. While the DAC is playing, it carries the sound, and the console is silent. It carries the data and never the clock, because the ESP32 sends messages there when it is switched on. Without a clock, the DAC should take no notice of them.

**It starts quietly.** An amplifier may be connected to the DAC, and the radio does not know how loud it is set. After switching on, it therefore begins with step 7 of 20 at most.

## Two clocks

The station sends its music at the pace of its own clock. The output takes the sound at the pace of another one: 176,400 bytes in every second. The two clocks know nothing of each other. So who sets the pace?

**The output does.** The chain is pulled from behind, not pushed from the front:

- Bluetooth or the DAC takes sound from the sound buffer when it needs it. The function for this never waits. If something is missing, it returns silence, and the radio counts a gap. Waiting would block the whole Bluetooth stack.
- When there is space in the sound buffer, the decoder task continues. If it is full, the task waits.
- When there is space in the MP3 buffer, the network task continues. If it is full, it no longer reads from the network or from the card.
- Then the receive window of the connection fills up, 5,760 bytes in size, and the network protocol TCP tells the station to wait.

In this way the pace of the output travels back through all stages to the station, without any part having to measure time or adjust a speed. The radio never holds more data than fits into its buffers.

In the other direction the reserve helps. If no data arrives for 300 milliseconds, the radio stops the sound, collects two thirds of the buffer again and continues.

## The decoder only when it is needed

MP3 divides music into frames of 1,152 samples per channel. At 44.1 kHz that is 26 milliseconds. The decoder, Helix, takes one frame after another and calculates the sound from it, with whole numbers only. After that the radio brings everything into the same form: mono goes to both channels, and other sample rates are converted to 44.1 kHz. In the same pass it notes the level for the meter and lowers the volume if the device cannot do that itself.

The MP3 decoder is the largest single user of memory with about 31 KB. It is only allocated while something is playing.

**A place that hardly anybody can use.** The memory area for program code still has about 9 KB free. It has a peculiarity: only whole groups of four bytes can be read and written there, anything else makes the program crash. Most data is unsuitable for that. About 21 KB of the decoder, however, consist of just such whole numbers. The radio puts as much of it there as fits, and that much more of the normal memory stays free.

If a station fails, the radio tries again, first after half a second, later after 2, 5 and 15 seconds. During waits of up to two seconds the decoder stays, so that playback can continue immediately. During longer waits its memory is released.

## Memory in one piece

The sum of the free memory is only half the truth. A block of memory has to be available **in one piece**. During operation, parts are allocated and released again and again, which leaves holes, like in a car park where there is space for three cars in total but not for one bus.

These are the pieces that matter:

| What for | Size in one piece | Origin of the number |
|---|---:|---|
| MP3 buffer and sound buffer | 8 and 9 KB | source code |
| one audio packet for Bluetooth | 4,112 bytes | ESP-IDF source code |
| largest free piece, DAC, nothing playing | 108 KB | measured |
| largest free piece, Bluetooth, nothing playing | 62 to 64 KB | measured |
| largest free piece, Bluetooth, station with 320 kbit/s | 28 to 38 KB | measured |
| the same with heavy use of the web interface | 19 KB at the lowest | measured |

The radio follows a few rules so that large pieces are preserved:

- **Large buffers come first.** They are allocated once at the start, before everything else, and never change their size.
- **No allocation in the path of the sound.** Once a station is playing, network task, decoder and output work with what they already have.
- **The decoder waits for calm.** Right after the audio channel to the speaker is opened, packets pile up for a short time. A station therefore starts one second after that at the earliest.

## Changing stations without tidying up

When you change the station, four things are in progress: a network connection is open, data is on its way, the decoder is in the middle of a frame, and the output goes on fetching sound. The obvious way would be to end both tasks and start new ones. That is risky. A task that is ended from outside leaves behind what it was holding: memory, an open connection, a lock that nobody opens any more.

The radio uses **generations** instead. Every order has a number.

```mermaid
sequenceDiagram
    participant C as Controller
    participant N as Network task
    participant D as Decoder task
    C->>N: new address, order 8
    Note over N: was working on order 7,<br>closes its connection itself
    N->>D: empty the MP3 buffer, start afresh
    D-->>N: done
    Note over N: connects to the new station
    N->>D: MP3 data through the buffer
```

The controller only stores the new address and increases the number. It does not wait. The network task compares its number with the current one at every step. If they differ, its work is out of date. It ends the connection itself and in an orderly way, has the decoder task empty the buffer and starts with the new address. Both tasks live from switching on to switching off. Neither of them is ever deleted, so nothing can be left behind.

This also works if you tap the key ten times quickly. The station only starts 0.7 seconds after the last tap, and only the last number counts. Titles on the SD card and jumps within a title take the same path.

## When the radio link stalls

The hardest case is not the start and not the station change, but a poor Bluetooth connection. Packets have to be repeated, and at some point nothing gets through any more. The station continues to send in the meantime.

**What fills up the memory.** The Bluetooth stack produces packets at a fixed rhythm, whether they get through or not. It requests 4,112 bytes for each one. If the packets are not sent, it queues them, up to 27 of them (source code). That would be 108 KB, more than is free.

**The brake.** Every time the Bluetooth stack wants sound, the radio first checks two things:

- Are more than three audio packets already in memory?
- Are less than 12 KB of memory free?

If one of them is true, it returns nothing. The stack then creates no packet in this cycle, and its queue stops growing. The stack does not report how many packets it is holding. The radio counts them itself: it watches all memory requests and recognises the packets by their size.

During the stall the sound is missing, no program can change that. The brake makes sure that the radio does not run out of memory and plays on as soon as the link is up again. How the current version behaves when the connection breaks off completely has not been tested on the board yet.

## Music from the SD card

The card has more space than the radio has memory, by a factor of many thousands. A list of all titles, as a computer would create it, is out of the question: at 60 bytes per name, a thousand titles would already need about 60 KB (calculated). The radio therefore works without one.

**The card is only connected when it is needed.** While it is in use, it costs 7.6 KB (measured). As soon as you return to the stations, this memory is free again.

**The next title is found, not looked up.** The radio remembers only where it is at the moment. For the next title it goes through the folder once and keeps the name that comes next in the alphabet. If the folder is finished, it goes on with the next one. It does this while the current title is still playing, a few files at a time, so that the sound is never waiting. In a test with twelve titles in a row there was not a single gap between them (measured).

**The list works in the same way.** Only the five rows you see are in memory. When you turn the page, the radio reads the folder again. On a card with 103 folders, opening one took 4 to 19 milliseconds (measured). With hundreds of titles in one folder it will take longer, that has not been measured.

### Progress and jumping

An MP3 file does not say how long it plays, and a place in the file is not simply a place in the music.

```mermaid
flowchart TB
    T["Tap on the bar:<br>3:20 of 4:05"] --> Q{"Is there an overview<br>in the first frame?"}
    Q -->|yes| X["look up the place<br>in its table of 100 entries"]
    Q -->|no| P["calculate the place<br>from size and data rate"]
    X --> F["search from there for the beginning<br>of the next frame"]
    P --> F
    F --> G["empty the buffer,<br>play from there"]
```

With a fixed data rate, the calculation is exact. With a varying one, quiet passages take up less space than loud ones, and half the file is not half the song. Many files therefore contain an overview (Xing) with 100 entries in the first frame, and the radio follows it. It does not load the table but reads only the entries it needs. If there is no table, the average has to do, and the jump is less accurate.

If you tap several times quickly, the radio waits for 0.4 seconds and only carries out the last jump.

### Shuffle without a list

Playing all titles in a random order, each one exactly once: this usually needs a shuffled list or at least a note for each title that has already been played. The radio needs neither, it calculates the order.

Imagine the titles as numbered cards in a row. In every round the radio chooses a point in the row at random and mirrors the row there: the card on the left changes places with the one at the same distance on the right, but only if a random decision for this pair says so. After 64 such rounds the order is thoroughly mixed. As both cards of a pair always decide alike, no card is lost and none appears twice. And because every round can be calculated backwards, the key for the previous title works, too.

For this the radio stores one random start number, the number of titles and up to 16 titles that you tapped in between. That is all, regardless of how large the card is. The search for the file with the calculated number takes place in the background while the current title is playing, it took 23 milliseconds to about one second (measured with 882 titles).

## Hidden reserves

### The slow memory for sleep

The ESP32 has another 8 KB of memory that does not appear in the 520 KB. It belongs to the clock unit (RTC) and is meant to keep a few values while the chip sleeps. The radio never sleeps, so this area is free. But it is slow.

For sound data this would be out of the question. For texts it does not matter. Song titles, addresses, the list of Bluetooth devices found and the answer buffer of the web server are therefore stored there. 5.6 of the 8 KB are in use (build output).

### The station list stays in the flash

70 stations with name, short name and address can take up 24 KB. The list therefore stays where it is stored, in the flash. The radio reads a name at the moment it draws it, and an address at the moment it starts the station. The list takes up no memory.

Saving is more delicate, because flash can only be erased in blocks of 4 KB. The radio does it this way:

- There is space for two complete lists. The new one is always written to the free place.
- The header with a checksum comes last. Until then the old list is valid. If the power fails in between, nothing is lost.
- A favourite does not need a new list. It is only added as a short note of 16 bytes. Only after 254 such notes is the list written anew.

## A display without a picture memory

A complete picture of the display has 320 x 240 pixels with 2 bytes each, that is 150 KB. It is common to keep such a picture in memory and transfer it as a whole. Here that is not possible.

The radio only has a strip of four rows, 2.5 KB. It draws every field strip by strip, background and text in one go, and sends each strip to the display immediately. There is no erasing with a subsequent redrawing, so nothing flickers. For every area it remembers what was drawn last. If nothing has changed, nothing is transferred. If the title of the song changes, only the title line is redrawn. That is also the reason why the display has no animations. Only the level meter moves, and there only the segments that change are drawn. A complete page takes about 50 milliseconds when stopped and about 75 while the DAC is playing (measured).

**The screenshot** has the same problem in reverse: there is no picture in memory that could be sent. The radio therefore reads it back from the display itself, whose controller chip has its own picture memory. Two rows at a time are fetched and sent on to the browser, which makes a PNG file out of them. Between the rows the radio continues to look after the touch. The picture is therefore not a copy of what the program wanted to draw, but what is really on the display.

**The touch** is a layer that conducts where it is pressed. Such a measurement is never quite steady. The radio measures seven times and takes the middle value. A single measurement far away from the others does not count.

## A web interface without extras

The web interface is a single page without external files. It is 72 KB in size and is stored in compressed form with 19 KB. It is part of the program in the flash and is sent directly from there. Everything that can be done in the browser is done in the browser: sorting, searching, translating and creating the picture file.

The radio writes its answers into a buffer of 1.5 KB that all requests share. What is longer never exists in memory as a whole: the page and the station list go from the flash into the network in pieces of 1 KB, and an imported list is checked and written to the flash piece by piece as it arrives.

### From a click to the sound

A click on **next station** sends a short command to the radio. The web server does not carry it out itself. It passes it to the controller as an order, just as the touch does. The answer already contains the new state. Apart from that, the page asks every five seconds, and not at all while it is hidden. This is why it also shows what was changed on the device or on the speaker. The commands are listed under [Development](DEVELOPMENT.md#interface-of-the-web-interface), they can also be used by your own programs.

### The sound has priority

The web server is a single task that answers one request after another and keeps no more than two connections open. Before each piece of 1 KB it checks whether at least 24 KB of memory are free, and otherwise it waits. If a page loads a little more slowly during playback, that is the reason. The sound is not to suffer because somebody opens the page.

### Who may change something

The web interface has no password, so everyone in the home network can operate the radio. One thing is blocked nevertheless. Without protection, any web page from the internet that is open in your browser could secretly send commands to the radio.

The radio therefore checks three things with every change: whether the request carries an additional mark that foreign pages are not allowed to set, whether it comes from the radio's own page, and whether it is addressed to the radio under its own address or a simple name. The last check prevents a foreign page from redirecting its own name to the radio.

If two people edit the station list at the same time, the slower one does not overwrite the faster one. Every version of the list has a number. If the number of a change is out of date, the radio rejects it.

## Why https needs the DAC and AAC is missing

**https** is encrypted, and encryption needs memory: for the keys, for checking the certificate and for complete encrypted records that must have arrived before they can be read. With the DAC there is enough of it. During playback about 63 KB stay free, 46 KB at the lowest, and five stations tested ran without gaps (measured).

Over Bluetooth this is not possible. In a test with a real Bluetooth device the sound failed almost completely most of the time, because too little memory was free. The radio therefore does not even try. It rejects such stations over Bluetooth with the message **It only plays through the DAC**. That is more honest than a station that stutters.

**AAC** would need a second decoder. This was measured as well, separately from the radio:

| Decoder | Memory |
|---|---:|
| MP3, built in | about 31 KB |
| simple AAC (AAC-LC) | about 28 KB, calculated |
| economical AAC (HE-AAC) | about 79 KB, measured |

HE-AAC does not fit into the memory together with Bluetooth. AAC-LC alone could take the place of the MP3 decoder, but then the radio would play one part of the AAC stations and not the other. For this version it stays at MP3. The radio rejects other formats with a clear message instead of falling silent.

## Measured values

All values are from the board. They come from single measurements in the days before the first release, partly with slightly different versions of the firmware. They vary with the station, the reception and the devices.

**Sound over Bluetooth:**

| State | Free | Lowest value |
|---|---:|---:|
| Connected, nothing playing | 67 KB | 52 KB |
| Station with 320 kbit/s, after one and two minutes | 40 KB | 19 to 20 KB |
| Station with 320 kbit/s, page loaded twelve times in a row | 36 KB | 14 KB |
| Heavy use of the web interface with screenshots and station changes | not measured | 7 to 9 KB |
| MP3 file from the SD card with use of the web interface | not measured | 10 to 11 KB |

**Sound over the DAC:**

| State | Free | Lowest value |
|---|---:|---:|
| Nothing playing | 119 KB | not measured |
| Station with 320 kbit/s | 78 to 79 KB | 71 to 74 KB |
| Station with 320 kbit/s, page, state and list loaded twelve times | 75 KB | 63 KB |
| Station with https | 63 KB | 55 KB |
| Station with https and use of the web interface | 61 KB | 46 KB |
| MP3 file from the SD card with 320 kbit/s | 80 KB | 79 KB |

**Computing time** with a station at 320 kbit/s:

| Task | Share of one processor core |
|---|---:|
| Decoder | 20 to 22 % |
| Bluetooth | about 26 % of the other core |

**Dropouts over Bluetooth at 320 kbit/s:** In a run of 75 minutes 6.8 seconds of sound were missing in total. With a lot of traffic in the Wi-Fi it was much more, see [One antenna](#one-antenna-for-two-radio-systems). At 128 and 192 kbit/s nothing was missing in one minute each.

You can read off the current values yourself on the [serial console](DEVELOPMENT.md#serial-console): `s` shows the memory, `t` the tasks.

[Back to top](#how-it-works) | [Documentation](../README.md#documentation) | [Development](DEVELOPMENT.md) | [Troubleshooting](TROUBLESHOOTING.md)
