# CYD-Radio

**Language / Sprache: English | [Deutsch](README.de.md)**

[Web flasher](https://diylab-de.github.io/CYD-Radio/) | [First steps (PDF)](docs/CYD-Radio-First-Steps.pdf) | [Installation](docs/INSTALLATION.md) | [User guide](docs/USER-GUIDE.md) | [Web interface](docs/WEB-INTERFACE.md) | [How it works](docs/HOW-IT-WORKS.md) | [Troubleshooting](docs/TROUBLESHOOTING.md)

CYD-Radio turns the "Cheap Yellow Display" into an internet radio with a touchscreen. The yellow board is all the hardware there is: it fetches the station over Wi-Fi, decodes it, **sends** the sound over Bluetooth to your speaker or headphones, plays MP3 files from an SD card and serves its own web interface at the same time. If you prefer a cable, connect a small DAC module and play through your stereo.

## Install: [open the web flasher in the browser](https://diylab-de.github.io/CYD-Radio/)

## First steps: [open the illustrated guide (PDF)](docs/CYD-Radio-First-Steps.pdf)

Connect the board to a computer by USB, open the web flasher and follow the steps. Apart from the browser you need no program. The guide shows the whole way from the new board to the first station with many pictures, and the most important keys on a sheet to print. Every way to install the firmware is described under [Installation](docs/INSTALLATION.md#install-with-the-web-flasher).

[<img src="docs/images/radio.jpg" alt="CYD-Radio playing a station, with a DAC module connected and a toy tiger behind it" width="720">](docs/USER-GUIDE.md)

> **Tested on one board only:** the **ESP32-2432S028R** with 2.8 inch display, touchscreen and the display controller **ILI9341**. The number is printed on the back. Other boards of the series and versions with the display controller ST7789 are **untested**, they may show wrong colours or no picture at all.

| How to recognise your board | What it means |
|---|---|
| `ESP32-2432S028R` on the back, **one** USB socket (micro USB) | the original version, usually with the ILI9341. This is the tested one |
| the same number, but **two** USB sockets (micro USB and USB-C) | often a later version with the ST7789, **untested** |
| another number, for example `ESP32-2432S024R` or `ESP32-3248S035R` | another board of the series, **untested** |

The number of USB sockets is a clue and not proof, because sellers do not name the display controller. The versions are compared in the [collection of the CYD community](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/cyd.md) and in the [board definitions by rzeldent](https://github.com/rzeldent/platformio-espressif32-sunton).

On this page: [What makes it special](#what-makes-it-special) | [What it can do](#what-it-can-do) | [Pictures](#pictures) | [Quick start](#quick-start) | [The story of the CYD](#the-story-of-the-cyd) | [How it works](#how-it-works) | [Documentation](#documentation) | [Limits](#limits-of-this-version) | [Licence](#licence)

## What makes it special

An ESP32 can play internet radio, and it can send sound over Bluetooth. It can also show a touch interface, read an SD card and answer a browser. The hard part is doing all of this on one board that has no additional memory. This is what the jobs have to share:

| What is there | How much |
|---|---|
| Memory of the chip | 520 KB, without the additional memory chip (PSRAM) that many other boards carry |
| Free with Wi-Fi and Bluetooth connected, nothing playing | about 67 KB, measured |
| Free while a station with 320 kbit/s plays over Bluetooth | 35 to 40 KB, at times only 19 KB, measured |
| For comparison: one second of finished sound | 172 KB, calculated |
| For comparison: one complete picture of the display | 150 KB, calculated |
| Antennas for Wi-Fi and Bluetooth | one, both take turns |
| Flash for program, stations and settings | 4 MB |

Neither a second of sound nor a single picture fits into the free memory. That it works nevertheless comes from many small decisions:

- **The reserve is kept where it is small.** The radio stores the music while it is still compressed as MP3. Only 52 milliseconds are kept as finished sound.
- **The display is drawn without a picture memory.** A strip of four rows is all it needs, 2.5 KB instead of 150.
- **70 stations take up no memory.** The list stays in the flash and is read directly from there. The page of the web interface does the same.
- **The SD card is played without a list.** Order, folders and even the shuffled sequence are worked out when they are needed, whether there are ten titles on the card or ten thousand.
- **Bluetooth only runs when it is used.** With a DAC its memory stays free, and that is what makes stations with https possible.
- **The numbers can be checked.** [How it works](docs/HOW-IT-WORKS.md) says where they come from: measured on the board, calculated or read in the source code. What has not been tested is listed as well, under [Limits](#limits-of-this-version).

## What it can do

- **Internet radio in MP3** with the title of the current song if the station sends it. 70 stations are already stored, you can change every one of them.
- **Sound over Bluetooth** to a speaker or headphones: search, tap, done. From then on the radio connects by itself.
- **Sound over a DAC** if you prefer a cable: five wires to a module with the PCM5102, without soldering on the board. See [Connect a DAC](docs/INSTALLATION.md#connect-a-dac).
- **Your own music from the SD card**: play whole folders, jump within a title, shuffle all titles. This also works without Wi-Fi.
- **Operation by touch** with large keys, station list, favourites and a big clock.
- **Web interface** for phone and computer: operate the radio, edit, sort, export and import the stations, save a screenshot.
- **Setup without a computer**: the radio opens its own Wi-Fi, you enter your network on the phone.
- **English and German**, switchable on the device and in the web interface.
- **Quiet display** without animations. Only the level meter moves with the sound.

## Pictures

The display pictures were made on a PC with the drawing code of the radio, enlarged threefold. All of them show sample data. A click on a picture opens it in full size.

| Listen to a station | Choose a station | Menu |
|---|---|---|
| [![Main view while playing](docs/images/display-main-en.png)](docs/images/display-main-en.png) | [![Station list with favourites](docs/images/display-stations-en.png)](docs/images/display-stations-en.png) | [![Menu with sound, Bluetooth, Wi-Fi, settings, SD card and info](docs/images/display-menu-en.png)](docs/images/display-menu-en.png) |
| **Play the SD card** | **Choose a folder** | **Find a speaker** |
| [![SD player with progress bar](docs/images/display-player-en.png)](docs/images/display-player-en.png) | [![Folders of the SD card with a play key each](docs/images/display-folders-en.png)](docs/images/display-folders-en.png) | [![List of the Bluetooth devices found](docs/images/display-devices-en.png)](docs/images/display-devices-en.png) |

| Web interface on the computer | On the phone |
|---|---|
| [<img src="docs/images/web-radio-en.png" alt="Web interface with the current station, favourites and all stations" width="560">](docs/images/web-radio-en.png) | [<img src="docs/images/web-phone-en.png" alt="Web interface on the phone" width="220">](docs/images/web-phone-en.png) |

## Quick start

1. **Install the firmware.** Connect the board to a computer by USB and open the [web flasher](https://diylab-de.github.io/CYD-Radio/). The other ways are described under [Installation](docs/INSTALLATION.md).
2. **Adjust the touch.** The radio starts in English and shows four crosses one after the other. Tap each one with a pen and hold briefly.
3. **Set up the Wi-Fi.** Choose the Wi-Fi **CYD-Radio** on your phone, open `http://192.168.4.1` in its browser, choose your network and enter the password.
4. **Choose the sound.** Put the speaker or the headphones into pairing mode. On the display, tap the list at the bottom right, then the menu icon at the top, **Bluetooth** and **Find device**, and select the device.
5. **Play.** Go back to the main view and tap the triangle, or choose a station from the list.

To switch to German, choose **Settings** and **Language** in the menu.

| Key in the main view | Effect |
|---|---|
| arrows with a bar | previous or next station |
| square or triangle | stop or play |
| minus and plus | volume |
| list | all stations, from there to the menu |
| star at the top right | makes the current station a favourite |

## The story of the CYD

The board comes with a rather unwieldy name: ESP32-2432S028R. In May 2023 Brian Lough suggested calling it "Cheap Yellow Display", CYD for short, and put a [collection of information and examples](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display) on GitHub. The [first version of its description](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/commit/94d1a4a5) already explains the idea: the hardware was good and cost about 15 dollars including shipping, but there was hardly any documentation, just a link to an archive with files. A community was to fill this gap together.

It worked. In October 2023 [Hackaday reported](https://hackaday.com/2023/10/28/cheap-yellow-display-builds-community-through-hardware) on the board and on the knowledge that was being collected around it. In August 2025 [Elektor described it](https://www.elektormagazine.com/news/cheap-yellow-display-board) as one of the most talked-about ESP32 boards of the past years and offered it in a bundle with a book of more than 200 pages.

There are good reasons for its popularity:

- **Everything is on one board.** ESP32, display, touch, card slot and USB are already connected. Nothing has to be soldered before the first program runs.
- **It is cheap enough to try something out.** About 15 dollars bought a small computer with a colour touchscreen when the collection started.
- **It is not alone.** The [list of projects](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PROJECTS.md) has more than 50 entries, among them displays for music services and 3D printers, weather stations, control panels for the smart home and emulators for old home computers and consoles.
- **It still inspires new ideas.** In 2026 alone, Hackaday showed it as a [pocket organiser](https://hackaday.com/2026/09/26/cheap-yellow-display-dreams-of-pda), as an [offline encyclopaedia](https://hackaday.com/2026/08/29/wikipedia-on-a-cheap-yellow-display) and as a [tiny television](https://hackaday.com/2026/09/17/your-cyd-is-now-a-telly).

Its weak spot is known as well: it has no additional memory. There are people who [solder a memory chip onto it](https://hackaday.com/2026/05/30/cheap-yellow-display-with-boosted-psram-turned-snazzy-emulator-station) for that reason. CYD-Radio goes the other way and makes do with what is there.

## How it works

```mermaid
%%{init: {"flowchart": {"rankSpacing": 32, "nodeSpacing": 36, "subGraphTitleMargin": {"top": 4, "bottom": 18}}}}%%
flowchart TB
    ST([Station on the internet]) -->|MP3 over Wi-Fi| NET
    SD([SD card]) -->|MP3 files| NET
    subgraph BOARD["Cheap Yellow Display with the ESP32"]
        NET["Fetch the music<br>take out the titles"] --> B1[("MP3 buffer<br>8 KB")]
        B1 --> DEC["Decode MP3<br>44.1 kHz stereo"]
        DEC --> B2[("Sound buffer<br>9 KB, 52 ms")]
        B2 --> OUT{"Sound output"}
        TCH[Touch] --> CTL["Controller<br>one place decides"]
        CTL --> DSP[Display]
        CTL <--> WEB[Web server]
        CTL -->|which station, which title| NET
    end
    OUT -->|over Bluetooth| SP(["Speaker,<br>headphones"])
    OUT -->|over five wires| DAC(["DAC and stereo"])
    WEB <-->|web page over Wi-Fi| PH([Phone or computer])
```

**Wi-Fi and the shared antenna.** Wi-Fi and Bluetooth use the same band at 2.4 GHz, and the chip has only one antenna for them. It switches back and forth so quickly that both seem to run at the same time. What is lost in between is sent again. Details: [One antenna](docs/HOW-IT-WORKS.md#one-antenna-for-two-radio-systems), [Getting into the Wi-Fi](docs/HOW-IT-WORKS.md#getting-into-the-wi-fi)

**Fetching the music and keeping a reserve.** A station is a download that never ends. The radio requests it the way a browser requests a page, and picks out the song titles that are mixed in with the sound. The MP3 data goes into a buffer of 8 KB. At 128 kbit/s that is half a second of music, enough to bridge short gaps. Titles from the SD card take the same path. Details: [The path of the sound](docs/HOW-IT-WORKS.md#the-path-of-the-sound), [Fetching the stream](docs/HOW-IT-WORKS.md#fetching-the-stream)

**Decoding MP3.** The decoder turns the compressed data into finished sound, whatever the station sends. The computing power is not the difficulty, this takes about a fifth of one of the two processor cores. But the decoder needs 31 KB of memory and is therefore only loaded while something is playing. Details: [The decoder only when it is needed](docs/HOW-IT-WORKS.md#the-decoder-only-when-it-is-needed)

**Two ways out.** Over Bluetooth the radio takes the role of a phone: it searches for the speaker, pairs with it, compresses the sound again and sends it. Over the DAC it sends the finished sound through wires to a module that turns it into a signal for the stereo. Only one of the two runs at a time. Details: [The radio as a Bluetooth source](docs/HOW-IT-WORKS.md#the-radio-as-a-bluetooth-source), [The DAC as the second way](docs/HOW-IT-WORKS.md#the-dac-as-the-second-way)

**SD card.** Progress bar, jumping and shuffle work without a list of the titles in memory. The radio finds its way around the card with very small notes. Details: [Music from the SD card](docs/HOW-IT-WORKS.md#music-from-the-sd-card)

**Controller, display and web interface.** Touch, web interface and the keys on the speaker only drop off messages, and a single place in the program decides what happens. Only the fields of the display that have changed are drawn. The web interface is sent directly from the flash. Details: [Overview](docs/HOW-IT-WORKS.md#overview), [A display without a picture memory](docs/HOW-IT-WORKS.md#a-display-without-a-picture-memory), [A web interface without extras](docs/HOW-IT-WORKS.md#a-web-interface-without-extras)

## Documentation

| Topic | Page |
|---|---|
| From the new board to the first station, with many pictures | [First steps (PDF)](docs/CYD-Radio-First-Steps.pdf) |
| Board, firmware, DAC, first start, Wi-Fi and speaker | [Installation](docs/INSTALLATION.md) |
| Keys, views, SD player and menu | [User guide](docs/USER-GUIDE.md) |
| Station list, favourites, export and import, screenshot | [Web interface](docs/WEB-INTERFACE.md) |
| Wi-Fi, Bluetooth, web interface, SD card and MP3 at the same time on a small chip | [How it works](docs/HOW-IT-WORKS.md) |
| Building, structure of the code, tools, interface | [Development](docs/DEVELOPMENT.md) |
| What is new in each version | [Changelog](CHANGELOG.md) |
| When something does not work | [Troubleshooting](docs/TROUBLESHOOTING.md) |
| Origin and licences of third-party parts | [Licences](docs/LICENSES.md) |

## Limits of this version

- **Only one board has been tested**, the ESP32-2432S028R with the ILI9341. See the table at the top of this page.
- **MP3 only.** Stations in AAC, HLS or other formats are rejected with a message and stay in the list. The SD player plays MP3 files only, too.
- **Stations with 320 kbit/s can drop out over Bluetooth**, above all when there is a lot of traffic in the Wi-Fi. Over the DAC they do not have this problem. At 128 and 192 kbit/s no sound was missing over Bluetooth in tests of one minute each.
- **https only over the DAC.** Over Bluetooth the memory is not sufficient for it, the radio says so.
- **The speaker connector of the board is not used.** Sound comes over Bluetooth or a DAC. A module with the PCM5102 has been tested, other modules have not.
- **SD card with FAT32.** A SanDisk Ultra with 32 GB has been tested. Larger cards are untested and usually have to be reformatted, because they come with exFAT.
- **No update over the web interface yet.** New versions are installed by USB.
- **The web interface has no password.** Anyone in your Wi-Fi can operate the radio. It does not belong on the internet, so do not set up port forwarding to it.
- **The Wi-Fi for the setup is open.** During the setup your Wi-Fi password travels unencrypted over the air.
- **2.4 GHz only.** The ESP32 does not know Wi-Fi at 5 GHz.
- **The installation has only been tried with Firefox on Linux.** There the first installation on a completely erased board and updates work with the web flasher. Chrome and Edge have not been tried with a real board, nor have Windows and macOS.
- **Not everything has been tested.** Still open are, for example, playback over many hours, folders with hundreds of titles, removing the card during playback and the web interface in browsers other than Chrome. Only one Bluetooth speaker has been used so far.
- **Log and serial console are in German.** They are meant for development and are not needed for listening.

## Licence

The source code of CYD-Radio is licensed under the [GPL-3.0](LICENSE) with [additional permissions](ADDITIONAL-PERMISSION.md) that allow passing it on combined with the Helix MP3 decoder and with the libraries for Wi-Fi, Bluetooth and the processor that ESP-IDF supplies only as binary files. Libraries and fonts keep their own licences, see [Licences](docs/LICENSES.md).

[Back to top](#cyd-radio) | [Installation](docs/INSTALLATION.md) | [User guide](docs/USER-GUIDE.md) | [How it works](docs/HOW-IT-WORKS.md)
