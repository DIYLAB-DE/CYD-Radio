# Web interface

**Language / Sprache: English | [Deutsch](WEB-INTERFACE.de.md)**

[CYD-Radio](../README.md) > [Documentation](../README.md#documentation) > Web interface

[Opening](#opening) | [Playing](#playing) | [Station list](#station-list) | [Export and import](#export-and-import) | [Sound](#sound) | [Display and screenshot](#display-and-screenshot) | [Wi-Fi](#wi-fi) | [Time zone, info and restart](#time-zone-info-and-restart) | [Security](#security)

## Opening

Phone or computer must be in the same Wi-Fi as the radio. The address is shown on the radio in the menu under **Wi-Fi**, for example `http://192.168.1.23`. Enter it in the browser with `http://` in front. In many home networks the name `http://cyd-radio` works as well.

![Web interface on the computer with the current station, favourites and all stations](images/web-radio-en.png)

The page has four sections: **Radio**, **Sound**, **Display** and **System**. The keys for them are at the top. At the top right you see the state of Bluetooth and Wi-Fi. The page has been tested in Chrome, on a real phone so far only sorting has been tried.

<img src="images/web-phone-en.png" alt="Web interface on the phone" width="320">

What you change here also changes on the display of the radio and the other way round. The page asks the radio every five seconds, so a change on the device may appear a moment later.

## Playing

The current station is always at the top. The arrows go to the previous and the next station, the key between them stops and starts playback. The volume has 20 steps, tap a segment or use minus and plus. The star makes the station a favourite.

Below it are the **favourites** as keys with their short names, then **all stations**. A tap starts a station.

If the SD card is selected on the radio, the page shows its title and album, and a fourth key switches shuffle on and off. You choose folders and titles on the display of the radio. A tap on a station leads back to the radio.

![Web interface while the SD card is playing](images/web-card-en.png)

## Station list

The list has 70 fixed slots. When the radio is new, all of them are taken. The search field finds stations by their name.

### Edit

**Edit** adds a star and a pencil to each row. The star changes the favourites at once. The pencil opens the station.

![Station list while editing, with star and pencil in each row](images/web-edit-en.png)

- The **name** is shown on the display and in the lists.
- The **address** begins with `http://` or `https://`. The address of an MP3 stream or of a playlist (`.m3u`, `.pls`) is possible.
- The **short name** appears on the key among the favourites. It may stay empty.
- **Clear slot** removes the station. Empty slots are skipped when you change the station.

Letters with an accent and characters of other scripts take up more space than plain ones, so the limits of the fields are reached earlier with them.

**Which address?** The radio plays MP3. Many stations that send AAC also offer an MP3 stream, its address is usually given on their website. If you use Bluetooth, choose an address with `http://` and preferably 128 or 192 kbit/s. Addresses with `https://` only play through the [DAC](INSTALLATION.md#connect-a-dac).

If you change the address of the station that is playing, the radio starts it anew at once.

### Sort

**Sort** opens the list for moving stations. Drag a station by its handle to the new place. Or tap a station and then its new slot. **Save** stores the new order, **Cancel** discards it. The current station keeps playing.

![Sorting the station list](images/web-sort-en.png)

If the list has been changed elsewhere in the meantime, for example on a second phone, the page says so. This prevents one change from overwriting the other.

## Export and import

**Export** saves the station list as a file on your phone or computer. This is your backup copy, for example before a new first installation.

**Import** loads such a file. The page checks it first and shows how many stations and favourites it contains and which slots change. Only **Use it** replaces the present list. If something is wrong with the file, the page names the reason, and the list stays as it is.

- The file has a common format for 70 stations that other radios can use as well. The exchange with another device has not been tested yet.
- Stations that this radio cannot play are kept in the list and in the export unchanged.
- With more than ten favourites the page gives a hint when exporting, because other radios may refuse such a list.

## Sound

![Section for the sound with the choice of the output and the Bluetooth device](images/web-sound-en.png)

- **Sound output** changes between Bluetooth and DAC.
- **Find device** searches for speakers and headphones for up to a minute. Put the device into pairing mode beforehand and tap it in the list.
- **Forget** removes the device.

## Display and screenshot

![Section for the display with screenshot, brightness, rotation and language](images/web-display-en.png)

The page shows a real picture of the display, read back from the display itself. **Take again** makes a new one, **Save as PNG** stores it. This takes about two seconds and does not interrupt the sound. If the radio is too busy, it says so, try again a little later.

Next to it you set the brightness, turn the picture by 180 degrees and change the language. It is the same language as on the display.

<img src="images/web-phone-display-en.png" alt="The same section on a phone" width="320">

## Wi-Fi

![Section for the system with Wi-Fi, time zone and info](images/web-system-en.png)

Under **System**, **Other Wi-Fi** opens the form for another network. Tap **Search for networks** or type the name, enter the password and tap **Connect**.

![Form for another Wi-Fi with the networks found](images/web-wifi-en.png)

- The search interrupts the sound for about three seconds, because the antenna listens on other channels during that time.
- If the new network does not work, the radio returns to the previous one. This return has not been tested on the board yet. In case of doubt, set up the Wi-Fi [on the display](USER-GUIDE.md#moving-to-another-wi-fi).
- In the new network the radio usually has a different address. You find it on its display under **Wi-Fi**.

## Time zone, info and restart

The **time zone** is the same setting as on the display. **Info** shows the version, the address, the MAC address and the number of MP3 files on the card. **Restart radio** switches the radio off and on again, all settings are kept.

## Security

- **There is no password.** Everyone in your Wi-Fi can operate the radio. In a shared Wi-Fi, a guest network can separate it from others.
- **Do not make the radio accessible from the internet.** Do not set up port forwarding to it.
- **Foreign web pages cannot control the radio.** It only accepts changes from its own page. Why that is necessary is explained in [How it works](HOW-IT-WORKS.md#who-may-change-something).
- **The transmission is not encrypted.** If you enter a new Wi-Fi here, the password travels through your present network. The radio never shows it again and does not write it to its log.

[Back to top](#web-interface) | [Documentation](../README.md#documentation) | [User guide](USER-GUIDE.md) | [Troubleshooting](TROUBLESHOOTING.md)
