// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

#include "decoder.h"
#include "radio.h"
#include "stream.h"
#include "utf8.h"

static const char *TAG = "radio";

// Buffer sizes. Both buffers are in internal memory, there is no PSRAM.
#define COMP_BUF_SIZE (8 * 1024)              ///< MP3 data: 0.5 s at 128 kbit/s, 0.2 s at 320 kbit/s
#define PREBUF_SIZE   (COMP_BUF_SIZE * 2 / 3) ///< MP3 data collected before playback starts: 0.34 s at 128 kbit/s
#define PCM_BUF_SIZE  (2 * 4608)              ///< two MP3 frames = about 52 ms
#define FEED_CHUNK    256                     ///< bytes per transfer to the decoder
#define NET_STACK     5632                    ///< stack of the network task, most of it is the address and the https handshake
#define DEC_STACK     3072                    ///< stack of the decoder task
#define URL_MAX       640                     ///< longest address including the terminator
#define DEC_KEEP_MS   2000                    ///< the decoder stays allocated if the delay before the next connection attempt is no longer than this
#define LEVEL_FRAMES  1024                    ///< PCM frames per measurement of the level: 23 ms at 44.1 kHz
#define STABLE_MS     10000                   ///< once a connection has delivered audio for this long, the delays after it ends start from the beginning again

typedef enum
{
    NET_IDLE,
    NET_CONNECTING,
    NET_RECEIVING,
    NET_FAILED
} net_phase_t;

static StreamBufferHandle_t s_comp, s_pcm;
static TaskHandle_t s_net_task;
static SemaphoreHandle_t s_lock; ///< protects texts and a request as a whole: s_want, s_card, s_url, s_https and s_gen

// Texts in RTC memory, where one access takes about 0.7 µs
static RTC_SLOW_ATTR char s_url[URL_MAX];
static RTC_SLOW_ATTR char s_title[128];
static RTC_SLOW_ATTR char s_name[64];

static volatile bool s_want;
static volatile bool s_card;        ///< the SD card is wanted, not a station
static volatile bool s_https;       ///< the station may use https
static volatile uint32_t s_gen;     ///< counts every request (play/stop)
static volatile uint32_t s_dec_req; ///< network -> decoder: counts the orders to flush the buffer and to allocate or release the decoder
static volatile uint32_t s_dec_ack; ///< decoder -> network: order completed most recently
static volatile bool s_dec_want;    ///< content of the order: true allocate, false release, is set before s_dec_req is incremented
static volatile bool s_dec_open;    ///< result of the order: the decoder is allocated, valid once s_dec_ack has been updated
static volatile net_phase_t s_phase;
static volatile bool s_playing;
static volatile bool s_last;        ///< nothing follows what is in the MP3 buffer, it is played to its end
static volatile uint32_t s_decoded; ///< decoded stereo pairs

static volatile int s_err_key = RADIO_NO_ERROR; ///< text_key_t of the last error
static uint32_t s_rebuffers, s_pcm_gaps;
static volatile bool s_pcm_running; ///< PCM has already been delivered

static volatile uint32_t s_power[RADIO_CHANNELS]; ///< level for the display, the display sets it back to 0

// ===================================================================
// Helpers
// ===================================================================

static void set_text(char *dst, size_t max, const char *src)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    utf8_copy(dst, max, src);
    xSemaphoreGive(s_lock);
}

// ===================================================================
// Network task: fetches the stream
// ===================================================================

// Which user text belongs to which result (details are in the log).
static int error_key(stream_result_t r)
{
    switch (r)
    {
    case STREAM_ERR_URL:
    case STREAM_ERR_REDIRECT: return TEXT_ERR_ADDRESS;
    case STREAM_ERR_DNS: return TEXT_ERR_NOT_FOUND;
    case STREAM_ERR_CONNECT: return TEXT_ERR_UNREACHABLE;
    case STREAM_ERR_TLS: return TEXT_ERR_SECURE;
    case STREAM_ERR_NO_HTTPS: return TEXT_ERR_DAC_ONLY;
    case STREAM_ERR_HTTP: return TEXT_ERR_STATION;
    case STREAM_ERR_FORMAT: return TEXT_ERR_NOT_MP3;
    case STREAM_ERR_TIMEOUT: return TEXT_ERR_SILENT;
    case STREAM_ERR_MEMORY: return TEXT_ERR_MEMORY;
    default: return TEXT_ERR_LOST;
    }
}

typedef struct
{
    uint32_t gen;
    TickType_t first; ///< arrival of the first audio data, 0 = none yet
    TickType_t last;  ///< arrival of the most recent audio data
} run_ctx_t;

