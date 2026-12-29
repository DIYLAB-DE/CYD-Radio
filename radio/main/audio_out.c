// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdatomic.h>
#include <string.h>
#include "driver/i2s_std.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "audio_out.h"
#include "board.h"
#include "bt_audio.h"
#include "decoder.h"

#define TASK_PRIO   8    ///< above the controller task on the same core: a new selection takes effect before the controller continues
#define TASK_CORE   1    ///< core of the controller task
#define STACK_SIZE  4096 ///< stack of the audio task, starting Bluetooth needs the most
#define CHUNK       256  ///< frames per DMA buffer, 5.8 ms
#define DMA_BUFFERS 4    ///< DMA buffers of I2S
#define DMA_WAIT_MS 100  ///< longest wait for a free DMA buffer
#define FADE_CHUNKS 20   ///< upper limit for fading out the sound
#define FADE_MS     150  ///< time in which Bluetooth fetches the end of the sound
#define STALE_READS 16   ///< chunks discarded at most when an output opens, more than the source can hold

#define GAIN_FULL (1 << 16) ///< gain that leaves the sound unchanged
#define GAIN_STEP 64        ///< change of the gain per frame, the full range takes 23 ms

#define I2S_CHUNK (CHUNK / 2) ///< frames converted at a time for I2S

#define RATE_SETTLE_US 200000  ///< the measurement of the rate starts this long after opening, filling the DMA buffers is over by then
#define RATE_WINDOW_US 1000000 ///< duration of a measurement of the rate
#define RATE_STALE_MS  500     ///< without delivery for this long, the rate is 0

static const char *TAG = "audio";
static TaskHandle_t s_task;
static bt_pcm_cb_t s_source;
static bt_key_cb_t s_keys;
static bt_vol_cb_t s_bt_volume;

// Requests, written by the controller task
static _Atomic audio_output_t s_wanted = OUT_NONE;
static volatile int s_level; ///< gain of the selected volume step
static volatile bool s_mute;

// State, written by the audio task and by the interrupts and callbacks of the open output
static volatile audio_output_t s_active = OUT_NONE;
static volatile bool s_failed;
static volatile bool s_counting;    ///< missing buffers count, false while an output opens or closes
static volatile uint32_t s_gaps;    ///< buffers that were not filled in time
static volatile bool s_bt_silent;   ///< Bluetooth has fetched the end of the sound
static volatile int s_rate;         ///< frames per second in the last measurement
static volatile uint32_t s_rate_ms; ///< time of the last delivery
static int64_t s_rate_start;        ///< start of the current measurement in us
static int s_rate_frames;           ///< frames in the current measurement, -1 before the first one
static int s_gain;                  ///< gain that the last frame was given. Used by whichever side supplies the open output

static int16_t s_pcm[2 * CHUNK];         ///< sound of a chunk, left and right alternating
static int32_t s_i2s_out[2 * I2S_CHUNK]; ///< values for the external DAC, left and right alternating

// ===================================================================
// Measurement of the delivered rate
// ===================================================================

static void rate_reset(void)
{
    s_rate = 0;
    s_rate_frames = -1;
    s_rate_start = esp_timer_get_time() + RATE_SETTLE_US;
}

// Every measurement starts and ends with a delivery, so that the size of the buffers does not distort it.
static void rate_count(int frames)
{
    const int64_t now = esp_timer_get_time();
    s_rate_ms = (uint32_t)(now / 1000);
    if (now < s_rate_start)
        return;
    if (s_rate_frames < 0)
    {
        s_rate_frames = 0;
        s_rate_start = now;
    }
    else if (now - s_rate_start >= RATE_WINDOW_US)
    {
        s_rate = (int)((int64_t)s_rate_frames * 1000000 / (now - s_rate_start));
        s_rate_frames = 0;
        s_rate_start = now;
    }
    s_rate_frames += frames;
}

// ===================================================================
// Sound and volume
// ===================================================================

// Fetches sound and fills the rest with silence.
static void fetch(int16_t *pcm, int frames)
{
    const size_t len = (size_t)frames * 2 * sizeof(int16_t);
    const size_t n = s_source((uint8_t *)pcm, len);
    if (n < len)
        memset((uint8_t *)pcm + n, 0, len - n);
}

