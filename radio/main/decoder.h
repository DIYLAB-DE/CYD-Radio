// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef DECODER_H
#define DECODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// MP3 decoder (Helix) with conversion to 44.1 kHz stereo, the format of both outputs. Also runs on a PC.

#define DEC_OUT_RATE 44100 ///< output sample rate in Hz

/**
 * @brief Receives decoded PCM
 * @param ctx Pointer the caller passed to `dec_feed()`
 * @param stereo Samples, 16 bit, stereo, 44.1 kHz
 * @param frames Number of stereo pairs
 * @return false aborts decoding
 */
typedef bool (*dec_out_fn)(void *ctx, const int16_t *stereo, int frames);

/**
 * @brief Figures of the current stream
 */
typedef struct
{
    int sample_rate;  ///< sample rate of the station in Hz
    int channels;     ///< channels of the station
    int bitrate_kbps; ///< bitrate of the most recently decoded frame
    uint32_t frames;  ///< decoded MP3 frames
    uint32_t errors;  ///< damaged frames
} dec_stats_t;

/**
 * @brief Allocates the decoder
 * @return false if there is not enough memory
 *
 * Allocates about 31 KB, 21 KB of it in the instruction memory if there is space. A decoder that is already open is closed first.
 */
bool dec_open(void);

/**
 * @brief Releases the decoder and its memory
 */
void dec_close(void);

/**
 * @brief Accepts MP3 data and delivers decoded blocks
 * @param data MP3 data, split at any position
 * @param len Number of bytes
 * @param out Called for every decoded block
 * @param ctx Pointer that is passed on to `out`
 * @return false if `out` has aborted
 */
bool dec_feed(const uint8_t *data, size_t len, dec_out_fn out, void *ctx);

/**
 * @brief Copies the figures of the current stream
 * @param st Destination
 */
void dec_get_stats(dec_stats_t *st);

#endif // DECODER_H