static bool cb_should_stop(void *ctx)
{
    return s_gen != ((run_ctx_t *)ctx)->gen;
}

static bool cb_on_info(void *ctx, const stream_info_t *info)
{
    if (!stream_is_mp3(info->content_type))
    {
        s_err_key = TEXT_ERR_NOT_MP3;
        ESP_LOGW(TAG, "nicht abspielbar: %s", info->content_type);
        return false;
    }
    set_text(s_name, sizeof s_name, info->icy_name);
    s_phase = NET_RECEIVING;
    ESP_LOGI(TAG, "Stream: %s, '%s', %d kbit/s, Titelinfos %s", info->content_type, info->icy_name,
             info->icy_br, info->metaint ? "ja" : "nein");
    return true;
}

static void cb_on_title(void *ctx, const char *title)
{
    set_text(s_title, sizeof s_title, title);
    ESP_LOGI(TAG, "Titel: %s", title);
}

// Puts MP3 data into the buffer and waits while it is full. Returns less than len if there is a new request.
static size_t send_audio(void *ctx, const uint8_t *data, size_t len)
{
    size_t sent = 0;
    while (sent < len && !cb_should_stop(ctx))
        sent += xStreamBufferSend(s_comp, data + sent, len - sent, pdMS_TO_TICKS(100));
    return sent;
}

static bool cb_on_audio(void *ctx, const uint8_t *data, size_t len)
{
    run_ctx_t *run = ctx;
    run->last = xTaskGetTickCount();
    if (!run->first)
        run->first = run->last;
    return send_audio(ctx, data, len) == len;
}

// Makes the decoder task flush the MP3 buffer and allocate or release the decoder. Waits for the result, the decoder task never blocks for more than 100 ms at a time. Returns whether the decoder is allocated.
static bool dec_request(bool open)
{
    s_dec_want = open;
    s_dec_req = s_dec_req + 1;
    while (s_dec_ack != s_dec_req)
        vTaskDelay(pdMS_TO_TICKS(10));
    return s_dec_open;
}

// ===================================================================
// Network task: plays the SD card instead
// ===================================================================

static size_t card_waiting(void *ctx)
{
    return xStreamBufferBytesAvailable(s_comp);
}

static void card_drain(void *ctx)
{
    s_last = true;
    // The decoder task stops playing once nothing has arrived for longer than the PCM buffer lasts
    while ((xStreamBufferBytesAvailable(s_comp) > 0 || s_playing) && !cb_should_stop(ctx))
        vTaskDelay(pdMS_TO_TICKS(20));
    s_last = false;
}

static uint32_t card_played(void *ctx)
{
    return s_decoded;
}

// Works for the SD card if it is wanted. Returns whether the caller has to start over, otherwise the card has been released or is only needed for its list.
static bool serve_card(void)
{
    static uint32_t ended; // request whose playback has ended by itself
    run_ctx_t ctx = { .gen = s_gen };
    const player_cb_t cb = { ctx.gen, send_audio, cb_should_stop, card_waiting, card_drain, card_played, COMP_BUF_SIZE / 2, &ctx };
    if (!s_want || !s_card || ended == ctx.gen)
    {
        // The decoder of the station must be gone before the card is mounted
        if (s_dec_open && player_busy())
            dec_request(false);
        return player_service(&cb);
    }
    s_phase = NET_RECEIVING;
    s_err_key = RADIO_NO_ERROR;
    if (dec_request(true) ? player_run(&cb) : player_fail(&cb))
    {
        ended = ctx.gen;
        s_phase = NET_IDLE;
    }
    return true;
}

