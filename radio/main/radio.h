// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef RADIO_H
#define RADIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "player.h"
#include "text.h"

// Radio pipeline: fetch the stream, buffer it, decode MP3, provide PCM for the open output

/**
 * @brief Playback state
 */
typedef enum
{
    RADIO_STATE_STOPPED,    ///< stopped
    RADIO_STATE_CONNECTING, ///< connecting to the station
    RADIO_STATE_BUFFERING,  ///< filling the buffer before playback
    RADIO_STATE_PLAYING,    ///< audio is playing
    RADIO_STATE_ERROR       ///< error, a new attempt follows after a delay
} radio_state_t;

#define RADIO_NO_ERROR (-1) ///< no error since the station was selected
#define RADIO_CHANNELS 2    ///< channels of the PCM data, mono is doubled

/**
 * @brief Snapshot of the playback
 */
typedef struct
{
    radio_state_t state; ///< playback state
    char title[128];     ///< current title as sent by the station, or performer and title from the SD card (UTF-8)
    char name[64];       ///< station name as sent by the station
    int error;           ///< text for the last error as text_key_t, RADIO_NO_ERROR without an error
    int bitrate_kbps;    ///< bitrate in kbit/s
    int sample_rate;     ///< sample rate of the station in Hz
    int channels;        ///< channels of the station
    int buf_pct;         ///< fill level of the stream buffer in per cent
    uint32_t frames;     ///< decoded MP3 frames
    uint32_t dec_errors; ///< damaged MP3 frames
    uint32_t rebuffers;  ///< number of times playback had to rebuffer
    uint32_t pcm_gaps;   ///< requests of the output that could not be filled completely during playback, each one is audible
} radio_status_t;

/**
 * @brief Allocates the buffers and starts the tasks of the pipeline
 *
 * Call it early during start-up, while the free memory is still contiguous.
 */
void radio_init(void);

/**
 * @brief Plays a station
 * @param url Address of the stream or of a playlist (.m3u, .pls)
 * @param https Whether https is allowed. If not, a station that needs it fails with TEXT_ERR_DAC_ONLY, also after a redirect
 *
 * Replaces a station that is already playing.
 */
void radio_play(const char *url, bool https);

/**
 * @brief Plays the current title of the SD card and all following ones, see player.h
 *
 * Replaces a station that is playing. The end of the playback is a message in radio_card_status().
 */
void radio_play_card(void);

/**
 * @brief Copies the state of the SD player
 */
void radio_card_status(player_status_t *st);

/**
 * @brief Stops playback and disconnects from the station. A title of the SD card continues at the same place next time
 */
void radio_stop(void);

/**
 * @brief Copies the snapshot of the playback
 * @param st Destination
 */
void radio_get_status(radio_status_t *st);

/**
 * @brief Returns why the station does not play at the moment
 * @return Text as text_key_t, RADIO_NO_ERROR while it plays or is still being tried
 */
int radio_failure(void);

/**
 * @brief Fetches decoded PCM for the open output
 * @param dst Destination
 * @param len Requested bytes
 * @return Delivered bytes
 *
 * Never blocks. For a single reader at a time only.
 */
size_t radio_pcm_read(uint8_t *dst, size_t len);

/**
 * @brief Returns the level of the sound handed to the output since the last call, before the volume
 * @param power Receives the mean square of the loudest section per channel, left first. A full-scale rectangle gives 2^30, silence or no sound 0
 *
 * Call it from one task only.
 */
void radio_level_take(uint32_t power[RADIO_CHANNELS]);

#endif // RADIO_H
