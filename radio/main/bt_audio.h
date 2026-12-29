// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef BT_AUDIO_H
#define BT_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Bluetooth output: A2DP source (sends to a speaker or headphones), device search, AVRCP keys, volume of the device

/**
 * @brief State of the Bluetooth connection
 */
typedef enum
{
    BT_NO_DEVICE,    ///< no device selected yet
    BT_DISCONNECTED, ///< device selected but not connected (retried at regular intervals)
    BT_CONNECTING,   ///< connecting
    BT_CONNECTED,    ///< connected, audio channel not open yet
    BT_STREAMING,    ///< audio is playing
} bt_state_t;

#define BT_NAME_SIZE 33 ///< size of a device name, longer names are cut off

/**
 * @brief A Bluetooth device that was found
 */
typedef struct
{
    uint8_t bda[6];          ///< device address
    char name[BT_NAME_SIZE]; ///< name, or the address as text if there is none
    int8_t rssi;             ///< signal strength in dBm
} bt_dev_t;

#define BT_SCAN_MAX 8 ///< highest number of results kept from a search

/**
 * @brief Keys on the speaker (AVRCP)
 */
typedef enum
{
    BT_KEY_PLAY,  ///< start playback
    BT_KEY_PAUSE, ///< interrupt playback
    BT_KEY_STOP,  ///< end playback
    BT_KEY_NEXT,  ///< one forward
    BT_KEY_PREV   ///< one back
} bt_key_t;

/**
 * @brief Called when a key is pressed on the speaker
 * @param key Pressed key
 */
typedef void (*bt_key_cb_t)(bt_key_t key);

/**
 * @brief Called when something about the volume of the selected device has changed
 *
 * Occasions are the control channel opening or closing, the device announcing its capabilities, the confirmation of a volume that was set, its final absence and a change made on the device. Called from the Bluetooth stack or from the controller task and must not block. The controller then calls `bt_audio_volume_take()` and `bt_audio_set_volume()` from its own task.
 */
typedef void (*bt_vol_cb_t)(void);

/**
 * @brief Delivers PCM for the Bluetooth link
 * @param dst Destination for 16 bit stereo at 44.1 kHz
 * @param len Requested bytes
 * @return Delivered bytes, the rest is filled with silence
 *
 * Called from the Bluetooth stack and must not block.
 */
typedef size_t (*bt_pcm_cb_t)(uint8_t *dst, size_t len);

/**
 * @brief Starts Bluetooth as an A2DP source
 * @param pcm Source of the audio data
 * @param keys Receives the keys pressed on the speaker, NULL ignores them
 * @param vol Called on news about the volume of the device
 * @return false if Bluetooth does not start, for example because memory is low
 *
 * A stored device is then connected automatically. Takes about a second and blocks during that time, a failed start takes up to three seconds longer.
 */
bool bt_audio_init(bt_pcm_cb_t pcm, bt_key_cb_t keys, bt_vol_cb_t vol);

/**
 * @brief Disconnects the device and stops Bluetooth, its memory is free afterwards
 *
 * Blocks for up to several seconds. No other function of this module except the queries may run at the same time. The stored device is kept, bt_audio_init() starts Bluetooth again.
 */
void bt_audio_deinit(void);

/**
 * @brief Handles connection attempts, the start of the audio channel and the search
 *
 * Call it about once per second, during a search about ten times per second. Call it only from the controller task.
 */
void bt_audio_poll(void);

/**
 * @brief Returns the state of the connection
 */
bt_state_t bt_audio_state(void);

/**
 * @brief Returns how long the audio channel has been open
 * @return Time in ms, 0 while it is not open
 */
uint32_t bt_audio_streaming_ms(void);

/**
 * @brief Returns the name of the selected device
 * @return Name, or "" if none is selected
 */
const char *bt_audio_peer_name(void);

/**
 * @brief Starts the search for audio devices and discards the previous results
 *
 * The search consists of passes of about 10 seconds each, which bt_audio_poll() starts one after the other. It ends after about a minute, with bt_audio_scan_stop() or with the selection of a device. New results are added at the end, so the place of a device does not change during a search. Call it only from the controller task.
 */
