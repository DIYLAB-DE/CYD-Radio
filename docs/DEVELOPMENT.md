# Development

**Language / Sprache: English | [Deutsch](DEVELOPMENT.de.md)**

[CYD-Radio](../README.md) > [Documentation](../README.md#documentation) > Development

[Requirements](#requirements) | [Building and flashing](#building-and-flashing) | [Structure](#structure) | [Tools](#tools) | [Web flasher](#web-flasher) | [Pictures](#pictures-of-this-description) | [Guide as a PDF](#illustrated-guide-as-a-pdf) | [Serial console](#serial-console) | [Interface](#interface-of-the-web-interface) | [Station list](#station-list) | [Screenshot](#screenshot) | [Formatting](#formatting)

This page is for everyone who wants to build or change the firmware. Why the parts are arranged as they are is explained in [How it works](HOW-IT-WORKS.md).

> All comments in the code are in English. The log, the serial console and the output of the tools are in German.

## Requirements

- **ESP-IDF 5.5.x**, best installed with the [Espressif Installation Manager](https://github.com/espressif/idf-im-ui) (EIM). `tools/idf.sh` activates the newest 5.5 version installed there. With another kind of installation, activate its environment beforehand (`. ./export.sh` in the folder of the IDF), `tools/idf.sh` then uses it. Other versions of the IDF are rejected when building.
- **For the tools:** Python 3 with `pyserial`, and `gcc` for everything that runs on the computer. The tests in a browser also need Node.js from version 22 and Google Chrome, the pictures of this description and the illustrated guide need ImageMagick in addition.
- **On Linux** the user account must be in the group `dialout` so that the serial port can be reached without `sudo`. The name of the group differs between distributions.

The MP3 decoder is loaded as a component into `managed_components/` during the first build. For that the computer needs the internet once.

The scripts in `tools/` are written for Linux and have only been used there. On Windows and macOS you can call `idf.py` directly in the activated environment of the IDF.

## Building and flashing

The firmware is in the folder `radio/`. All commands on this page are called there. The [web flasher](#web-flasher) lies beside it.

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

`tools/idf.sh` passes all arguments on to `idf.py`. The path in the last command is the one under which the USB converter CH340 of the board appears on Linux. It carries no serial number, so several boards of this kind cannot be told apart by it. In that case connect only one, or name the port directly, for example `/dev/ttyUSB0`.

After changes to `sdkconfig.defaults`, delete the file `sdkconfig` first, otherwise the old values still apply.

The flash is divided up in `partitions.csv`:

| Area | Address | Size | Content |
|---|---|---:|---|
| bootloader | `0x1000` | up to 28 KB | starts the program |
| partition table | `0x8000` | 4 KB | the division shown here |
| `nvs` | `0x9000` | 92 KB | Wi-Fi, pairing, settings |
| `ota_0` | `0x20000` | 1,920 KB | the program, currently around 1,790 KB |
| `ota_1` | `0x200000` | 1,920 KB | reserved for the next program during an update, not used yet |
| `stations` | `0x3E0000` | 64 KB | station list, two places of 32 KB each |
| `otadata` | `0x3F0000` | 8 KB | says which of the two programs starts |

`flash` writes bootloader, partition table, `otadata` and program. The areas `nvs` and `stations` stay as they are.

About 7 % of the program area is still free. Anyone who adds something should keep an eye on the size that is shown at the end of the build.

## Structure

| File in `main/` | Task |
|---|---|
| `main.c` | order of the start |
| `app.c` | controller: rules for playback, output and stored values |
| `ui.c` | task of the controller: orders, touch and drawing |
| `radio.c` | playback: network task, decoder task and buffers |
| `stream.c` | receives a station, takes out titles and packaging |
| `decoder.c` | Helix MP3 decoder, volume, sample rate converter |
| `player.c`, `folder.c` | SD player: titles, folders, next title, jumping |
| `tags.c`, `shuffle.c` | information in MP3 files, calculated random order |
| `sdcard.c` | connects and checks the card |
| `audio_out.c` | choice of the output, driver for the DAC |
| `bt_audio.c` | Bluetooth source, device search, keys and volume of the device |
| `net.c`, `wallclock.c` | Wi-Fi and its setup, time and time zones |
| `web.c`, `www/radio.html`, `www/setup.html` | web server and its two pages |
| `stations.c`, `exchange.c`, `json.c` | station list in the flash, export and import |
| `view.c`, `view_card.c`, `pages.c` | main view, SD player and lists, all other pages |
| `gfx.c`, `fonts.c`, `lcd.c`, `touch.c` | drawing, fonts, drivers for display and touch |
| `text.c`, `utf8.c` | texts in German and English, safe shortening of texts |
| `settings.c` | all stored values except the station list |
| `board.c`, `board.h` | pins and differences between boards, name and version |
| `console.c`, `stats.c` | serial console, measured values |

All ways to operate the radio (touch, web interface, console, keys on the speaker) send orders to the controller. Only its task changes the state.

The path of the sound: `radio.c` receives the station or reads the card in one task and fills the buffer for MP3 data. A second task decodes from it, converts to 44.1 kHz stereo and fills the sound buffer. The output fetches the sound from there at its own pace. The function that delivers it to the Bluetooth stack must never block.

### Texts and languages

Every text a user sees on the display is in `text.c`, with a key and the German and English wording. The web interface has its own dictionary in `www/radio.html` and `www/setup.html`, with the same keys in both languages. `tools/preview.py` checks whether the texts fit into their fields and draws every page in both languages.

After a change to a page of the web interface, `tools/pack.py` has to compress it again. The compressed files belong to the source code.

### Memory

Without PSRAM, memory is the bottleneck. The most important settings are commented in `sdkconfig.defaults` (no Bluetooth Low Energy, small Wi-Fi buffers) and at the top of `radio.c` (sizes of the buffers). Texts and lists that are rarely used are kept in the slow RTC memory with `RTC_SLOW_ATTR`. Measured values are under [How it works](HOW-IT-WORKS.md#measured-values).

Anyone who changes something here should compare the commands `s` and `t` of the console before and after, when stopped and during playback.

## Tools

| Call | Purpose |
|---|---|
| `tools/idf.sh ...` | activates the environment of the IDF and calls `idf.py` |
| `tools/mon.py 5` | reads the serial port for 5 seconds without restarting the board |
| `tools/mon.py 4 s "sender 3" t` | sends commands to the console, then reads for 4 seconds |
| `tools/shot.py picture.png` | fetches a picture of the display through the serial port |
| `tools/preview.py` | draws all pages of the display on the computer (`tools/out/preview/`) and checks them |
| `tools/web.py` | a simulated radio for the web interface at `http://localhost:8080` |
| `tools/web_test.py` | tests the web server of the firmware on the computer |
| `tools/web_browser.mjs` | operates the web interface in a real browser and takes pictures (`tools/out/web/pictures/`) |
| `tools/stations_test.py` | tests the storage of the station list, including power failures at every stage |
| `tools/exchange_test.py` | tests export and import, also with random changes to the files |
| `tools/card_test.py` | tests the SD player with a card in memory and all its errors |
| `tools/pack.py` | compresses the pages of the web interface, `--check` only compares |
| `tools/docs_pictures.py` | makes the pictures of this description anew |
| `tools/mkfont.py` | makes the fonts and icons anew, the icons come from `tools/icons.py` |

The tests and the preview use the code of the firmware and only replace the hardware and the IDF. They need no board. `tools/card_test.py` also uses the file system of the installed IDF.

`tools/mon.py` and `tools/shot.py` find the board by themselves. Set the environment variable `CYD_PORT` to use another port:

```bash
CYD_PORT=/dev/ttyUSB0 tools/mon.py 4 s
```

### Web flasher

The web page that installs the firmware from the browser is not part of the firmware. Page and tool are in the main folder of the project, next to `radio/`:

| Folder or call | Purpose |
|---|---|
| `../webflasher/` | the page, with the library [esptool-js](https://github.com/espressif/esptool-js) included unchanged |
| `../tools/webflasher/webflasher.py build` | checks the last build and puts together the page and the files for the release |
| `../tools/webflasher/webflasher.py serve` | serves the page on your own computer, also with a simulated board |
| `../tools/webflasher/webflasher.py compare ADDRESS` | compares a published page with your own |
| `../tools/webflasher/test_webflasher.py` | tests tool and page with a simulated board, in Chrome and Firefox if they are installed |
| `../tools/webflasher/pictures.py` | makes the pictures of the page, `tools/docs_pictures.py` calls it as well |

`build` writes to `tools/webflasher/out/`: the finished page to `site`, the files `CYD-Radio-<version>-full.bin` and `CYD-Radio-<version>-update.bin` to `release`. Both contain exactly the bytes that the page writes as well. After that, `serve` shows the page at `http://localhost:8642/`, where it writes to a connected board. At `http://localhost:8642/_sim/` the same page runs with a simulated board.

The page recognises an update by the partition table. If its checksum on the board matches its own, the page writes the program to `ota_0` and then puts `otadata` back into its initial state, so that the board starts this program and not one in `ota_1`. In every other case it empties `nvs` and `stations` and writes the bootloader, the program, `otadata` and, last of all, the partition table. That way an interrupted attempt counts as a first installation again the next time. A change to `partitions.csv` turns every update into a first installation.

## Pictures of this description

One command makes all pictures of the display, the web interface and the web flasher in both languages and writes them to `docs/images/`. It takes about a minute:

```bash
tools/docs_pictures.py
```

The pictures show the real pages of the firmware with made-up stations, devices and networks. The display is enlarged three times without blurring, every pixel becomes a square of nine. `display`, `web` or `flasher` as an argument only makes this part. A new picture needs one line in the tables at the top of the script, for the web flasher in `../tools/webflasher/pictures.py`.

The drawings of the DAC wiring (`dac-wiring-*.svg`) are written by hand. The diagrams are in the text of the pages and are drawn by GitHub.

## Illustrated guide as a PDF

One command makes the guide for the first steps in both languages and writes [CYD-Radio-First-Steps.pdf](CYD-Radio-First-Steps.pdf) and [CYD-Radio-Erste-Schritte.pdf](CYD-Radio-Erste-Schritte.pdf) to `docs/`. It takes a few seconds:

```bash
../tools/first-steps/first_steps.py
```

The texts are in the script, German and English side by side. The names of the keys are not, they come from `main/text.c`, the pages in `main/www/` and `../webflasher/texts.js`. The pictures come from `docs/images/`. If the photos `radio.jpg` and `radio-back.jpg` are in that folder, the guide shows them on the title page and next to the notes on the right board. Run the command again after a change to one of these sources or to the version.

The tool needs Google Chrome, ImageMagick and the font [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic). It stops if a page is too full, if a picture is missing or if a name does not exist, and then leaves the files in `docs/` as they are. With the same browser and the same fonts it always makes the same files. `--keep DIR` also leaves the pages as HTML in a folder.

## Serial console

115200 baud, `hilfe` shows the list of commands. Commands, log and answers are in German. While the DAC is playing, nothing readable arrives on the computer, because the sound uses the same pin (`GPIO1`). The radio still receives commands during that time.

| Command | Effect |
|---|---|
| `s` | state of Wi-Fi, output and playback, free memory |
| `t` | tasks with stack reserve and computing time |
| `start`, `stopp`, `vor`, `zurück` | start and stop playback, next and previous |
| `sender`, `sender 3` | show the station list, play the station in slot 3 |
| `url http://...` | play an address that is not in the list |
| `laut 0-20` | volume |
| `ausgabe dac`, `ausgabe bt` | sound output |
| `stumm an`, `stumm aus` | deliver digital silence, for measurements |
| `suche`, `liste`, `wahl 1`, `vergessen` | search for, list, choose and forget Bluetooth devices |
| `zufall an`, `zufall aus`, `karte` | shuffle on the SD card, check the card |
| `seite menü` | open a page of the display |
| `tap X Y` | simulate a tap on the display |
| `sprache de`, `sprache en`, `drehen` | language, rotate the picture |
| `shot` | send the content of the display, used by `tools/shot.py` |
| `kalweg` | delete the adjustment of the touch |
| `neustart` | restart |

The log contains the name of the Wi-Fi and addresses of devices. Remove both before you publish a recording.

## Interface of the web interface

| Path | Content |
|---|---|
| `GET /` | the page |
| `GET /api/state` | state as JSON |
| `GET /api/stations` | names, short names and favourites of all slots |
| `GET /api/station?3` | one slot with its address, counted from 1 |
| `GET /api/devices`, `GET /api/networks` | results of the search for Bluetooth devices and for networks |
| `GET /api/zones`, `GET /api/info` | time zones, version and data of the device |
| `GET /api/export` | station list as a file, format see [Station list](#station-list) |
| `GET /api/screenshot` | content of the display, see [Screenshot](#screenshot) |
| `POST /api/do` | a command with up to two numbers, see below |
| `POST /api/edit` | change one slot: one line each for the number of the list, slot, favourite (`0` or `1`), short name, name and address. Three empty texts empty the slot |
| `POST /api/order` | sort: number of the list, then the 70 previous slots in their new order, separated by spaces |
| `POST /api/device` | choose the Bluetooth device with this address |
| `POST /api/wifi` | new Wi-Fi: name and password on one line each |
| `POST /api/import` | check a file, see [Station list](#station-list) |

The commands for `/api/do`:

| Command | Effect |
|---|---|
| `play 1`, `play 0` | start and stop playback |
| `step 1`, `step -1` | next and previous |
| `station 3` | play the station in slot 3 |
| `volume 9` | volume from 0 to 20 |
| `favourite 3 1`, `favourite 3 0` | make slot 3 a favourite or not |
| `bluetooth 1`, `bluetooth 0` | sound over Bluetooth or over the DAC |
| `scan 1`, `scan 0`, `forget` | start and end the search for devices, forget the device |
| `shuffle 1`, `shuffle 0` | shuffle on the SD card |
| `language 0`, `language 1` | German, English |
| `zone N`, `brightness N`, `rotated 0` or `1` | time zone, brightness from 10 to 100, picture rotated |
| `apply ID`, `discard ID` | adopt a checked import or drop it |
| `restart` | restart |

Every `POST` request must carry the header `X-CYD-Radio`, its content does not matter. The `Host` has to be the address of the radio or a name without a dot, and an `Origin`, if there is one, has to match it. This is how a command from your own program looks:

```bash
curl -H "X-CYD-Radio: 1" -d "volume 6" http://192.168.1.23/api/do
```

The address is an example, you find that of your radio in the menu under **Wi-Fi**. The answer is the new state. In case of an error the answer contains the field `error`: 400 for a wrong request, 403 for a foreign origin, 404 for an unknown path, 409 if the radio cannot do it at the moment or the list has changed in the meantime, and 503 if there is not enough memory for a screenshot.

While the Wi-Fi is being set up, only the page, the state, the search for networks, the language and the Wi-Fi are accessible. The web interface has no password, and the password for the Wi-Fi travels unencrypted. What this means for you is under [Security](WEB-INTERFACE.md#security).

## Station list

The list has 70 slots. The file for export and import is JSON:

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

| Field | Content |
|---|---|
| `slot` | slot from 1 to 70 |
| `shortName` | up to 23 bytes |
| `name` | up to 63 bytes |
| `url` | up to 255 bytes, begins with `http://` or `https://` |
| `preset` | favourite, yes or no |

The bytes count as UTF-8, so an umlaut takes up two. The format has fixed names so that lists can be exchanged with other radios that use it. `format` is therefore always the same, and the import accepts two more identifiers of this family. Stations that this radio cannot play are kept as well and exported unchanged. A file may be up to 64 KB in size.

An import has two steps. `POST /api/import` checks the file while it is arriving, writes the list to the free place in the flash and answers with a number and a summary. Only `apply` with this number makes it valid. Until then the old list applies.

In the flash there are two places of 32 KB each. The header with the checksum is written last, until then the old place is valid, also after a power failure. A change of favourites is appended as a note of 16 bytes. If no list is stored at all, the radio adopts the built-in one. A list that you have emptied yourself stays empty.

## Screenshot

The picture is read back from the memory of the display and therefore also shows drawing errors. Swapped or inverted colours and the actual look on the glass cannot be seen.

`GET /api/screenshot` delivers 240 rows of 320 pixels each, from the top left to the bottom right, in groups. Each group begins with one byte `n`. Below 128, `n + 1` different pixels follow. From 128, a single pixel follows that appears `n - 126` times. A pixel has two bytes, five bits red, six green, five blue, low byte first. The browser makes the PNG file out of it.

The controller reads two rows at a time, in between it serves the display and the touch. If the display changes in the meantime, the picture can contain parts of both states.

## Formatting

Indentation and braces are defined in `.clang-format`. `clang-format` is one of the tools of the IDF (esp-clang). If it is missing, `idf_tools.py install esp-clang` installs it.

```bash
~/.espressif/tools/esp-clang/*/esp-clang/bin/clang-format -i main/radio.c
```

`main/fonts.c` and `main/fonts.h` are generated files. They are made by `tools/mkfont.py` and are not changed by hand.

[Back to top](#development) | [Documentation](../README.md#documentation) | [How it works](HOW-IT-WORKS.md) | [Licences](LICENSES.md)