static void net_task(void *arg)
{
    char url[URL_MAX];
    run_ctx_t ctx;
    stream_cb_t cb = { cb_on_audio, cb_on_title, cb_on_info, cb_should_stop, false, &ctx };
    int fails = 0;
    uint32_t last_gen = 0;

    for (;;)
    {
        // A request that ended stream_run() leaves its notification pending, it would cut short the wait after the next failure. Must be cleared before s_want and s_gen are read, a later request then wakes the task again.
        ulTaskNotifyTake(pdTRUE, 0);
        if (serve_card())
            continue;
        // Taken over in one step: a stop that arrives between reading s_want and s_gen would pass as part of this request, and nothing would end the connection
        xSemaphoreTake(s_lock, portMAX_DELAY);
        const bool station = s_want && !s_card;
        const uint32_t gen = s_gen;
        strcpy(url, s_url);
        cb.no_https = !s_https;
        xSemaphoreGive(s_lock);
        // As long as the card is mounted, there is no memory for a station
        if (!station || player_busy())
        {
            s_phase = NET_IDLE;
            if (s_dec_open)
                dec_request(false);
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
            continue;
        }
        bool fresh = gen != last_gen;
        if (fresh)
        {
            last_gen = gen;
            fails = 0;
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_title[0] = s_name[0] = 0;
            s_err_key = RADIO_NO_ERROR;
            xSemaphoreGive(s_lock);
        }

        // The network task fetches data only for an allocated decoder, otherwise nothing would consume it. When reconnecting to the same station, a decoder that is still allocated is left alone, the rest in the MP3 buffer bridges the gap.
        s_phase = NET_CONNECTING;
        ctx = (run_ctx_t){ .gen = gen };
        int http = 0;
        stream_result_t r = STREAM_ERR_MEMORY;
        if ((!fresh && s_dec_open) || dec_request(true))
        {
            ESP_LOGI(TAG, "verbinde: %s", url);
            r = stream_run(url, &cb, &http);
        }
        if (s_gen != gen)
            continue; // there is a new request
        ESP_LOGW(TAG, "Stream beendet: %s (HTTP %d)", stream_result_text(r), http);
        s_err_key = error_key(r);
        s_phase = NET_FAILED;
        // A connection that breaks off right away does not reset the count, otherwise the radio would keep querying a faulty station without pause
        if (ctx.last - ctx.first >= pdMS_TO_TICKS(STABLE_MS))
            fails = 0;
        fails++;
        // Delay before the next attempt. With the wrong format or without https, repeating is pointless.
        int wait_ms = (r == STREAM_ERR_FORMAT || r == STREAM_ERR_NO_HTTPS) ? 3600 * 1000 : (r == STREAM_EOF && fails == 1) ? 500
                                                                                       : fails <= 2                        ? 2000
                                                                                       : fails <= 5                        ? 5000
                                                                                                                           : 15000;
        if (wait_ms > DEC_KEEP_MS && s_dec_open)
            dec_request(false);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms));
    }
}

// ===================================================================
// Decoder task
// ===================================================================

static bool pcm_out(void *ctx, const int16_t *pcm, int frames)
{
    s_decoded = s_decoded + (uint32_t)frames;
    const uint8_t *p = (const uint8_t *)pcm;
    size_t len = (size_t)frames * 4;
    while (len > 0)
    {
        if (s_dec_ack != s_dec_req)
            return false; // new order: discard the rest
        size_t n = xStreamBufferSend(s_pcm, p, len, pdMS_TO_TICKS(50));
        p += n;
        len -= n;
    }
    return true;
}

static void dec_task(void *arg)
{
    static uint8_t chunk[FEED_CHUNK];
    int empty = 0;
    bool open = false;

    for (;;)
    {
        if (s_dec_ack != s_dec_req)
        {
            uint32_t req = s_dec_req;
            while (xStreamBufferReceive(s_comp, chunk, sizeof chunk, 0) > 0)
            {
            }
            // The decoder is only allocated while playing, otherwise its memory is free
            if (s_dec_want)
            {
                open = dec_open();
                if (!open)
                    ESP_LOGE(TAG, "kein Speicher für den Dekoder");
            }
            else
            {
                dec_close();
                open = false;
            }
            s_playing = false;
            s_pcm_running = false;
            empty = 0;
            s_dec_open = open;
            s_dec_ack = req;
            continue;
        }
        if (!s_want || !open)
        {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (!s_playing)
        {
            if (xStreamBufferBytesAvailable(s_comp) < PREBUF_SIZE && !(s_last && xStreamBufferBytesAvailable(s_comp) > 0))
            {
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            s_playing = true;
            empty = 0;
        }
        size_t n = xStreamBufferReceive(s_comp, chunk, sizeof chunk, pdMS_TO_TICKS(100));
        if (n == 0)
        {
            // The end of the last title, otherwise nothing for 300 ms: rebuffer
            if (s_last)
            {
                s_playing = false;
            }
            else if (++empty >= 3)
            {
                s_playing = false;
                s_rebuffers++;
                ESP_LOGW(TAG, "Puffer leer - puffere neu");
            }
            continue;
        }
        empty = 0;
        dec_feed(chunk, n, pcm_out, NULL);
    }
}

// ===================================================================
// Interface
// ===================================================================

// Adds up the squares of the samples and publishes their mean after LEVEL_FRAMES. Takes a constant time per sample and neither waits nor allocates.
static void measure_level(const uint8_t *pcm, size_t len)
{
    static uint64_t sum[RADIO_CHANNELS];
    static int frames;
    int16_t frame[RADIO_CHANNELS];
    for (; len >= sizeof frame; pcm += sizeof frame, len -= sizeof frame)
    {
        memcpy(frame, pcm, sizeof frame);
        for (int c = 0; c < RADIO_CHANNELS; c++)
            sum[c] += (uint32_t)(frame[c] * frame[c]);
        if (++frames < LEVEL_FRAMES)
            continue;
        frames = 0;
        for (int c = 0; c < RADIO_CHANNELS; c++)
        {
            const uint32_t power = (uint32_t)(sum[c] / LEVEL_FRAMES);
            if (power > s_power[c])
                s_power[c] = power;
            sum[c] = 0;
        }
    }
}

void radio_level_take(uint32_t power[RADIO_CHANNELS])
{
    for (int c = 0; c < RADIO_CHANNELS; c++)
    {
        power[c] = s_power[c];
        s_power[c] = 0;
    }
}

size_t radio_pcm_read(uint8_t *dst, size_t len)
{
    size_t n = xStreamBufferReceive(s_pcm, dst, len, 0);
    measure_level(dst, n);
    if (n < len && s_pcm_running && s_playing && !s_last)
        s_pcm_gaps++;
    if (n > 0)
        s_pcm_running = true;
    return n;
}

static void wake_net_task(void)
{
    xTaskNotifyGive(s_net_task);
}

void radio_play(const char *url, bool https)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_url, sizeof s_url, "%s", url);
    s_https = https;
    s_card = false;
    s_want = true;
    s_gen++;
    xSemaphoreGive(s_lock);
    wake_net_task();
}

