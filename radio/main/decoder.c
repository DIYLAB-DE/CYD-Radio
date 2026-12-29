// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdlib.h>
#include <string.h>
#include "decoder.h"
#include "esp_heap_caps.h"
#include "mp3dec.h"
#include "../real/coder.h" // structures of the decoder, found next to the public headers of the component

#define IN_SIZE     2048                        ///< largest MP3 frame: 1441 bytes
#define PCM_SAMPLES (MAX_NGRAN * MAX_NSAMP * 2) ///< 2304
#define RS_CHUNK    256                         ///< output frames per block when converting the sample rate

static HMP3Decoder s_h;     ///< NULL while the decoder is closed
static uint8_t *s_in;       ///< MP3 data that has not been decoded yet
static int s_in_len;        ///< bytes in s_in
static int16_t *s_pcm;      ///< decoded MP3 frame
static dec_stats_t s_stats; ///< figures since dec_open()

// Sample rate converter (linear interpolation)
static uint32_t s_rs_pos;    ///< position in the current block, 16.16
static int16_t s_rs_prev[2]; ///< last stereo pair of the previous block
static int s_rs_rate;        ///< sample rate of the previous block, 0 at the start

// Allocates n bytes and sets them to zero. The block is in the instruction memory as long as there is space, otherwise in the normal memory. The instruction memory only allows access to whole words, any other access crashes: n must be a multiple of 4 and the block may only hold int values.
static void *alloc_words(size_t n)
{
    volatile uint32_t *p = heap_caps_malloc(n, MALLOC_CAP_32BIT); // volatile: the compiler must not turn the loop into memset()
    if (!p)
        return NULL;
    for (size_t i = 0; i < n / sizeof *p; i++)
        p[i] = 0;
    return (void *)p;
}

// Replaces MP3InitDecoder(): about 21 KB of the decoder are allocated with alloc_words(), the largest block first because the instruction memory only has space for about 9 KB of them. MP3FreeDecoder() releases both kinds of memory.
static HMP3Decoder open_helix(void)
{
    MP3DecInfo *d = calloc(1, sizeof *d);
    if (!d)
        return NULL;
    d->FrameHeaderPS = calloc(1, sizeof(FrameHeader));
    d->SideInfoPS = calloc(1, sizeof(SideInfo));
    d->ScaleFactorInfoPS = calloc(1, sizeof(ScaleFactorInfo));
    d->SubbandInfoPS = alloc_words(sizeof(SubbandInfo));
    d->IMDCTInfoPS = alloc_words(sizeof(IMDCTInfo));
    d->HuffmanInfoPS = alloc_words(sizeof(HuffmanInfo));
    d->DequantInfoPS = alloc_words(sizeof(DequantInfo));
    if (!d->FrameHeaderPS || !d->SideInfoPS || !d->ScaleFactorInfoPS || !d->HuffmanInfoPS || !d->DequantInfoPS || !d->IMDCTInfoPS || !d->SubbandInfoPS)
    {
        MP3FreeDecoder(d);
        return NULL;
    }
    return d;
}

bool dec_open(void)
{
    dec_close();
    s_h = open_helix();
    s_in = malloc(IN_SIZE);
    s_pcm = malloc(PCM_SAMPLES * sizeof(int16_t));
    if (!s_h || !s_in || !s_pcm)
    {
        dec_close();
        return false;
    }
    s_in_len = 0;
    s_rs_pos = 0;
    s_rs_prev[0] = s_rs_prev[1] = 0;
    s_rs_rate = 0;
    memset(&s_stats, 0, sizeof s_stats);
    return true;
}

void dec_close(void)
{
    if (s_h)
    {
        MP3FreeDecoder(s_h);
        s_h = NULL;
    }
    free(s_in);
    free(s_pcm);
    s_in = NULL;
    s_pcm = NULL;
    s_in_len = 0;
}

void dec_get_stats(dec_stats_t *st)
{
    *st = s_stats;
}