// Discards what the source still holds from the time before the output was open.
static void discard_stale(void)
{
    for (int i = 0; i < STALE_READS && s_source((uint8_t *)s_pcm, sizeof s_pcm) > 0; i++)
    {
    }
}

// Gain per volume step: 2.1 dB from one step to the next, 65536 * 10^(-2.1 * (20 - step) / 20). Step 0 is silence.
static const int s_levels[VOLUME_MAX + 1] = { 0, 663, 844, 1075, 1369, 1744, 2221, 2828, 3601, 4586, 5841, 7438, 9473, 12064, 15363, 19565, 24916, 31731, 40409, 51461, 65536 };

static int gain_for(int level)
{
    return s_mute ? 0 : level;
}

// Moves the gain of the next frame towards the target, so that a change of the volume does not click.
static inline int next_gain(int gain, int target)
{
    if (gain < target)
        return target - gain > GAIN_STEP ? gain + GAIN_STEP : target;
    return gain - target > GAIN_STEP ? gain - GAIN_STEP : target;
}

// ===================================================================
// External DAC on I2S
// ===================================================================

static i2s_chan_handle_t s_i2s;

static bool IRAM_ATTR i2s_gap(i2s_chan_handle_t handle, i2s_event_data_t *event, void *arg)
{
    if (s_counting)
        s_gaps++;
    return false;
}

// Applies the volume with the full resolution of the DAC and passes the chunk on.
static void i2s_write(int target)
{
    int gain = s_gain;
    for (int start = 0; start < CHUNK; start += I2S_CHUNK)
    {
        const int16_t *in = s_pcm + 2 * start;
        for (int i = 0; i < I2S_CHUNK; i++)
        {
            gain = next_gain(gain, target);
            s_i2s_out[2 * i] = in[2 * i] * gain;
            s_i2s_out[2 * i + 1] = in[2 * i + 1] * gain;
        }
        i2s_channel_write(s_i2s, s_i2s_out, sizeof s_i2s_out, NULL, DMA_WAIT_MS);
    }
    s_gain = gain;
}

static bool i2s_open(void)
{
    const i2s_pins_t *p = &board_info()->board->i2s;
    i2s_chan_config_t ccfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    ccfg.dma_desc_num = DMA_BUFFERS;
    ccfg.dma_frame_num = CHUNK;
    ccfg.auto_clear_after_cb = true;
    const i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(DEC_OUT_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = { .mclk = I2S_GPIO_UNUSED, .bclk = p->bclk, .ws = p->lrc, .dout = p->din, .din = I2S_GPIO_UNUSED },
    };
    const i2s_event_callbacks_t callbacks = { .on_send_q_ovf = i2s_gap };
    esp_err_t e = i2s_new_channel(&ccfg, &s_i2s, NULL);
    if (e != ESP_OK)
    {
        ESP_LOGE(TAG, "I2S startet nicht: %s", esp_err_to_name(e));
        return false;
    }
    board_i2s_pins(true);
    e = i2s_channel_init_std_mode(s_i2s, &cfg);
    if (e == ESP_OK)
        e = i2s_channel_register_event_callback(s_i2s, &callbacks, NULL);
    if (e == ESP_OK)
        e = i2s_channel_enable(s_i2s);
    if (e == ESP_OK)
        return true;
    i2s_del_channel(s_i2s);
    board_i2s_pins(false);
    ESP_LOGE(TAG, "I2S startet nicht: %s", esp_err_to_name(e));
    return false;
}

static void i2s_close(void)
{
    memset(s_pcm, 0, sizeof s_pcm);
    for (int i = 0; i <= DMA_BUFFERS; i++)
        i2s_write(0);
    i2s_channel_disable(s_i2s);
    i2s_del_channel(s_i2s);
    board_i2s_pins(false);
}

// ===================================================================
// Bluetooth
// ===================================================================

static size_t bt_pcm(uint8_t *dst, size_t len)
{
    int16_t *pcm = (int16_t *)dst;
    const int frames = (int)(len / (2 * sizeof(int16_t)));
    const int level = s_level;
    const int target = s_active == OUT_BLUETOOTH ? gain_for(level > 0 && bt_audio_volume_remote() ? GAIN_FULL : level) : 0;
    int gain = s_gain;
    rate_count(frames);
    fetch(pcm, frames);
    for (int i = 0; i < frames; i++)
    {
        gain = next_gain(gain, target);
        pcm[2 * i] = (int16_t)((pcm[2 * i] * gain + GAIN_FULL / 2) >> 16);
        pcm[2 * i + 1] = (int16_t)((pcm[2 * i + 1] * gain + GAIN_FULL / 2) >> 16);
    }
    s_gain = gain;
    s_bt_silent = gain == 0;
    return (size_t)frames * 2 * sizeof(int16_t);
}

