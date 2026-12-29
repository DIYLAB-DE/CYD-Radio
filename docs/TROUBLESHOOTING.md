# Troubleshooting

**Language / Sprache: English | [Deutsch](TROUBLESHOOTING.de.md)**

[CYD-Radio](../README.md) > [Documentation](../README.md#documentation) > Troubleshooting

[Installing](#installing) | [Messages on the display](#messages-on-the-display) | [Touch and picture](#touch-and-picture) | [Wi-Fi](#wi-fi) | [Bluetooth](#bluetooth) | [DAC](#dac) | [Sound](#sound) | [SD card](#sd-card) | [Web interface](#web-interface) | [Common questions](#common-questions) | [Still stuck](#still-stuck)

## Installing

| What you see | Cause and remedy |
|---|---|
| The board is missing from the list of the browser, or `esptool` does not find a port | Often the cable only carries power, try another one. If the board is missing even with a good cable, install the driver for its USB converter CH340 |
| On Linux the board never answers, or `esptool` reports `Permission denied` | Your user account may not access the port. On many distributions this helps: `sudo usermod -aG dialout $USER`, then log in again. A browser from Flatpak or Snap can be blocked in addition, use one from the packages of the distribution in that case |
| `esptool` reports `Failed to connect` | Close other programs that use the port. If that does not help, unplug the cable, hold down the button **BOOT** on the board, plug the cable in again and release the button. Then start the installation once more |
| The installation fails since a DAC has been connected | Unplug the power and take the wire off socket **P1** for the installation. It is on the same line as the USB converter |
| The transfer breaks off | Use another cable or USB port. In the web flasher, click **Try again**, the next attempt is slower by itself. With `esptool`, leave out `--baud 460800` |
| The display stays dark after the installation or the board keeps restarting | Unplug the board and plug it in again. If that does not help, repeat the [first installation](INSTALLATION.md#first-installation) and mind the address `0x0` |
| Nothing works after an update with `esptool` | The update file belongs at the address `0x20000`. If it was written elsewhere, only the first installation helps, which deletes the stored data |

### Messages in the web flasher

| Message | What to do |
|---|---|
| **This browser cannot access the board** | Open the page on a computer in a current version of Chrome, Edge or Firefox |
| **No port was chosen** | The window of the browser was closed without a choice. Click **Try again** and choose the port of the board |
| **The board does not answer** | Close other programs that use the port, for example a serial monitor. If that does not help, use the button **BOOT** as described above |
| **This board has an ...** | The board has another chip. CYD-Radio only runs on boards with the plain ESP32 |
| **This board has ... MB of flash memory, CYD-Radio needs 4 MB** | The firmware does not fit on this board |
| **It is probably a different board** | The flash is larger than on the ESP32-2432S028R. Click **Cancel** if you have several boards connected and chose the wrong one |
| **The size of the flash memory could not be read** | Try again, preferably with another cable |
| **The firmware could not be found**, **could not be loaded completely**, **is damaged** | Check the internet connection, reload the page and try again. Nothing was written to the board |
| **The transfer broke off**, **The connection to the board is gone** | Plug the cable in firmly or use another one, then click **Try again** |
| **The board does not hold what was written** | Try again, preferably with another cable. If the message keeps coming back, the flash of the board may be faulty |

An installation that breaks off does no harm to the board, you can repeat it as often as you like. For an unexpected error, the log at the bottom of the page helps. It contains the MAC address of the board, so remove that before you publish it.

## Messages on the display

Messages appear in the main view in place of performer and title. If something does not work, the first line is yellow, and the second one says what you can do.

| Message | Meaning | What to do |
|---|---|---|
| **Wi-Fi is not set up yet** | no network is stored | set up the Wi-Fi, see [Installation](INSTALLATION.md#set-up-the-wi-fi) |
| **Connecting to Wi-Fi...**, **No connection to the Wi-Fi** | the radio does not reach the stored network and keeps trying | if it stays that way, see [Wi-Fi](#wi-fi) |
| **No Bluetooth device chosen yet** | no speaker has been chosen | open **Bluetooth** in the menu and choose **Find device** |
| **Connecting to Bluetooth...** | the radio is calling the speaker | wait for a moment |
| **Bluetooth device not reachable** | the speaker does not answer | switch the device on and bring it closer, see [Bluetooth](#bluetooth) |
| **The radio has no sound** | the sound output could not be started | switch the radio off and on again |
| **No station chosen** | nothing is selected in the list | open the list at the bottom right and choose a station |
| **Connecting...**, **Loading...** | the station is being opened | wait for a moment |
| **This station cannot be played** with **It does not send MP3** | the station uses another format, usually AAC | look for an MP3 address of the station |
| **This station cannot be played** with **Its address is not valid** | the address is wrong | correct it in the [web interface](WEB-INTERFACE.md#edit) |
| **This station cannot be played** with **It only plays through the DAC** | the address begins with `https://`, and the sound goes over Bluetooth | look for an address with `http://` or use a DAC |
| **Station not found** | the name of the server is unknown | check the address. If all stations are affected, the internet connection is missing |
| **Station cannot be reached** | the server does not answer | try later or check the address |
| **The station reports an error** | the server answers but does not deliver the stream | the address is often outdated, look for the current one |
| **The station sends nothing** | the connection is up but no data arrives | try later |
| **Connection to the station lost** | the station has ended the connection | the radio connects again by itself |
| **No secure connection possible** | the encryption with an `https://` station did not work | try later or look for an address with `http://` |
| **The station does not start** | there was not enough memory for the start | the radio tries again by itself. If it stays that way, switch it off and on again |

After an error the radio waits between half a second and 15 seconds before the next attempt. It does not try again if a station cannot be played at all, because that would change nothing.

The messages of the SD player are under [SD card](#sd-card).

## Touch and picture

**The radio reacts next to my finger.** Choose **Settings** and then **Adjust touch** in the menu. Tap the four crosses with a blunt pen and hold briefly each time. If you cannot get to this page any more because nothing is where it should be, the first installation resets the touch, too. It deletes all stored data.

**A key does not react.** The touchscreen needs pressure, and only one finger counts. Press a little more firmly or use a fingernail.

**The picture is upside down.** Choose **Settings** and then **Rotate picture** in the menu.

**The picture is mirrored, the colours are wrong, or it stays white.** Your board probably has another display controller. The radio has only been tested on the ESP32-2432S028R with the ILI9341. How to recognise it is explained on the [start page](../README.md).

## Wi-Fi

**My network is not in the list.** The ESP32 only receives Wi-Fi at 2.4 GHz. If only 5 GHz is switched on at your router, the radio does not find the network. You can also type in the name of a hidden network by hand. The list holds up to 12 networks.

**The connection fails although the password is right.** Upper and lower case count, including in the name. If your router only admits known devices, allow the MAC address of the radio there. It is shown during the setup and under **Info**. Networks that ask for a user name as well as a password, as many companies and universities use them, are not supported.

**I cannot open the page `http://192.168.4.1`.** Check whether the phone is still connected to the Wi-Fi **CYD-Radio**. Some phones leave a Wi-Fi without internet by themselves. In that case switch off mobile data for the setup. The address begins with `http://`, not with `https://`. No more than two devices can use the Wi-Fi of the radio at the same time.

**The network at my place has changed.** See [User guide](USER-GUIDE.md#moving-to-another-wi-fi).

## Bluetooth

**My speaker does not appear in the search.** It has to be in pairing mode, switching it on is not enough. If it is connected to a phone, it is often invisible to others, so disconnect it there first. The list holds up to eight devices.

**It is found but does not connect.** Delete the pairing on the device, choose **Forget** on the page **Bluetooth** of the radio and search again. A device that asks for a PIN gets `0000` from the radio.

**After switching on, the radio stays at "Connecting to Bluetooth...".** Some speakers connect to the phone they were last used with first. Disconnect it there. If it still does not work after a minute, switch the speaker off and on again.

**My phone does not appear in the list.** Phones send sound, they do not accept it. The radio needs a speaker or headphones.

**The volume keys of the speaker do not change the display.** Not every device reports its volume. The radio then makes the sound quieter itself, and both controls work independently of each other.

## DAC

**Nothing can be heard over the DAC.** Check in this order:

1. Is **DAC** selected in the menu under **Sound**?
2. Is the volume of the radio above 0, and is the right input selected on the amplifier?
3. Are all five wires where the table in the [Installation](INSTALLATION.md#connect-a-dac) says? Unplug the USB cable before you touch them.
4. If the module has a pin `SCK` or `MCK`, is it connected to `GND`?

**After switching on, the DAC is quieter than before.** That is how it should be. The radio starts with step 7 of 20 at most, because it does not know how loud the amplifier is set.

**The computer shows nothing readable any more.** While the DAC is playing, it uses the line for the messages to the computer. This is normal.

## Sound

**The sound drops out now and then over Bluetooth.** There are three common causes:

1. Weak Wi-Fi. The menu shows under **Wi-Fi** how good the reception is. If it is weak, move the radio closer to the router.
2. Weak Bluetooth. Walls and people are in the way of the signal. Move the radio closer to the speaker.
3. A station with a high data rate. At 320 kbit/s, dropouts over Bluetooth are possible, above all when there is a lot of traffic in the Wi-Fi. An address of the same station with 128 or 192 kbit/s is easier for the radio. Over the DAC, 320 kbit/s are no problem.

Wi-Fi and Bluetooth share one antenna on this board. Why that is so sensitive is described in [How it works](HOW-IT-WORKS.md#one-antenna-for-two-radio-systems).

**The station is shown as playing but nothing can be heard.** Check whether the volume is 0, on the radio and on the speaker. If the level meter stays dark, the station may be sending silence, or it uses MP3 without a stated data rate ("free format"), which the radio skips.

**Changing the station takes a moment.** The radio waits for 0.7 seconds to see whether you go on, then it connects and first collects a small reserve.

**The sound stops when I search for networks.** That is normal. During the search the antenna listens on other channels, the small reserve runs empty.

## SD card

| Message | Meaning | What to do |
|---|---|---|
| **No SD card** | the radio does not recognise a card | push the card in all the way. As long as this page is open, the radio keeps looking for it |
| **Card not readable** | the card has a format the radio does not know, usually exFAT | format it with FAT32, see [Installation](INSTALLATION.md#prepare-an-sd-card). This deletes everything on it |
| **No MP3 files** | there is no MP3 file on the card | copy MP3 files to it. Other formats are not played |
| **No music in this folder** | neither the folder nor the folders below it contain MP3 files | choose another folder |
| **This title cannot be played** | the file is damaged or is not an MP3 file despite its name | the radio goes on with the next title after two seconds |
| **Title not found** | the file is no longer in its place | choose another title from the list |
| **The SD card is gone** | the card was removed or no longer answers | put it back in |
| **End of the folder**, **End of the SD card** | everything has been played | the triangle starts again from the beginning |

**The length shown is wrong, or a jump lands beside the place.** For files with a varying data rate the radio needs the overview that most programs write at the beginning of the file. If it is missing, it can only calculate with the average.

**Titles are in the wrong order.** The radio sorts by file name, not by the title number in the tags. Put the number at the beginning of the file names. A leading zero is not necessary, `2` comes before `10`.

## Web interface

**The page does not open.** Phone and radio must be in the same Wi-Fi. A guest network is usually separated from the rest. The address may have changed, you find the current one in the menu under **Wi-Fi**. Type `http://` in front of it, because some browsers try `https://` first.

**The page is slow or shows "No connection to the radio."** The radio processes one request at a time and takes care of the sound first. Close other windows that have the page open.

**"The station list has changed in the meantime."** The list was changed at another place. The page has already loaded the new one, repeat your change.

**"The radio is too busy for a screenshot at the moment."** There is not enough free memory while something is playing. Try again after a moment or stop playback.

## Common questions

**Can I use the speaker connector on the board?** No. The amplifier on the board is not used by this firmware. The sound goes over Bluetooth or to a DAC.

**Does it run on a CYD with a different display or a different size?** That has not been tested, and there is no support for it. What is known about it is on the [start page](../README.md).

**Does it run on a battery?** That has not been tested. The board needs 5 volts, usually over its USB socket.

**Why does it not play by itself after switching on?** That is intended. The last station is selected, one tap on the triangle is enough.

**Does the radio need an account or an app?** No. It connects directly to the station you have chosen. The web interface comes from the radio itself.

**How do I reset everything?** Repeat the [first installation](INSTALLATION.md#first-installation) with `esptool` and `--erase-all`. This deletes Wi-Fi, pairing, station list and settings. The web flasher is not suitable for this, it keeps the stored data on a board with CYD-Radio.

**How do I get the original station list back?** Only by resetting everything. Before you make larger changes, export the list in the [web interface](WEB-INTERFACE.md#export-and-import).

## Still stuck

Have a look at the [Limits](../README.md#limits-of-this-version) and the open issues in the [project on GitHub](https://github.com/DIYLAB-DE/CYD-Radio/issues). For a new report the version helps (menu, **Info**), the address of the station, the model of the speaker and what is shown on the display. The log of the serial port says more, see [Development](DEVELOPMENT.md#serial-console). It is in German and contains the name of your Wi-Fi and addresses of devices, so remove those before you publish it.

[Back to top](#troubleshooting) | [Documentation](../README.md#documentation) | [Installation](INSTALLATION.md) | [User guide](USER-GUIDE.md)