// s_pcm holds n stereo frames with the sample rate rate.
static bool emit(int n, int rate, dec_out_fn out, void *ctx)
{
    if (rate == DEC_OUT_RATE)
        return out(ctx, s_pcm, n);
    if (rate != s_rs_rate)
    {
        s_rs_rate = rate;
        s_rs_pos = 0;
        s_rs_prev[0] = s_pcm[0];
        s_rs_prev[1] = s_pcm[1];
    }
    // Virtual sequence v[0] = last value of the previous block, v[k] = block[k-1]
    uint32_t step = (uint32_t)(((uint64_t)rate << 16) / DEC_OUT_RATE);
    int16_t tmp[RS_CHUNK * 2];
    int k = 0;
    while ((int)(s_rs_pos >> 16) < n)
    {
        int i = (int)(s_rs_pos >> 16);
        int frac = (int)((s_rs_pos & 0xFFFF) >> 1); // 15 bit: (b - a) * frac fits into 32 bits
        for (int ch = 0; ch < 2; ch++)
        {
            int a = i ? s_pcm[(i - 1) * 2 + ch] : s_rs_prev[ch];
            int b = s_pcm[i * 2 + ch];
            tmp[k * 2 + ch] = (int16_t)(a + (((b - a) * frac) >> 15));
        }
        s_rs_pos += step;
        if (++k == RS_CHUNK)
        {
            if (!out(ctx, tmp, k))
                return false;
            k = 0;
        }
    }
    s_rs_pos -= (uint32_t)n << 16;
    s_rs_prev[0] = s_pcm[(n - 1) * 2];
    s_rs_prev[1] = s_pcm[(n - 1) * 2 + 1];
    return k ? out(ctx, tmp, k) : true;
}

static void drop(int n)
{
    s_in_len -= n;
    memmove(s_in, s_in + n, (size_t)s_in_len);
}

// Decodes whatever is complete in the input buffer.
static bool decode_available(dec_out_fn out, void *ctx)
{
    for (;;)
    {
        int off = MP3FindSyncWord(s_in, s_in_len);
        if (off < 0)
        {
            // the last byte could be half a sync word
            if (s_in_len > 1)
            {
                s_in[0] = s_in[s_in_len - 1];
                s_in_len = 1;
            }
            return true;
        }
        if (off > 0)
            drop(off);
        if (s_in_len < 4)
            return true;
        MP3FrameInfo fi;
        // A header without a bitrate ("free format") must not reach MP3Decode(): Helix derives the frame length from the next header, keeps the result for all later frames even if it found none, and then copies beyond its buffer. Data in the middle of a frame can look like such a header.
        bool free_format = (s_in[2] & 0xF0) == 0;
        if (free_format || MP3GetNextFrameInfo(s_h, &fi, s_in) != ERR_MP3_NONE)
        {
            drop(1); // only looked like the start of a frame
            continue;
        }
        unsigned char *p = s_in;
        int left = s_in_len;
        int err = MP3Decode(s_h, &p, &left, s_pcm, 0);
        if (err == ERR_MP3_INDATA_UNDERFLOW)
            return true; // frame still incomplete
        int used = s_in_len - left;
        if (err == ERR_MP3_NONE)
        {
            MP3GetLastFrameInfo(s_h, &fi);
            drop(used);
            if (fi.nChans < 1 || fi.outputSamps <= 0 || fi.samprate <= 0)
                continue;
            int n = fi.outputSamps / fi.nChans;
            // Put mono on both channels
            if (fi.nChans == 1)
            {
                for (int i = n - 1; i >= 0; i--)
                {
                    s_pcm[i * 2] = s_pcm[i * 2 + 1] = s_pcm[i];
                }
            }
            s_stats.sample_rate = fi.samprate;
            s_stats.channels = fi.nChans;
            s_stats.bitrate_kbps = fi.bitrate / 1000;
            s_stats.frames++;
            if (!emit(n, fi.samprate, out, ctx))
                return false;
        }
        else if (err == ERR_MP3_MAINDATA_UNDERFLOW)
        {
            drop(used > 0 ? used : 1); // normal right after joining a stream
        }
        else
        {
            s_stats.errors++;
            drop(used > 0 ? used : 1);
        }
    }
}

bool dec_feed(const uint8_t *data, size_t len, dec_out_fn out, void *ctx)
{
    if (!s_h)
        return false;
    while (len > 0)
    {
        size_t space = (size_t)(IN_SIZE - s_in_len);
        // should never happen: buffer full, nothing decodable
        if (space == 0)
        {
            s_in_len = 0;
            s_stats.errors++;
            space = IN_SIZE;
        }
        size_t k = len < space ? len : space;
        memcpy(s_in + s_in_len, data, k);
        s_in_len += (int)k;
        data += k;
        len -= k;
        if (!decode_available(out, ctx))
            return false;
    }
    return true;
}
