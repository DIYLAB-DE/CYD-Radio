// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef AUDIO_OUT_H
#define AUDIO_OUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "bt_audio.h"

// Sound output through an external DAC or Bluetooth. A task of its own opens and closes the outputs, one at a time, and supplies the DAC. The volume is applied here for both outputs.

/**
 * @brief Outputs
 */
typedef enum
{
    OUT_NONE,      ///< no output, all pins and buffers are free
    OUT_I2S,       ///< external DAC on I2S1
    OUT_BLUETOOTH, ///< Bluetooth device, see bt_audio.h
    OUT_COUNT      ///< number of outputs
} audio_output_t;

/**
 * @brief State of the output
 */
typedef struct
{
    audio_output_t active; ///< output that is open at the moment
    audio_output_t wanted; ///< output that is to be open. If it differs from `active`, the change is still in progress
    bool failed;           ///< the last output has not started, details are in the log
    int rate;              ///< frames actually delivered per second, 0 while nothing is being delivered
    uint32_t gaps;         ///< DMA buffers of the DAC since opening that were not filled in time, always 0 with Bluetooth
} audio_status_t;

/**
 * @brief Starts the audio task, no output is open afterwards
 * @param pcm Source of the sound for both outputs, 16 bit stereo at 44.1 kHz. Must not block, whatever it does not deliver is filled with silence
 * @param keys Passed on to bt_audio_init()
 * @param bt_volume Passed on to bt_audio_init()
 *
 * Needs board_init().
 */
void audio_out_init(bt_pcm_cb_t pcm, bt_key_cb_t keys, bt_vol_cb_t bt_volume);

/**
 * @brief Selects the output
 * @param out Output, OUT_NONE closes the current one
 *
 * Returns immediately. The current output fades out and releases its pins and its memory before the new one opens. This takes up to half a second, with Bluetooth several seconds.
 */
void audio_out_select(audio_output_t out);

/**
 * @brief Sets the volume
 * @param step Step from 0 to `VOLUME_MAX`, 0 is silence. A Bluetooth device that controls the volume itself receives the sound at full scale from step 1
 */
void audio_out_volume(int step);

/**
 * @brief Replaces the sound with digital silence, no matter which volume is set
 * @param on true for silence. Setting after a restart: false
 */
void audio_out_mute(bool on);

/**
 * @brief Returns whether the sound is replaced with digital silence
 */
bool audio_out_muted(void);

/**
 * @brief Returns whether an output is open and remains selected
 */
bool audio_out_ready(audio_output_t out);

/**
 * @brief Returns the state of the output
 */
void audio_out_status(audio_status_t *st);

/**
 * @brief Returns the German name of an output for the console
 */
const char *audio_out_name(audio_output_t out);

#endif // AUDIO_OUT_H
