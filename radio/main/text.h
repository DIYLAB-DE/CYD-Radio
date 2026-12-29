// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef TEXT_H
#define TEXT_H

// All texts the user sees on the display, in German and English

/**
 * @brief Languages, at the same time the column in the text table
 */
typedef enum
{
    LANG_DE,   ///< German
    LANG_EN,   ///< English
    LANG_COUNT ///< number of languages
} text_lang_t;

/**
 * @brief Keys of the texts, the English text is given as a description
 */
typedef enum
{
    // State of the playback, first line and the line below it
    TEXT_STOPPED,            ///< "Stopped"
    TEXT_CONNECTING,         ///< "Connecting..."
    TEXT_LOADING,            ///< "Loading..."
    TEXT_PLAYING,            ///< "Playing"
    TEXT_NO_WIFI,            ///< "Wi-Fi is not set up yet"
    TEXT_NO_WIFI_HINT,       ///< "Please tap Wi-Fi in the menu"
    TEXT_WIFI_CONNECTING,    ///< "Connecting to Wi-Fi..."
    TEXT_WIFI_LOST,          ///< "No connection to the Wi-Fi"
    TEXT_WIFI_LOST_HINT,     ///< "The radio keeps trying"
    TEXT_BT_STARTING,        ///< "Starting Bluetooth"
    TEXT_BT_NONE,            ///< "No Bluetooth device chosen yet"
    TEXT_BT_NONE_HINT,       ///< "Please tap Bluetooth in the menu"
    TEXT_BT_CONNECTING,      ///< "Connecting to Bluetooth..."
    TEXT_BT_LOST,            ///< "Bluetooth device not reachable"
    TEXT_BT_LOST_HINT,       ///< "Please switch on: %s"
    TEXT_OUTPUT_FAILED,      ///< "The radio has no sound"
    TEXT_OUTPUT_FAILED_HINT, ///< "Please switch it off and on again"
    TEXT_NO_STATION,         ///< "No station chosen"
    TEXT_NO_STATION_HINT,    ///< "Please open the list at the bottom right"
    TEXT_UNPLAYABLE,         ///< "This station cannot be played"
    TEXT_RETRY,              ///< "The radio will try again shortly"

    // Reasons why a station does not play
    TEXT_ERR_NOT_MP3,     ///< "It does not send MP3"
    TEXT_ERR_ADDRESS,     ///< "Its address is not valid"
    TEXT_ERR_DAC_ONLY,    ///< "It only plays through the DAC"
    TEXT_ERR_STATION,     ///< "The station reports an error"
    TEXT_ERR_LOST,        ///< "Connection to the station lost"
    TEXT_ERR_NOT_FOUND,   ///< "Station not found"
    TEXT_ERR_UNREACHABLE, ///< "Station cannot be reached"
    TEXT_ERR_SECURE,      ///< "No secure connection possible"
    TEXT_ERR_SILENT,      ///< "The station sends nothing"
    TEXT_ERR_MEMORY,      ///< "The station does not start"

    // Main view
    TEXT_RATE,         ///< "MP3 %d kbit/s"
    TEXT_TIME_WAITING, ///< "Getting the time..."
    TEXT_TIME_NO_WIFI, ///< "Time comes via Wi-Fi"
    TEXT_DATE,         ///< "%s, %d %s"

    // Days of the week, in the order of struct tm
    TEXT_SUNDAY,    ///< "Sun"
    TEXT_MONDAY,    ///< "Mon"
    TEXT_TUESDAY,   ///< "Tue"
    TEXT_WEDNESDAY, ///< "Wed"
    TEXT_THURSDAY,  ///< "Thu"
    TEXT_FRIDAY,    ///< "Fri"
    TEXT_SATURDAY,  ///< "Sat"

    // Months, in the order of struct tm
    TEXT_JANUARY,   ///< "January"
    TEXT_FEBRUARY,  ///< "February"
    TEXT_MARCH,     ///< "March"
    TEXT_APRIL,     ///< "April"
    TEXT_MAY,       ///< "May"
    TEXT_JUNE,      ///< "June"
    TEXT_JULY,      ///< "July"
    TEXT_AUGUST,    ///< "August"
    TEXT_SEPTEMBER, ///< "September"
    TEXT_OCTOBER,   ///< "October"
    TEXT_NOVEMBER,  ///< "November"
    TEXT_DECEMBER,  ///< "December"

    // Station list
    TEXT_STATIONS,           ///< "Stations"
    TEXT_FAVOURITES,         ///< "Favourites"
    TEXT_POSITION,           ///< "%d of %d"
    TEXT_NO_FAVOURITES,      ///< "No favourites yet"
    TEXT_NO_FAVOURITES_HINT, ///< "While listening, tap the star at the top right and the station appears here."
    TEXT_NO_STATIONS,        ///< "No stations yet"
    TEXT_NO_STATIONS_HINT,   ///< "The station list is empty."

    // SD card
    TEXT_CARD,               ///< "SD card"
    TEXT_CARD_NOTE,          ///< "Your own music"
    TEXT_RADIO,              ///< "Radio"
    TEXT_RADIO_NOTE,         ///< "To the stations"
    TEXT_CARD_ENTRY,         ///< "%d entry"
    TEXT_CARD_ENTRIES,       ///< "%d entries"
    TEXT_CARD_READING,       ///< "Reading the card..."
    TEXT_CARD_NONE,          ///< "No SD card"
    TEXT_CARD_NONE_HINT,     ///< "Please insert a card with MP3 files."
    TEXT_CARD_BAD,           ///< "Card not readable"
    TEXT_CARD_BAD_HINT,      ///< "Please tap SD card in the menu"
    TEXT_CARD_FORMAT_HINT,   ///< "The card must be formatted with FAT32. Cards larger than 32 GB usually are not when new."
    TEXT_CARD_EMPTY,         ///< "No MP3 files"
    TEXT_CARD_EMPTY_HINT,    ///< "There is no music on this card that the radio can play."
    TEXT_CARD_FOLDER_HINT,   ///< "There is no music in this folder. The arrow at the top leads back."
    TEXT_CARD_SKIPS,         ///< "This title cannot be played"
    TEXT_CARD_SKIPS_HINT,    ///< "Going on with the next title..."
    TEXT_CARD_END,           ///< "End of the SD card"
    TEXT_CARD_END_HINT,      ///< "All titles have been played"
    TEXT_CARD_PAUSED,        ///< "Paused"
    TEXT_CARD_PLACE,         ///< "Title %d of %d"
    TEXT_CARD_TITLE,         ///< "%d title"
    TEXT_CARD_TITLES,        ///< "%d titles"
    TEXT_CARD_FOLDER_END,    ///< "End of the folder"
    TEXT_CARD_NO_MUSIC,      ///< "No music in this folder"
    TEXT_CARD_GONE,          ///< "The SD card is gone"
    TEXT_CARD_GONE_HINT,     ///< "Please put the card back in"
    TEXT_CARD_NO_TITLE,      ///< "Title not found"
    TEXT_CARD_NO_TITLE_HINT, ///< "Please choose another one from the list"
    TEXT_CARD_MEMORY,        ///< "The SD card does not start"

    // Menu
    TEXT_MENU,          ///< "Menu"
    TEXT_OUTPUT,        ///< "Sound"
    TEXT_BLUETOOTH,     ///< "Bluetooth"
    TEXT_WIFI,          ///< "Wi-Fi"
    TEXT_SETTINGS,      ///< "Settings"
    TEXT_SETTINGS_NOTE, ///< "Language, clock"
    TEXT_INFO,          ///< "Info"
    TEXT_INFO_NOTE,     ///< "Version %s"

    // Sound
    TEXT_OUTPUT_BT_NOTE,  ///< "Wireless speaker or headphones"
    TEXT_DAC,             ///< "DAC"
    TEXT_OUTPUT_DAC_NOTE, ///< "Add-on module for stereo or active speakers"
    TEXT_OUTPUT_HINT,     ///< "Without the add-on module, please choose Bluetooth."

    // Bluetooth
    TEXT_BT_CONNECTED,        ///< "Connected"
    TEXT_BT_CONNECTED_HINT,   ///< "After switching on, the radio connects to this device by itself."
    TEXT_BT_WAITING,          ///< "Connecting..."
    TEXT_BT_UNREACHABLE,      ///< "Not reachable"
    TEXT_BT_UNREACHABLE_HINT, ///< "Please switch the device on. It must not be connected to a phone."
    TEXT_BT_NO_DEVICE,        ///< "No device chosen"
    TEXT_BT_NO_DEVICE_NOTE,   ///< "Find a speaker or headphones"
    TEXT_BT_NO_DEVICE_HINT,   ///< "First switch the device on and put it into pairing mode. Its manual says how."
    TEXT_BT_OFF,              ///< "Bluetooth is off"
    TEXT_BT_OFF_NOTE,         ///< "The sound goes to the DAC"
    TEXT_BT_OFF_HINT,         ///< "After switching it on, the sound goes to the Bluetooth device and no longer to the DAC."
    TEXT_BT_SWITCH_ON,        ///< "Switch Bluetooth on"
    TEXT_BT_FIND,             ///< "Find device"
    TEXT_BT_FORGET,           ///< "Forget"
    TEXT_BT_KEEP,             ///< "Keep"
    TEXT_BT_FORGET_TITLE,     ///< "Forget device?"
    TEXT_BT_FORGET_NOTE,      ///< "It will no longer connect"
    TEXT_BT_FORGET_HINT,      ///< "To use it again, the device must be found and paired once more."

    // Search for Bluetooth devices
    TEXT_DEVICES,           ///< "Devices"
    TEXT_DEVICES_SEARCHING, ///< "Searching..."
    TEXT_DEVICES_FOUND,     ///< "%d found"
    TEXT_DEVICES_WAIT,      ///< "Nothing found yet"
    TEXT_DEVICES_WAIT_HINT, ///< "Put your speaker or headphones into pairing mode now. The search takes up to a minute."
    TEXT_DEVICES_NONE,      ///< "No device found"
    TEXT_DEVICES_NONE_HINT, ///< "Put the device into pairing mode and tap the magnifying glass above."

    // Wi-Fi
    TEXT_WIFI_CONNECTED,   ///< "Connected"
    TEXT_WIFI_STRONG,      ///< "Very good reception"
    TEXT_WIFI_GOOD,        ///< "Good reception"
    TEXT_WIFI_WEAK,        ///< "Weak reception"
    TEXT_WIFI_ADDRESS,     ///< "In the browser: %s"
    TEXT_WIFI_CHANGE_HINT, ///< "To change it, enter the new Wi-Fi on your phone. The radio does not play during that time."
    TEXT_WIFI_AGAIN,       ///< "Set up Wi-Fi again"
    TEXT_WIFI_OFF,         ///< "Not connected"
    TEXT_WIFI_OFF_NEW,     ///< "The Wi-Fi is not set up yet"
    TEXT_WIFI_OFF_TRYING,  ///< "The radio keeps trying"
    TEXT_WIFI_OFF_HINT,    ///< "You need a phone to set it up."
    TEXT_WIFI_SETUP,       ///< "Set up Wi-Fi"

    // Setup of the Wi-Fi
    TEXT_SETUP_JOIN,    ///< "Choose this Wi-Fi on your phone"
    TEXT_SETUP_OPEN,    ///< "Then open this in its browser"
    TEXT_SETUP_ENTER,   ///< "Enter your own Wi-Fi there"
    TEXT_SETUP_WAITING, ///< "Waiting for your phone..."
    TEXT_SETUP_TRYING,  ///< "Connecting to the Wi-Fi..."
    TEXT_SETUP_OK,      ///< "Connected. The radio is ready"
    TEXT_SETUP_FAILED,  ///< "That did not work, please try again"
    TEXT_SETUP_MAC,     ///< "MAC address %s"

    // Settings
    TEXT_LANGUAGE,       ///< "Language"
    TEXT_LANGUAGE_NAME,  ///< "English"
    TEXT_LANGUAGE_TITLE, ///< "Sprache / Language"
    TEXT_ZONE,           ///< "Time zone"
    TEXT_BRIGHTNESS,     ///< "Brightness"
    TEXT_PERCENT,        ///< "%d %%"
    TEXT_ROTATE,         ///< "Rotate picture"
    TEXT_ROTATE_NOTE,    ///< "Upside down"
    TEXT_TOUCH,          ///< "Adjust touch"
    TEXT_TOUCH_NOTE,     ///< "If the radio reacts next to your finger"

    // Info
    TEXT_INFO_VERSION,       ///< "Version"
    TEXT_INFO_CARD,          ///< "SD card"
    TEXT_INFO_CARD_NONE,     ///< "None at power-on"
    TEXT_INFO_CARD_BAD,      ///< "Not readable"
    TEXT_INFO_CARD_FILES,    ///< "%d MP3 files"
    TEXT_INFO_CARD_CHECKING, ///< "Being checked..."
    TEXT_INFO_MAC,           ///< "MAC address"

    // Calibration of the touch
    TEXT_CALIB_COUNT, ///< "Cross %d of %d"
    TEXT_CALIB_FIRST, ///< "Tap exactly on the centre of the cross with a pen and hold briefly."
    TEXT_CALIB_NEXT,  ///< "Now tap the centre of this cross and hold briefly."
    TEXT_CALIB_SHORT, ///< "That was too short. Please tap the centre once more and hold."
    TEXT_CALIB_WRONG, ///< "The points do not match. Please start again, exactly on the crosses."
    TEXT_CALIB_LEAVE, ///< "Ends by itself after %d seconds"

    // Time zones from west to east, each with well-known cities
    TEXT_ZONE_HAWAII,      ///< "Hawaii"
    TEXT_CITIES_HAWAII,    ///< "Honolulu"
    TEXT_ZONE_ALASKA,      ///< "Alaska"
    TEXT_CITIES_ALASKA,    ///< "Anchorage"
    TEXT_ZONE_PACIFIC,     ///< "US West Coast"
    TEXT_CITIES_PACIFIC,   ///< "Los Angeles, San Francisco"
    TEXT_ZONE_MOUNTAIN,    ///< "Rocky Mountains"
    TEXT_CITIES_MOUNTAIN,  ///< "Denver, Salt Lake City"
    TEXT_ZONE_ARIZONA,     ///< "Arizona"
    TEXT_CITIES_ARIZONA,   ///< "Phoenix"
    TEXT_ZONE_CENTRAL,     ///< "Central USA"
    TEXT_CITIES_CENTRAL,   ///< "Chicago, Dallas"
    TEXT_ZONE_MEXICO,      ///< "Mexico"
    TEXT_CITIES_MEXICO,    ///< "Mexico City"
    TEXT_ZONE_EASTERN,     ///< "US East Coast"
    TEXT_CITIES_EASTERN,   ///< "New York, Miami, Toronto"
    TEXT_ZONE_ATLANTIC,    ///< "Atlantic Canada"
    TEXT_CITIES_ATLANTIC,  ///< "Halifax"
    TEXT_ZONE_BRAZIL,      ///< "Brazil"
    TEXT_CITIES_BRAZIL,    ///< "São Paulo, Buenos Aires"
    TEXT_ZONE_AZORES,      ///< "Azores"
    TEXT_CITIES_AZORES,    ///< "Ponta Delgada"
    TEXT_ZONE_ICELAND,     ///< "Iceland"
    TEXT_CITIES_ICELAND,   ///< "Reykjavík"
    TEXT_ZONE_WEST,        ///< "Western Europe"
    TEXT_CITIES_WEST,      ///< "London, Dublin, Lisbon"
    TEXT_ZONE_MIDDLE,      ///< "Central Europe"
    TEXT_CITIES_MIDDLE,    ///< "Berlin, Vienna, Zurich, Paris, Rome"
    TEXT_ZONE_EAST,        ///< "Eastern Europe"
    TEXT_CITIES_EAST,      ///< "Athens, Helsinki, Bucharest"
    TEXT_ZONE_AFRICA,      ///< "South Africa"
    TEXT_CITIES_AFRICA,    ///< "Johannesburg, Cape Town"
    TEXT_ZONE_TURKEY,      ///< "Turkey"
    TEXT_CITIES_TURKEY,    ///< "Istanbul, Moscow"
    TEXT_ZONE_GULF,        ///< "Gulf states"
    TEXT_CITIES_GULF,      ///< "Dubai, Abu Dhabi"
    TEXT_ZONE_INDIA,       ///< "India"
    TEXT_CITIES_INDIA,     ///< "New Delhi, Mumbai"
    TEXT_ZONE_THAILAND,    ///< "Thailand"
    TEXT_CITIES_THAILAND,  ///< "Bangkok, Hanoi"
    TEXT_ZONE_CHINA,       ///< "China"
    TEXT_CITIES_CHINA,     ///< "Beijing, Singapore, Perth"
    TEXT_ZONE_JAPAN,       ///< "Japan, Korea"
    TEXT_CITIES_JAPAN,     ///< "Tokyo, Seoul"
    TEXT_ZONE_AUSTRALIA,   ///< "Eastern Australia"
    TEXT_CITIES_AUSTRALIA, ///< "Sydney, Melbourne"
    TEXT_ZONE_ZEALAND,     ///< "New Zealand"
    TEXT_CITIES_ZEALAND,   ///< "Auckland, Wellington"

    TEXT_COUNT ///< number of texts
} text_key_t;

/**
 * @brief Returns a text in the selected language
 */
const char *text(text_key_t key);

/**
 * @brief Returns the selected language
 */
text_lang_t text_language(void);

/**
 * @brief Selects the language, does not store it
 */
void text_set_language(text_lang_t lang);

/**
 * @brief Returns the code of the selected language for the web interface
 * @return "de" or "en"
 */
const char *text_language_code(void);

#endif // TEXT_H
