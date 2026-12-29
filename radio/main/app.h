// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "audio_out.h"
#include "player.h"
#include "stations.h"
#include "text.h"

// Controller: station, playback, output, volume, Bluetooth device and setup. All functions except app_init() may only be called from the controller task, see ui_post().

#define APP_LINE_SIZE 96 ///< size of a line from app_state() including the terminator

/**
 * @brief What the main view shows in place of performer and title
 */
typedef enum
{
    APP_PLAYS,  ///< the station plays, there is no message
    APP_WAITS,  ///< stopped or on the way to playing
    APP_PROBLEM ///< the user has to do something or the station does not play
} app_state_t;

/**
 * @brief State of Bluetooth and the selected device
 */
typedef enum
{
    DEVICE_OFF,       ///< the sound goes to the DAC
    DEVICE_FAILED,    ///< Bluetooth has not started
    DEVICE_STARTING,  ///< Bluetooth is starting
    DEVICE_NONE,      ///< no device is selected
    DEVICE_CONNECTED, ///< the device is connected
    DEVICE_WAITING,   ///< the device is being connected
    DEVICE_LOST       ///< the device does not answer
} app_device_t;

/**
 * @brief Loads the stored values, starts the audio task and the web server
 *
 * Nothing plays afterwards. Needs net_init(), radio_init() and stations_init().
 */
void app_init(void);

/**
 * @brief Keeps output, playback and Bluetooth in line with what is wanted, called about every 20 ms
 */
void app_tick(void);

/**
 * @brief Starts or stops the playback
 *
 * The sound begins as soon as Wi-Fi and output are ready.
 */
void app_play(bool on);

/**
 * @brief Returns whether the playback is wanted
 */
bool app_playing(void);

/**
 * @brief Selects a neighbouring station or a neighbouring title on the SD card and starts the playback, empty slots are skipped
 * @param dir 1 for the next one, -1 for the previous one
 */
void app_step(int dir);

/**
 * @brief Selects a station and starts the playback
 * @param slot Slot from 0 to `STATIONS_SLOTS` - 1
 */
void app_select_station(int slot);

/**
 * @brief Plays an address that is not in the station list
 * @param url Address, must stay valid until another station is selected
 */
void app_play_url(const char *url);

/**
 * @brief Begins or ends the display of the folders on the SD card
 *
 * No station plays meanwhile. If none is selected and no title is played, the station continues afterwards.
 */
void app_browse(bool on);

/**
 * @brief Returns whether the folders are shown. The selection of a station ends that
 */
bool app_browsing(void);

/**
 * @brief Touches a row of the list of the SD card, see player_pick(). A title is played from now on instead of the station
 * @param row Row from 0 to `PLAYER_ROWS` - 1
 * @return true for a title
 */
bool app_pick(int row);

/**
 * @brief Plays the folder in a row of the list of the SD card from its first title to its last one, see player_pick_folder(). Switches the random order off
 * @param row Row from 0 to `PLAYER_ROWS` - 1
 * @return false if there is no folder in the row or the list is changing, nothing happens then
 */
bool app_play_folder(int row);

/**
 * @brief Returns whether the SD card is selected instead of a station
 */
bool app_card(void);

/**
 * @brief Switches between the random order of the titles on the SD card and the order of their names, and stores that. The current title goes on
 */
void app_set_shuffle(bool on);

/**
 * @brief Jumps to another place in the title of the SD card
 * @param part Distance of the place from the beginning of the title, from 0 to `whole`
 * @param whole Length of the title in the same unit
 *
 * A title that is playing goes on from there after a moment, further jumps in the meantime replace this one. A paused title stays paused. Does nothing while a message takes the place of the title or its length is unknown.
 */
void app_seek(int part, int whole);

/**
 * @brief What there is to show about the SD card
 */
typedef enum
{
    APP_CARD_MESSAGE,   ///< a message takes the place of the title, its times and its place do not count
    APP_CARD_TITLE,     ///< the current title, playing or paused
    APP_CARD_FOLDER_END ///< a folder has been played to its end, only the number of its titles counts
} app_card_t;

/**
 * @brief Copies the state of the SD card
 * @param st Destination, the album is never empty: without one, it is the general name of the card
 * @return What of it is to be shown
 */