void bt_audio_scan_start(void);

/**
 * @brief Ends the search, the results are kept
 *
 * Call it only from the controller task.
 */
void bt_audio_scan_stop(void);

/**
 * @brief Selects whether the board refuses incoming connections during a search
 * @param on true leaves the whole radio time to the search. Setting after a restart: true
 */
void bt_audio_scan_exclusive(bool on);

/**
 * @brief Selects the highest transmit power
 * @param high true for 9 dBm, false for 3 dBm, the default of the IDF. Setting after a restart: true
 *
 * Takes effect with the next pass of a search or the next start of Bluetooth.
 */
void bt_audio_high_power(bool high);

/**
 * @brief Returns whether a search is running
 */
bool bt_audio_scanning(void);

/**
 * @brief Returns how often the audio path has skipped a cycle
 * @return Number of skipped cycles since start-up
 *
 * A cycle is skipped when memory is low or too many audio packets are already waiting to be sent. One cycle lasts 30 ms. The audio data stays with its source and is fetched again in the next cycle.
 */
uint32_t bt_audio_throttled(void);

/**
 * @brief Returns how many audio packets the Bluetooth stack currently holds
 * @param peak Receives the highest number since start-up, NULL is allowed
 * @return Number of audio packets that have been allocated and not sent yet
 *
 * Each audio packet takes up 4112 bytes of memory until the Bluetooth link has accepted it. If the peak stays at 0 during playback, the stack allocates its packets in a different size and the limit has no effect.
 */
int bt_audio_tone_pkts(int *peak);

/**
 * @brief Returns whether there is a link to the selected device
 * @return true as soon as the link is up, no matter which side established it
 *
 * The link is the basis for the audio channel. It can exist without the audio channel being open.
 */
bool bt_audio_link_up(void);

/**
 * @brief Sets the volume on the selected device
 * @param step Step from 0 to `VOLUME_MAX`
 *
 * The step is remembered and sent to the device as soon as it accepts a volume over Bluetooth, also after connecting at a later time. Only one command is under way at any time, the most recently requested step follows once that command is confirmed. If the confirmation does not arrive, the command is repeated twice. Call it only from the controller task.
 */
void bt_audio_set_volume(int step);

/**
 * @brief Returns whether the selected device controls the volume
 * @return true if the device has confirmed the requested volume or a lower one, apart from its rounding. A change made on the device itself does not alter the result
 *
 * While this holds, the device adjusts the volume and the audio must go over the Bluetooth link at full level. In all other cases, the audio must be attenuated before: before the first confirmation, from a request for a lower volume until its confirmation, after a confirmation that is too high and after three unconfirmed attempts.
 */
bool bt_audio_volume_remote(void);

/**
 * @brief Fetches a volume that was changed on the device
 * @return Step from 0 to `VOLUME_MAX`, -1 if nothing has been changed since the last call
 *
 * Only changes made while `bt_audio_volume_remote()` holds are returned. The returned step then counts as set, `bt_audio_set_volume()` does not send it back to the device. Call it only from the controller task.
 */
int bt_audio_volume_take(void);

/**
 * @brief Returns the volume most recently reported by the device
 * @return Value from 0 to 127, -1 while the device has not reported anything in the current connection
 */
int bt_audio_volume_reported(void);

/**
 * @brief Copies the search results found so far
 * @param out Destination for the results
 * @param max Number of entries in `out`
 * @return Number of copied results
 */
int bt_audio_scan_results(bt_dev_t *out, int max);

/**
 * @brief Selects a device, stores it and connects
 * @param dev Device from the search results
 */
void bt_audio_select(const bt_dev_t *dev);

/**
 * @brief Disconnects the selected device and deletes it from storage
 *
 * Without a selected device, the board accepts no connections until bt_audio_select() is called.
 */
void bt_audio_forget(void);

#endif // BT_AUDIO_H