static void bt_close(void)
{
    s_bt_silent = false;
    for (int ms = 0; ms < FADE_MS && !s_bt_silent; ms += portTICK_PERIOD_MS)
        vTaskDelay(1);
    bt_audio_deinit();
}

// ===================================================================
// Audio task
// ===================================================================

// Supplies I2S with one chunk.
static void play(int target)
{
    fetch(s_pcm, CHUNK);
    i2s_write(target);
    rate_count(CHUNK);
}

static bool open_output(audio_output_t out)
{
    bool ok = false;
    discard_stale();
    s_gain = 0;
    s_gaps = 0;
    rate_reset();
    switch (out)
    {
    case OUT_I2S: ok = i2s_open(); break;
    case OUT_BLUETOOTH: ok = bt_audio_init(bt_pcm, s_keys, s_bt_volume); break;
    default: break;
    }
    s_counting = ok;
    return ok;
}

static void close_output(audio_output_t out)
{
    s_counting = false;
    if (out == OUT_BLUETOOTH)
    {
        bt_close();
        return;
    }
    for (int i = 0; i < FADE_CHUNKS && s_gain > 0; i++)
        play(0);
    i2s_close();
}

static void audio_task(void *arg)
{
    for (;;)
    {
        // Read before s_wanted: the controller first selects the new output and then its volume, which must not reach the old output
        const int level = s_level;
        audio_output_t wanted = s_wanted;
        const audio_output_t active = s_active;
        if (wanted == active)
        {
            if (active == OUT_I2S)
                play(gain_for(level));
            else
                ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        if (active != OUT_NONE)
        {
            const unsigned heap = heap_caps_get_free_size(MALLOC_CAP_DEFAULT), block = heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT);
            s_active = OUT_NONE;
            close_output(active);
            // The console may have been silent while the output was open, so its results follow here
            ESP_LOGI(TAG, "%s geschlossen, zuletzt %d Werte/s, %u leere DMA-Puffer, frei %u, größter Block %u", audio_out_name(active), s_rate, (unsigned)s_gaps, heap, block);
        }
        else if (open_output(wanted))
        {
            s_failed = false;
            s_active = wanted;
            ESP_LOGI(TAG, "%s offen", audio_out_name(wanted));
        }
        else
        {
            s_failed = true;
            // A selection made in the meantime stays in force
            atomic_compare_exchange_strong(&s_wanted, &wanted, OUT_NONE);
        }
    }
}

// ===================================================================
// Requests and queries
// ===================================================================

void audio_out_init(bt_pcm_cb_t pcm, bt_key_cb_t keys, bt_vol_cb_t bt_volume)
{
    s_source = pcm;
    s_keys = keys;
    s_bt_volume = bt_volume;
    if (xTaskCreatePinnedToCore(audio_task, "audio", STACK_SIZE, NULL, TASK_PRIO, &s_task, TASK_CORE) != pdPASS)
        ESP_LOGE(TAG, "Tonausgabe nicht gestartet, zu wenig Speicher");
}

void audio_out_select(audio_output_t out)
{
    s_failed = false;
    s_wanted = out;
    if (s_task)
        xTaskNotifyGive(s_task);
}

void audio_out_volume(int step)
{
    s_level = s_levels[step];
}

void audio_out_mute(bool on)
{
    s_mute = on;
}

bool audio_out_muted(void)
{
    return s_mute;
}

bool audio_out_ready(audio_output_t out)
{
    return s_active == out && s_wanted == out;
}

void audio_out_status(audio_status_t *st)
{
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    st->active = s_active;
    st->wanted = s_wanted;
    st->failed = s_failed;
    const bool delivering = s_active != OUT_NONE && now - s_rate_ms < RATE_STALE_MS;
    st->rate = delivering ? s_rate : 0;
    st->gaps = s_gaps;
}

const char *audio_out_name(audio_output_t out)
{
    static const char *const names[OUT_COUNT] = { "aus", "I2S", "Bluetooth" };
    return names[out];
}