app_card_t app_card_status(player_status_t *st);

/**
 * @brief Returns the slot of the selected station
 * @return -1 while an address from app_play_url() or the SD card is selected or the list is empty
 */
int app_station(void);

/**
 * @brief Returns the name of the selected station, the address from app_play_url() or the album or folder on the SD card
 * @param name Destination with `STATION_NAME_SIZE` bytes
 * @param short_name Destination with `STATION_SHORT_SIZE` bytes, NULL is allowed
 */
void app_station_name(char *name, char *short_name);

/**
 * @brief Makes the selected station a favourite, or no longer one, and stores that
 */
void app_toggle_favourite(void);

/**
 * @brief Replaces an entry of the station list and stores that
 * @param slot Slot from 0 to `STATIONS_SLOTS` - 1
 * @param s New content, an empty entry clears the slot
 * @return false if the entry is not valid or cannot be stored
 *
 * If it is the selected station and its address changes, it starts again. If its slot is cleared, the playback stops. Takes about a second.
 */
bool app_edit_station(int slot, const station_t *s);

/**
 * @brief Changes the order of the station list and stores that, the selected station keeps playing
 * @param order For every slot the present slot of its new entry
 * @return false if the order is not valid or cannot be stored
 *
 * Takes about a second.
 */
bool app_reorder_stations(const uint8_t order[STATIONS_SLOTS]);

/**
 * @brief Puts an imported station list into effect
 * @return false if there is none any more, the previous list then remains valid
 *
 * The selected station keeps playing if the new list contains its address, otherwise the playback stops.
 */
bool app_apply_import(void);

/**
 * @brief Selects and stores the output
 * @param out OUT_I2S or OUT_BLUETOOTH
 *
 * If the output has failed to start, selecting it again is another attempt. The playback does not start by itself.
 */
void app_set_output(audio_output_t out);

/**
 * @brief Returns the selected output, it is not necessarily open
 */
audio_output_t app_output(void);

/**
 * @brief Sets the volume of the selected output
 * @param step Step from 0 to `VOLUME_MAX`, 0 is silence. Values outside are limited
 *
 * It is stored 3 s after the last change and by app_restart(). After a restart, Bluetooth continues with the last step, the DAC with at most `SETTINGS_DAC_START`.
 */
void app_set_volume(int step);

/**
 * @brief Changes the volume of the selected output by one step
 * @param dir 1 for louder, -1 for quieter
 */
void app_step_volume(int dir);

/**
 * @brief Returns the volume step of an output. With Bluetooth it follows a change made on the device
 */
int app_volume(audio_output_t out);

/**
 * @brief Stores station and volume if a change is still pending, and restarts the board. Does not return
 */
void app_restart(void);

/**
 * @brief Selects and stores the language and draws the page again
 */
void app_set_language(text_lang_t lang);

/**
 * @brief Sets and stores the brightness of the display
 * @param percent Percentage, values outside of the range are limited
 */
void app_set_brightness(int percent);

/**
 * @brief Returns whether Bluetooth is running and can search, select and forget
 */
bool app_bt_ready(void);

/**
 * @brief Starts or ends the search for Bluetooth devices
 * @return false if Bluetooth is not running
 *
 * No station plays during the search.
 */
bool app_bt_scan(bool on);

/**
 * @brief Selects a Bluetooth device, stores it and connects
 * @return false if Bluetooth is not running
 */
bool app_bt_select(const bt_dev_t *dev);

/**
 * @brief Disconnects and forgets the selected Bluetooth device
 * @return false if Bluetooth is not running or no device is selected
 */
bool app_bt_forget(void);

/**
 * @brief Starts or ends the setup of the Wi-Fi
 *
 * No station plays during the setup.
 */
void app_setup(bool on);

/**
 * @brief Returns the state of Bluetooth and the selected device
 */
app_device_t app_device(void);

/**
 * @brief Writes the state of the playback in the selected language
 * @param first First line with `APP_LINE_SIZE` bytes: what is happening, "" while the station plays
 * @param second Second line with `APP_LINE_SIZE` bytes: what follows from it, "" for nothing
 * @return Kind of the message
 */
app_state_t app_state(char *first, char *second);

#endif // APP_H
