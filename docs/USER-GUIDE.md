# User guide

**Language / Sprache: English | [Deutsch](USER-GUIDE.de.md)**

[CYD-Radio](../README.md) > [Documentation](../README.md#documentation) > User guide

[Touch](#touch) | [Main view](#main-view) | [Station list](#station-list) | [Volume](#volume) | [SD player](#sd-player) | [Menu](#menu) | [Sound output](#sound-output) | [Changing the speaker](#changing-the-speaker) | [Moving to another Wi-Fi](#moving-to-another-wi-fi) | [Switching on and off](#switching-on-and-off)

## Touch

The touchscreen reacts to pressure. Tap a key firmly and let go, it takes effect when you let go. If you slide off the key before that, nothing happens. Swiping and gestures with two fingers do not exist on this radio. You can also use a fingernail or a blunt pen.

If the radio reacts next to your finger, choose **Adjust touch** under [Settings](#settings).

## Main view

<img src="images/display-main-en.png" alt="Main view while a station is playing" width="480">

| Area | What it shows |
|---|---|
| yellow bar at the top | name of the station, on the right the star for the favourites |
| two lines below it | performer and title, if the station sends them |
| left | level meter, below it the bitrate |
| right | time and date |
| narrow bar | volume from 0 to 20, next to it the icons for the sound output and the Wi-Fi |

The keys at the bottom, from left to right:

| Key | Effect |
|---|---|
| arrow to the left with a bar | previous station |
| square or triangle | stop or play |
| arrow to the right with a bar | next station |
| minus, plus | volume down or up by one step |
| list | open the station list |

You can go through several stations quickly one after the other. The radio only starts the one you stop at for a moment.

**The star** at the top right makes the current station a favourite or removes the mark. A filled star means favourite.

**The level meter** shows how loud the station is at the moment, the upper row for left, the lower one for right. It follows the sound of the station and not the volume you have set.

**Messages** appear in place of performer and title. If something does not work, the first line turns yellow and the second one says what you can do. What each message means is described under [Troubleshooting](TROUBLESHOOTING.md#messages-on-the-display).

<img src="images/display-error-en.png" alt="Main view with a message: the station cannot be reached, the radio will try again shortly" width="480">

## Station list

<img src="images/display-stations-en.png" alt="Station list, the current station is highlighted in yellow" width="480">

The list opens at the current station. A tap on a row starts that station and leads back to the main view. The large arrows on the right turn the pages.

| Icon at the top | Effect |
|---|---|
| star | shows only the favourites, another tap shows all stations again |
| sliders | opens the [menu](#menu) |
| cross | back to the main view |

The filter only changes this list. The keys for the previous and the next station always go through all stations.

There is space for 70 stations. When the radio is new, all of them are taken and none is a favourite. You change names and addresses in the [web interface](WEB-INTERFACE.md#station-list), where you can also sort the list.

<img src="images/display-favourites-en.png" alt="Station list showing only the favourites" width="480">

## Volume

The volume has 20 steps, 0 is silent. The radio remembers it separately for Bluetooth and for the DAC.

Over Bluetooth the radio sets the volume of the speaker or the headphones itself if the device allows it. If you change it on the device, the display follows. With other devices the radio makes the sound quieter itself, and the control on the device works independently of it.

After switching on, the DAC starts with step 7 at most, even if it was louder before. That way nothing is loud by surprise.

## SD player

Choose **SD card** in the menu. The player shows what is on the card. It also works without Wi-Fi.

### Choosing music

<img src="images/display-folders-en.png" alt="Folders of the SD card, each with a play key" width="480">

- **Play a whole folder:** tap the triangle to the right of its name, or press the row for a moment longer. The radio plays all titles in it, including those in the folders below it, and then stops.
- **Open a folder:** tap its name.
- **Play a title:** tap it. After that, the radio continues with the next titles, also in the following folders, until the end of the card.
- **One level up:** the bent arrow at the top.

<img src="images/display-titles-en.png" alt="Titles of a folder, the current one is highlighted in yellow" width="480">

Folders and titles are sorted by name. If the files have tags, the player shows performer, title and album from them.

### While it is playing

<img src="images/display-player-en.png" alt="SD player with progress bar, position in the folder and clock" width="480">

The yellow bar at the top shows the album or the folder and which title is playing. The wide bar in the middle is the progress, with the time played on the left and the length on the right.

**Jump within a title:** tap the progress bar at the place you want. You can tap several times in a row, the last tap counts. This also works while the title is paused.

| Key | Effect |
|---|---|
| arrow to the left with a bar | previous title, at the first title of a folder played as a whole it starts from the beginning |
| two bars or triangle | pause or continue at the same place |
| arrow to the right with a bar | next title |
| crossed arrows | shuffle on or off |
| minus, plus | volume |
| folder | open the list of the card |

At the end of a folder the display says so. The triangle then plays it again from the beginning.

<img src="images/display-player-folder-end-en.png" alt="Message at the end of a folder" width="480">

### Shuffle

<img src="images/display-player-shuffle-en.png" alt="SD player with shuffle switched on" width="480">

With shuffle on, the key lights up yellow, and the radio plays **all titles of the card** in a random order, each of them once. The title that is playing at the moment continues. The key for the previous title leads back through the titles you have heard.

If you tap a title in the list, it plays at once, and the random order continues after it. If you start a whole folder, the radio switches shuffle off. The setting is kept when the radio is switched off.

Titles that are more than ten folders deep are left out.

### Back to the radio

While the card is selected, the menu shows the tile **Radio** in place of **SD card**. It leads back to the stations. You can also choose a station in the web interface.

## Menu

You reach the menu from the station list or from the list of the SD card, with the sliders icon at the top.

<img src="images/display-menu-en.png" alt="Menu with six tiles" width="480">

| Tile | Effect |
|---|---|
| **Sound** | Bluetooth or DAC, see [Sound output](#sound-output) |
| **Bluetooth** | shows the device, searches for a new one or forgets it |
| **Wi-Fi** | shows the reception and the address of the web interface, sets up a new Wi-Fi |
| **Settings** | language, time zone, brightness, picture and touch |
| **SD card** or **Radio** | changes between your own music and the stations |
| **Info** | version, connections, number of MP3 files and MAC address |

The cross at the top right leads back one page.

### Settings

<img src="images/display-settings-en.png" alt="Settings with language, time zone, brightness, rotate picture and adjust touch" width="480">

| Tile | Effect |
|---|---|
| **Language** | English or German, on the display and in the web interface |
| **Time zone** | 24 zones with example cities, summer time is taken into account |
| **Brightness** | from 10 to 100 % |
| **Rotate picture** | turns the picture by 180 degrees, for example if the USB cable is to leave on the other side |
| **Adjust touch** | shows the four crosses again. Without a tap this ends by itself after 30 seconds |

<img src="images/display-time-zone-en.png" alt="Choice of the time zone with example cities" width="480">

The time comes from the internet. If there is no Wi-Fi after switching on, the clock stays empty.

<img src="images/display-brightness-en.png" alt="Brightness with a bar and the keys minus and plus" width="480">

## Sound output

<img src="images/display-sound-en.png" alt="Choice between Bluetooth and DAC" width="480">

The sound goes either to the Bluetooth device or to the DAC, never to both. You can change while music is playing. Without a DAC module, choose **Bluetooth**. How to connect a module is described under [Installation](INSTALLATION.md#connect-a-dac).

Some stations have an address with `https://`. They only play through the DAC.

## Changing the speaker

The radio remembers one device. To use another one:

1. Put the new device into pairing mode.
2. Choose **Bluetooth** and **Find device** in the menu.
3. Tap the device in the list.

<img src="images/display-bluetooth-en.png" alt="Page for the Bluetooth device" width="480">

From then on the radio connects to the new device by itself. **Forget** removes the present one without choosing another.

If the device is switched off, the radio waits for it and says so. As soon as the device is on, the two find each other. It must not be connected to a phone at that moment.

The keys on the speaker or on the headphones for play, pause, next and previous control the radio, provided the device sends them.

## Moving to another Wi-Fi

You need a phone for this.

- **The old Wi-Fi is still there:** in the web interface, open **System** and choose **Other Wi-Fi**. If the new one does not work, the radio returns to the previous one. See [Web interface](WEB-INTERFACE.md#wi-fi).
- **The old Wi-Fi is gone:** choose **Wi-Fi** and **Set up Wi-Fi again** in the menu. The steps are the same as for the [first setup](INSTALLATION.md#set-up-the-wi-fi).

<img src="images/display-wifi-en.png" alt="Page for the Wi-Fi with reception, address and the key for a new setup" width="480">

## Switching on and off

The radio has no switch, you simply unplug it. Station and volume are stored about three seconds after the last change.

After switching on, the radio connects to the Wi-Fi and the speaker and then waits. **It does not start to play by itself**, the last station is selected and a tap on the triangle starts it. This is also the case if the SD card was playing before.

If the Wi-Fi fails during playback, the radio says so after 15 seconds, keeps trying and plays on by itself when the network is back.

[Back to top](#user-guide) | [Documentation](../README.md#documentation) | [Web interface](WEB-INTERFACE.md) | [Troubleshooting](TROUBLESHOOTING.md)
