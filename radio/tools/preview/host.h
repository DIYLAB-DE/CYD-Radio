// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#ifndef HOST_H
#define HOST_H

#include <stdbool.h>
#include <time.h>
#include "audio_out.h"
#include "net.h"
#include "radio.h"
#include "sdcard.h"
#include "stations.h"
#include "text.h"

// Runs the controller of the firmware on the computer. Display, touch, Wi-Fi, Bluetooth, sound and card are replaced by the values in g_host, everything else is the code of the firmware.

/**
 * @brief State of everything the firmware normally gets from its drivers
 */
typedef struct
{
    bool calibrated;             ///< a calibration of the touch is stored
    net_state_t net;             ///< state of the Wi-Fi
    int rssi;                    ///< its signal strength in dBm
    bool credentials;            ///< a Wi-Fi is set up
    net_try_t attempt;           ///< result of the setup
    bool output_fails;           ///< no output starts
    bt_state_t bt;               ///< state of the Bluetooth connection
    char peer[BT_NAME_SIZE];     ///< name of the selected device
    bool scanning;               ///< a search is running
    bt_dev_t found[BT_SCAN_MAX]; ///< devices found
    int nfound;                  ///< number of devices found
    radio_status_t radio;        ///< playback
    int level[RADIO_CHANNELS];   ///< level of the sound as the number of lit segments, left first
    time_t time;                 ///< time of day in UTC, 0 if it has not been received
    bool unreadable;             ///< the display memory cannot be read back
    sd_state_t card;             ///< state of the card
    int card_files;              ///< MP3 files on it
    uint32_t free_heap;          ///< free memory in bytes

    // Called when the firmware wants something from a driver, NULL for the simplest reaction
    void (*on_play)(const char *url, bool https);        ///< a station starts and may use https or not, NULL as its address stops the playback
    void (*on_scan)(bool on);                            ///< the search for Bluetooth devices starts or ends
    void (*on_select)(void);                             ///< a Bluetooth device has been selected or forgotten
    void (*on_join)(const char *ssid, const char *pass); ///< new credentials are tried out
} host_t;

extern host_t g_host;

/**
 * @brief A picture or a sequence of pictures
 */
typedef struct
{
    const char *name;      ///< name for the command line and the file
    void (*prepare)(void); ///< sets the state before the firmware starts, NULL leaves the usual one
    void (*run)(void);     ///< operates the firmware, NULL only waits
} scene_t;

extern const scene_t g_scenes[];
extern const int g_nscenes;

/**
 * @brief Lets the firmware run for a while
 * @param ms Simulated time
 */
void host_run(int ms);

/**
 * @brief Simulates a short touch and waits until it has been evaluated
 */
void host_tap(int x, int y);

/**
 * @brief Puts the finger on the glass or moves it there, and waits a moment
 */
void host_press(int x, int y);

/**
 * @brief Takes the finger off the glass and waits a moment
 */
void host_release(void);

/**
 * @brief Touches the glass for only 60 ms
 */
void host_touch_briefly(int x, int y);

/**
 * @brief Reports a fault of the scene unless a condition is met
 * @param ok Condition
 * @param what What was expected
 */
void host_expect(bool ok, const char *what);

/**
 * @brief Writes the present picture, a scene without its own call gets one at its end
 * @param suffix Is appended to the name of the scene, "" for none
 */
void host_shot(const char *suffix);

/**
 * @brief Returns how many pixels have been transferred to the display since the last call
 */
long host_pixels(void);

/**
 * @brief Reports a fault of the scene unless the page looks the same after it has been drawn again completely
 */
void host_expect_complete(const char *what);

/**
 * @brief Replaces the station list
 * @param list Stations, the slots behind them stay empty
 * @param count Number of stations
 */
void host_stations(const station_t *list, int count);

/**
 * @brief Names a text of the station or the device that may be cut off with "..."
 *
 * Every other text that does not fit into its field ends the program with an error.
 */
void host_long_text(const char *s);

/**
 * @brief Returns the language of the present run
 */
text_lang_t host_language(void);

#endif // HOST_H
