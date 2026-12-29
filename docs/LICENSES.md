# Licences and origin

**Language / Sprache: English | [Deutsch](LICENSES.de.md)**

[CYD-Radio](../README.md) > [Documentation](../README.md#documentation) > Licences and origin

[Source code and libraries](#source-code-and-libraries) | [Parts of ESP-IDF](#parts-of-esp-idf) | [Web flasher](#web-flasher) | [Fonts and icons](#fonts-and-icons) | [Note on the MP3 decoder](#note-on-the-mp3-decoder) | [Note on the binary libraries](#note-on-the-binary-libraries)

The source code of CYD-Radio is licensed under the **GNU GPL version 3**, see the [full text of the licence](../LICENSE). Third-party parts that are included or loaded when building keep their copyright notices and their own licences. This overview says what is in the finished firmware, where it comes from and which enclosed text applies to it. The list of parts was read from the link map of the build.

## Source code and libraries

| Part | Origin and licence | Enclosed text |
|---|---|---|
| CYD-Radio | DIYLAB-DE, GPL-3.0 with additional permissions for the Helix MP3 decoder and the binary libraries from ESP-IDF | [GPLv3](../LICENSE), [additional permissions](../ADDITIONAL-PERMISSION.md) |
| Helix MP3 decoder | RealNetworks, RPSL or RCSL. It is loaded as the component [chmorgan/esp-libhelix-mp3](https://components.espressif.com/components/chmorgan/esp-libhelix-mp3) 1.0.3 when building and is not in the repository | [Helix notice](licenses/Helix-LICENSE.txt), [RPSL](licenses/Helix-RPSL.txt), [RCSL](licenses/Helix-RCSL.txt) |
| Component esp-libhelix-mp3 | Chris Morgan, Apache-2.0 for the integration into ESP-IDF | [Apache-2.0](licenses/Apache-2.0.txt) |
| ESP-IDF 5.5 | Espressif and contributors, mostly Apache-2.0. The third-party parts it brings along are in the next table | [Apache-2.0](licenses/Apache-2.0.txt), [ESP-IDF](https://github.com/espressif/esp-idf) |
| Set-up values of the ILI9341 for voltages, frame rate and gamma | common values that are the same in many open drivers, among them [Adafruit_ILI9341](https://github.com/adafruit/Adafruit_ILI9341). Only the values are in `radio/main/lcd.c`, no program text by others | none |

## Parts of ESP-IDF

ESP-IDF is loaded for building and is not in the repository either. These parts of it end up in the firmware under a licence of their own:

| Part | What it does in the radio | Origin and licence | Enclosed text |
|---|---|---|---|
| Radio libraries | Wi-Fi, Bluetooth and radio hardware | Espressif, Apache-2.0, only available as binary files | [Apache-2.0](licenses/Apache-2.0.txt) |
| Bluedroid | Bluetooth, including the compression for the transmission | The Android Open Source Project, Broadcom and others, Apache-2.0 | [Apache-2.0](licenses/Apache-2.0.txt) |
| Xtensa HAL and start-up code | access to the processor | Copyright 2003, 2006, 2010 Tensilica Inc., Copyright 1999-2015 Cadence Design Systems, Inc., MIT. The library `libxt_hal.a` is only available as a binary file | [MIT](licenses/Xtensa-HAL-LICENSE.txt) |
| FreeRTOS | runs several jobs side by side | Copyright 2021 Amazon.com, Inc. or its affiliates, port for the processor Copyright 2015-2019 Cadence Design Systems, Inc., MIT | [MIT](licenses/FreeRTOS-LICENSE.txt) |
| lwIP | network protocols | Copyright 2001-2004 Swedish Institute of Computer Science and others, BSD | [BSD](licenses/lwIP-LICENSE.txt) |
| wpa_supplicant | signing in to the Wi-Fi | Copyright 2002-2019 Jouni Malinen and contributors, BSD | [BSD](licenses/wpa_supplicant-LICENSE.txt) |
| Mbed TLS | encryption for https | The Mbed TLS Contributors, Apache-2.0 or GPL-2.0-or-later, used here under Apache-2.0 | [Apache-2.0](licenses/Apache-2.0.txt) |
| List of certificate authorities | checks the identity of https stations | Mozilla, MPL-2.0. The list is the file `cacrt_all.pem` in [ESP-IDF](https://github.com/espressif/esp-idf/tree/release/v5.5/components/mbedtls/esp_crt_bundle) | [MPL-2.0](licenses/MPL-2.0.txt) |
| FatFs | reads the SD card | Copyright 2022 ChaN, BSD-style | [FatFs](licenses/FatFs-LICENSE.txt) |
| Driver for SD cards | talks to the SD card | Copyright 2006 Uwe Stuehler, Espressif, ISC-style | [ISC](licenses/SD-MMC-LICENSE.txt) |
| http_parser | reads the requests to the web interface | Joyent, Inc. and other Node contributors, MIT | [MIT](licenses/http_parser-LICENSE.txt) |
| TLSF | manages the memory | Copyright 2006-2016 Matthew Conte, BSD-3-Clause | [BSD-3-Clause](licenses/TLSF-LICENSE.txt) |
| fastpbkdf2 | derives the key for the Wi-Fi | Joseph Birr-Pixton, CC0-1.0 (public domain) | [CC0-1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| UBSan runtime | reports undefined behaviour, only traces of it are in the firmware | Copyright 2016 Linaro Limited, Jiří Zárevúcky, BSD-2-Clause | [BSD-2-Clause](licenses/UBSan-LICENSE.txt) |
| Newlib | C standard library | Red Hat, Inc. and others, several licences of the BSD kind | [Newlib](licenses/Newlib-LICENSE.txt) |
| libgcc and libstdc++ | helper functions of the compiler | Free Software Foundation, GPL-3.0 with the GCC Runtime Library Exception, which allows their use in any program | [exception](licenses/GCC-exception-3.1.txt), [GPL-3.0](../LICENSE) |

## Web flasher

These parts are only in the [web page that installs the firmware](DEVELOPMENT.md#web-flasher), not in the firmware:

| Part | Origin and licence | Enclosed text |
|---|---|---|
| esptool-js 0.7.1 | Copyright 2019 Espressif Systems (Shanghai) CO LTD, [espressif/esptool-js](https://github.com/espressif/esptool-js), Apache-2.0. Transfers the firmware to the board and is included unchanged in `webflasher/esptool-js/` | [Apache-2.0](../webflasher/esptool-js/LICENSE), [origin and checksums](../webflasher/esptool-js/README.md) |
| pako 2.1.0 | Copyright 2014-2017 Vitaly Puzrin and Andrei Tuputcyn, Copyright 1995-2013 Jean-loup Gailly and Mark Adler, [nodeca/pako](https://github.com/nodeca/pako), MIT and Zlib. Compresses the firmware for the transfer and is contained in esptool-js | [MIT](../webflasher/esptool-js/pako-LICENSE), [Zlib](../webflasher/esptool-js/pako-zlib-LICENSE) |

## Fonts and icons

| Part | Origin and licence | Enclosed text |
|---|---|---|
| Adwaita Sans | Copyright 2016 The Inter Project Authors, 2015-2025 Renzhi Li, 2025 Jamie Gravendeel, 2025 Florian Müllner, [GNOME/adwaita-fonts](https://gitlab.gnome.org/GNOME/adwaita-fonts), SIL OFL 1.1. Included as bitmaps in `radio/main/fonts.c`, created with `radio/tools/mkfont.py` | [OFL 1.1](licenses/OFL-1.1.txt) |
| Noto Sans | Copyright 2022 The Noto Project Authors, [notofonts/latin-greek-cyrillic](https://github.com/notofonts/latin-greek-cyrillic), SIL OFL 1.1. Only embedded in the PDF of the guide, not in the firmware | [OFL 1.1](licenses/OFL-1.1.txt) |
| Icons on the display and in the web interface | own drawings, DIYLAB-DE, GPL-3.0 | [GPLv3](../LICENSE) |

The web interface brings no font along, it uses the ones of your phone or computer.

## Note on the MP3 decoder

The Free Software Foundation lists the RPSL as a free licence that is not compatible with the GPL. CYD-Radio therefore supplements the GPL-3.0 with an [additional permission](../ADDITIONAL-PERMISSION.md) under section 7. It allows passing on CYD-Radio combined with the Helix MP3 decoder, for example as finished firmware, also with a modified version of the decoder.

The decoder remains a separate part under its own licence, whose conditions still have to be met. Its source code is in the component that is loaded when building, the version is in `radio/dependencies.lock`.

## Note on the binary libraries

The firmware contains libraries that ESP-IDF supplies only as binary files, without source code. These are Espressif's radio libraries for Wi-Fi, Bluetooth and the radio hardware, licensed under the Apache-2.0, and the processor library Xtensa HAL by Tensilica and Cadence, licensed under the MIT License. A second [additional permission](../ADDITIONAL-PERMISSION.md) therefore allows passing on CYD-Radio combined with these libraries, without their source code having to be included. The file lists the libraries by name.

The two permissions cover no other libraries. The English wording in that file is authoritative.

[Back to top](#licences-and-origin) | [Documentation](../README.md#documentation) | [Development](DEVELOPMENT.md)
