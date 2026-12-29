# Installation

**Language / Sprache: English | [Deutsch](INSTALLATION.de.md)**

[CYD-Radio](../README.md) > [Documentation](../README.md#documentation) > Installation

[What you need](#what-you-need) | [Web flasher](#install-with-the-web-flasher) | [esptool](#install-with-esptool) | [Build it yourself](#build-it-yourself) | [Connect a DAC](#connect-a-dac) | [First start](#first-start) | [Wi-Fi](#set-up-the-wi-fi) | [Speaker](#pair-a-speaker) | [SD card](#prepare-an-sd-card)

**The short way with many pictures:** the guide [First steps (PDF)](CYD-Radio-First-Steps.pdf) leads from the new board to the first station. This page explains every step in more detail and also describes the other ways.

## What you need

- **The board ESP32-2432S028R** with the display controller ILI9341. Other boards are untested, see the table at the top of the [start page](../README.md).
- **A USB cable that carries data.** Many charging cables only carry power. The original version of the board has a micro USB socket.
- **A computer** for the installation. Afterwards the radio only needs power, for example from a USB power supply.
- **A Wi-Fi at 2.4 GHz.**
- **A Bluetooth speaker or headphones**, or a [DAC](#connect-a-dac) and a stereo.
- **An SD card**, only if you want to play your own music.

There are three ways to install the firmware:

| Way | For whom |
|---|---|
| [Web flasher](#install-with-the-web-flasher) | recommended for everyone, needs only a browser |
| [esptool](#install-with-esptool) | if you prefer the command line |
| [Build it yourself](#build-it-yourself) | if you want to change the firmware |

## Install with the web flasher

The web flasher is a web page that writes the finished firmware to the board from the browser. There is no file to download, and apart from the browser you need no program.

You need a computer with a current version of **Chrome**, **Edge** or **Firefox**. It does not work with Safari, on a phone or on a tablet.

**[CYD-Radio web flasher](https://diylab-de.github.io/CYD-Radio/)**

### Step by step

1. Connect the board to the computer with a USB data cable and open the page. You can change the language at the top right.
2. Click **Connect**. The browser shows a window with the ports. Choose the one of the board and confirm. Its name usually contains `CH340`, the USB converter on the board, or `USB Serial`.
3. The page checks the board. If it has a different chip or less than 4 MB of flash, the page says so and leaves everything as it is. It cannot recognise the display controller, so compare the number on the back of the board yourself.
4. Read what the page is going to do and click **Install update** or **Delete and install**. Only then does it write to the board.
5. Leave the cable plugged in and the page open until **Finished** appears. This takes less than a minute.

<img src="images/flasher-start-en.png" alt="Start of the web flasher with the note on the tested board, the steps and the button to connect" width="480">

After the first installation, continue with [First start](#first-start). After an update the radio starts again with all your settings, playback is stopped at first.

### What happens to the stored data

The page recognises by itself whether CYD-Radio is already on the board, and tells you before it writes. It compares how the flash of the board is divided up.

| | Update | First installation |
|---|---|---|
| When | CYD-Radio is already on the board | the board is new or carries another program |
| Wi-Fi, Bluetooth device, station list and settings | are kept | are deleted, the radio starts from scratch |
| Export the station list beforehand | not necessary | only if a CYD-Radio is already running on the board |

<img src="images/flasher-update-en.png" alt="The web flasher has found a board with CYD-Radio and offers the update" width="480">

Before a first installation you have to confirm that the board may be deleted, until then the button is locked. The page does not make a copy of the present program.

<img src="images/flasher-first-en.png" alt="The web flasher announces the first installation and asks whether the board may be deleted" width="480">

If the page announces a first installation although CYD-Radio is running on the board, click **Cancel** and [export your station list](WEB-INTERFACE.md#export-and-import) first. This can happen if a new version divides up the flash differently.

If you want to start from scratch on a board with CYD-Radio, use [esptool](#first-installation). The web flasher only offers the update there.

### If the installation breaks off

If the cable is pulled or the page is closed while it is writing, the radio may not start afterwards. This does no harm to the board: connect it again and click **Try again**, or open the page once more. If it was an update, the stored data is kept even then.

If the page reports that the transfer broke off, it makes the next attempt more slowly by itself. That takes about two minutes. All messages and what helps are listed in [Troubleshooting](TROUBLESHOOTING.md#messages-in-the-web-flasher).

## Install with esptool

The program `esptool` from Espressif writes the firmware from the command line. It needs Python 3. Install it once:

```bash
python3 -m pip install esptool
```

### Check the board

Connect the board and query its flash:

```bash
esptool flash-id
```

The output must name an **ESP32** and contain the line `Detected flash size: 4MB`. The display controller cannot be seen here.

If several boards are connected, name the port, for example `esptool --port /dev/ttyUSB0 flash-id` on Linux or `esptool --port COM5 flash-id` on Windows. The port belongs in front of the command, also in the commands further down. If the computer does not find a port at all, see [Troubleshooting](TROUBLESHOOTING.md#installing).

> The `esptool` commands on this page are written for version 5. Version 4 is called `esptool.py` and spells the commands with an underscore: `flash_id`, `write_flash`, and `--erase-all` stays the same.

### Choose the file

The [latest release](https://github.com/DIYLAB-DE/CYD-Radio/releases/latest) contains two files. Which one you need depends on whether CYD-Radio is already on the board.

| File | Use | Address | Stored data |
|---|---|---|---|
| `CYD-Radio-v26.12.29-full.bin` | first installation, or starting over | `0x0` | is deleted |
| `CYD-Radio-v26.12.29-update.bin` | new version on a board that already runs CYD-Radio | `0x20000` | is kept |

Stored data means the Wi-Fi, the paired Bluetooth device, the station list, the adjustment of the touch and all settings.

### First installation

```bash
esptool --baud 460800 write-flash --erase-all 0x0 CYD-Radio-v26.12.29-full.bin
```

The option `--erase-all` clears the whole flash first, so nothing of an earlier program is left. The file itself reaches over all areas the radio uses, so it deletes the stored data even without this option. If the radio was already on the board, export your station list beforehand, see [Web interface](WEB-INTERFACE.md#export-and-import).

### Update

```bash
esptool --baud 460800 write-flash 0x20000 CYD-Radio-v26.12.29-update.bin
```

Do not use `--erase-all` here, it would delete the stored data. The address has to be right: the update file only contains the program and does not start at `0x0`.

After writing, the board restarts by itself. If the transfer breaks off, leave out `--baud 460800`, the transfer is then slower but less demanding.

## Build it yourself

Building needs ESP-IDF 5.5 and the source code of the radio:

```bash
git clone https://github.com/DIYLAB-DE/CYD-Radio.git
```

```bash
cd CYD-Radio/radio
```

On Linux, two commands are enough after that:

```bash
tools/idf.sh build
```

```bash
tools/idf.sh -b 460800 flash
```

`flash` writes the program and the partition table and keeps the stored data. What has to be installed for this and how the scripts work is described in [Development](DEVELOPMENT.md#requirements).

## Connect a DAC

This section is only for you if the sound is to go to a stereo or active speakers by cable. For Bluetooth you need no additional hardware.

A DAC is a small module that turns the digital sound of the radio into a signal for an amplifier. A module with the **PCM5102** by Adafruit has been tested. Modules with the same chip by other makers should work in the same way, but have not been tried. The two sockets of the board are enough, nothing is soldered on the board. Depending on the module, its pin strip has to be soldered on.

![Wiring: 3V3, GPIO27, GPIO22 and GND from socket CN1, GPIO1 from socket P1](images/dac-wiring-en.svg)

| Socket on the board | Pin | Goes to the DAC | Other names on modules |
|---|---|---|---|
| CN1 | `3V3` | `VIN`, supply | `VCC` |
| CN1 | `GND` | `GND`, ground | |
| CN1 | `IO22` (GPIO22) | `BCK`, bit clock | `BCLK` |
| CN1 | `IO27` (GPIO27) | `WSEL`, left/right | `LRC`, `LRCK`, `LCK` |
| P1 | `TX` (GPIO1) | `DIN`, sound data | `SDIN` |

### Step by step for the DAC

1. **Unplug the USB cable.** Only connect and disconnect wires while the board has no power.
2. Connect the four wires of the socket **CN1** and the one wire of the socket **P1** as in the table. Go by the labels on the board, not by the colours of the wires. You need two cables that fit these small four-pin sockets.
3. The other wires of **P1** stay free. One of them carries 5 volts (`VIN`), insulate its end so that it touches nothing.
4. If the module has a pin `SCK` or `MCK`, the radio does not supply this clock. Connect `SCK` to `GND` so that the PCM5102 creates the clock itself. On the Adafruit module the pin may stay free.
5. Check every wire once more, above all supply and ground.
6. Connect the output of the module to an input for playback devices on the amplifier, often labelled AUX or LINE IN. The output is not made for headphones or for loudspeakers without an amplifier.
7. Turn the amplifier down, plug in the USB cable and switch the radio to the DAC: menu, **Sound**, **DAC**.

When you change to the DAC, the radio starts with a low volume so that nothing gets loud by surprise. After that, set the volume on the amplifier and on the radio.

> `GPIO1` is also the line over which the board sends messages to the computer. While the DAC is playing, nothing readable arrives there. If installing a new version fails with the DAC connected, unplug the power and take the wire off **P1** for the installation.

## First start

The radio starts in **English**. If the picture is upside down for you, you can turn it later under **Settings**, **Rotate picture**.

### Adjust the touch

First the radio shows four crosses one after the other. Tap exactly on the centre of each one with a pen that does not scratch and hold briefly. A pen is more precise than a finger here. This is only necessary once, the values are stored.

<img src="images/display-touch-en.png" alt="Cross for adjusting the touch with the instruction to tap its centre with a pen" width="480">

### Change the language

1. After the touch, the instructions for the Wi-Fi appear. You can close them with the cross at the top right and set up the Wi-Fi later.
2. In the main view, tap the list at the bottom right and then the menu icon at the top.
3. Choose **Settings**, then **Language** and **Deutsch**.

<img src="images/display-language-en.png" alt="Choice between Deutsch and English" width="480">

The web interface uses the same setting, both always switch together. The English pages of this documentation show the English texts of the radio.

## Set up the Wi-Fi

Without a stored Wi-Fi the radio shows the instructions right away. Later you find them in the menu under **Wi-Fi**.

<img src="images/display-wifi-setup-en.png" alt="Display during the setup with the name of the Wi-Fi and the address" width="480">

1. On your phone, choose the Wi-Fi **CYD-Radio**. It has no password. If the phone complains that this Wi-Fi has no internet, stay connected anyway.
2. Open the address `http://192.168.4.1` in the browser.
3. Tap your network in the list. If it is missing, tap **Search for networks** or type the name.
4. Enter the password and tap **Connect**.

<img src="images/web-setup-en.png" alt="Setup page on the phone with a list of networks and a password field" width="320">

If everything is right, the display says **Connected. The radio is ready**. After a few seconds the radio closes its own Wi-Fi. Switch the phone back to your own network. The address of the web interface is shown in the menu under **Wi-Fi**.

If it does not work, the display says so. The Wi-Fi of the radio stays open, and you can correct the details on the page.

**If your router only admits known devices:** allow the MAC address of the radio there first. It is shown on the display during the setup.

**What you should know:** the Wi-Fi of the radio is open, so your password travels unencrypted over the air during the setup. This only concerns the moment of the setup. Do it where nobody is listening in, or use a guest network.

## Pair a speaker

1. Put the speaker or the headphones into pairing mode. How that works is described in the manual of the device. It must not be connected to a phone.
2. On the radio, open the menu, choose **Bluetooth** and then **Find device**.
3. Devices appear in the list as soon as they are found. The search takes up to a minute.
4. Tap your device.

<img src="images/display-devices-en.png" alt="List of the Bluetooth devices found" width="480">

The radio remembers the device and connects to it by itself after every start. The search is also available in the web interface.

Then choose a station from the list. The volume is 8 of 20 at first. How to continue is described in the [User guide](USER-GUIDE.md).

## Prepare an SD card

The card must be formatted with **FAT32**. Cards with up to 32 GB usually are when they are new, larger ones usually use exFAT, which the radio cannot read. A SanDisk Ultra with 32 GB has been tested, larger cards have not.

Copy your MP3 files to the card on a computer, preferably in folders, for example one per album. The radio only plays MP3 files, it ignores all others. It only reads the card and never changes it.

Insert the card and choose **SD card** in the menu. How the player works is described in the [User guide](USER-GUIDE.md#sd-player).

[Back to top](#installation) | [Documentation](../README.md#documentation) | [User guide](USER-GUIDE.md) | [Troubleshooting](TROUBLESHOOTING.md)