void radio_play_card(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_card = true;
    s_want = true;
    s_gen++;
    xSemaphoreGive(s_lock);
    wake_net_task();
}

void radio_stop(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_want = false;
    s_gen++;
    xSemaphoreGive(s_lock);
    wake_net_task();
}

void radio_card_status(player_status_t *st)
{
    player_get_status(st, s_gen);
}

int radio_failure(void)
{
    return s_want && !s_playing && s_phase == NET_FAILED ? s_err_key : RADIO_NO_ERROR;
}

void radio_get_status(radio_status_t *st)
{
    memset(st, 0, sizeof *st);
    net_phase_t ph = s_phase;
    if (!s_want)
        st->state = RADIO_STATE_STOPPED;
    else if (s_playing)
        st->state = RADIO_STATE_PLAYING;
    else if (ph == NET_FAILED)
        st->state = RADIO_STATE_ERROR;
    else if (ph == NET_RECEIVING)
        st->state = RADIO_STATE_BUFFERING;
    else
        st->state = RADIO_STATE_CONNECTING;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strcpy(st->title, s_title);
    strcpy(st->name, s_name);
    xSemaphoreGive(s_lock);
    if (s_card)
    {
        player_line(st->title, sizeof st->title);
        st->name[0] = 0;
    }
    st->error = s_err_key;
    dec_stats_t ds;
    dec_get_stats(&ds);
    st->bitrate_kbps = ds.bitrate_kbps;
    st->sample_rate = ds.sample_rate;
    st->channels = ds.channels;
    st->frames = ds.frames;
    st->dec_errors = ds.errors;
    st->rebuffers = s_rebuffers;
    st->pcm_gaps = s_pcm_gaps;
    st->buf_pct = (int)(xStreamBufferBytesAvailable(s_comp) * 100 / COMP_BUF_SIZE);
}

void radio_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    // Get the large buffers right at start-up, before the heap is fragmented
    s_comp = xStreamBufferCreate(COMP_BUF_SIZE, 1);
    s_pcm = xStreamBufferCreate(PCM_BUF_SIZE, 1);
    if (!s_lock || !s_comp || !s_pcm)
    {
        ESP_LOGE(TAG, "kein Speicher für die Puffer");
        abort();
    }
    player_init(wake_net_task);
    // Decoder on core 1 - core 0 belongs to Wi-Fi and Bluetooth
    if (xTaskCreatePinnedToCore(dec_task, "radio_dec", DEC_STACK, NULL, 7, NULL, 1) != pdPASS ||
        xTaskCreatePinnedToCore(net_task, "radio_net", NET_STACK, NULL, 5, &s_net_task, 1) != pdPASS)
    {
        ESP_LOGE(TAG, "kein Speicher für die Tasks");
        abort();
    }
}
