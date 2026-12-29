// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "app.h"
#include "board.h"
#include "flash.h"
#include "gfx.h"
#include "host.h"
#include "lcd.h"
#include "pages.h"
#include "settings.h"
#include "stations.h"
#include "touch.h"
#include "ui.h"
#include "utf8.h"
#include "web.h"

#define COUNT(a)    ((int)(sizeof(a) / sizeof((a)[0])))
#define STACK_BYTES (256 * 1024) ///< stack of the controller
#define TAP_MS      600          ///< time after which a simulated touch has been evaluated
#define UNDRAWN     0xF81F       ///< colour of a pixel that the present page has not drawn yet, no page uses it
#define EPOCH_2026  1798314420   ///< 26 December 2026, 20:47 in Central Europe
#define LONG_MAX    8            ///< texts that may be cut off
#define PRESS_MS    200          ///< time after which a movement of the finger has been evaluated
#define BRIEF_MS    60           ///< duration of a touch that is too short for the calibration
#define START_MS    400          ///< time from the start to the first picture

host_t g_host = {
    .calibrated = true,
    .net = NET_CONNECTED,
    .rssi = -55,
    .credentials = true,
    .bt = BT_STREAMING,
    .radio = { .state = RADIO_STATE_STOPPED, .error = RADIO_NO_ERROR },
    .time = EPOCH_2026,
    .card = SD_READABLE,
    .card_files = 123,
    .free_heap = 60000,
};

static uint16_t s_picture[LCD_HEIGHT][LCD_WIDTH]; ///< content of the display
static uint8_t s_times[LCD_HEIGHT][LCD_WIDTH];    ///< transfers of every pixel since the last check
static long s_pixels;                             ///< pixels transferred since the last query
static const char *s_scene;                       ///< name of the present scene
static const char *s_folder;                      ///< destination of the pictures
static bool s_shot;                               ///< the scene has written a picture
static text_lang_t s_lang;

static int s_problems;               ///< faults of the present scene
static const char *s_long[LONG_MAX]; ///< texts that may be cut off
static int s_nlong;

static void problem(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    fprintf(stderr, "%s/%s: ", s_lang == LANG_DE ? "de" : "en", s_scene);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
    s_problems++;
}

void host_expect(bool ok, const char *what)
{
    if (!ok)
        problem("nicht erfüllt: %s", what);
}

void host_long_text(const char *s)
{
    if (s_nlong == LONG_MAX)
        exit(1);
    s_long[s_nlong++] = s;
}

text_lang_t host_language(void)
{
    return s_lang;
}

long host_pixels(void)
{
    const long n = s_pixels;
    s_pixels = 0;
    return n;
}

// Reports pixels that have been transferred more than once since the last check. After a page has been drawn completely, every pixel must have been transferred.
static void check_transfers(const char *what, bool complete)
{
    int missing = 0, repeated = 0, first = -1;
    for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++)
    {
        const int times = s_times[i / LCD_WIDTH][i % LCD_WIDTH];
        missing += complete && times == 0;
        repeated += times > 1;
        if (first < 0 && (times > 1 || (complete && times == 0)))
            first = i;
    }
    memset(s_times, 0, sizeof s_times);
    if (first >= 0)
        problem("%s: %d Pixel mehrfach und %d gar nicht übertragen, zuerst bei %d, %d", what, repeated, missing, first % LCD_WIDTH, first / LCD_WIDTH);
}

static void redraw(int a, int b)
{
    ui_redraw();
}

void host_expect_complete(const char *what)
{
    static uint16_t before[LCD_HEIGHT][LCD_WIDTH];
    memcpy(before, s_picture, sizeof before);
    for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++)
        s_picture[i / LCD_WIDTH][i % LCD_WIDTH] = UNDRAWN;
    ui_post(redraw, 0, 0);
    host_run(300);
    host_expect(memcmp(before, s_picture, sizeof before) == 0, what);
}

void host_shot(const char *suffix)
{
    char path[512];
    int undrawn = 0;
    for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++)
        undrawn += s_picture[i / LCD_WIDTH][i % LCD_WIDTH] == UNDRAWN;
    if (undrawn)
        problem("%d Pixel sind nicht gezeichnet", undrawn);
    snprintf(path, sizeof path, "%s/%s%s.raw", s_folder, s_scene, suffix);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(s_picture, sizeof s_picture, 1, f) != 1 || fclose(f) != 0)
    {
        perror(path);
        exit(1);
    }
    s_shot = true;
}

// ===================================================================
// Time, tasks and queue
// ===================================================================

static int64_t s_now_us = 1000000;      ///< simulated time since power-on
static int64_t s_until_us;              ///< the scene continues at this time
static ucontext_t s_main, s_controller; ///< the scene and the controller of the firmware take turns
static TaskFunction_t s_fn;             ///< function of the controller
static bool s_controller_runs;          ///< it is the turn of the controller

int64_t esp_timer_get_time(void)
{
    return s_now_us;
}

void vTaskDelay(TickType_t ticks)
{
    if (!s_controller_runs)
    {
        // The web server waits for a browser in real time, the controller continues meanwhile
        host_run((int)ticks);
        usleep(ticks * 1000);
        return;
    }
    check_transfers("ein Umlauf der Steuerung", false);
    s_now_us += (int64_t)ticks * 1000;
    if (s_now_us >= s_until_us)
        swapcontext(&s_controller, &s_main);
}

static void controller(void)
{
    s_fn(NULL);
}

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack, void *arg, UBaseType_t prio, TaskHandle_t *handle, BaseType_t core)
{
    s_fn = fn;
    getcontext(&s_controller);
    s_controller.uc_stack.ss_sp = malloc(STACK_BYTES);
    s_controller.uc_stack.ss_size = STACK_BYTES;
    s_controller.uc_link = &s_main;
    makecontext(&s_controller, controller, 0);
    return pdPASS;
}

void host_run(int ms)
{
    s_until_us = s_now_us + (int64_t)ms * 1000;
    s_controller_runs = true;
    swapcontext(&s_main, &s_controller);
    s_controller_runs = false;
}

struct host_queue
{
    unsigned len, size, first, count;
    unsigned char *items;
};

QueueHandle_t xQueueCreate(UBaseType_t len, UBaseType_t size)
{
    QueueHandle_t q = calloc(1, sizeof *q);
    *q = (struct host_queue){ .len = len, .size = size, .items = malloc((size_t)len * size) };
    return q;
}

BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t wait)
{
    if (q->count == q->len)
        return pdFALSE;
    memcpy(q->items + (q->first + q->count++) % q->len * q->size, item, q->size);
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t wait)
{
    if (q->count == 0)
        vTaskDelay(wait);
    if (q->count == 0)
        return pdFALSE;
    memcpy(item, q->items + q->first * q->size, q->size);
    q->first = (q->first + 1) % q->len;
    q->count--;
    return pdTRUE;
}

static void tap(int x, int y)
{
    ui_simulate_tap(x, y);
}

void host_tap(int x, int y)
{
    ui_post(tap, x, y);
    host_run(TAP_MS);
}

void esp_restart(void)
{
    exit(0);
}

uint32_t esp_get_free_heap_size(void)
{
    return g_host.free_heap;
}

// ===================================================================
// Stored values
// ===================================================================

static struct
{
    char key[16];
    char value[64];
    size_t len;
} s_nvs[32];

static int nvs_find(const char *key)
{
    for (int i = 0; i < COUNT(s_nvs); i++)
    {
        if (strcmp(s_nvs[i].key, key) == 0)
        {
            return i;
        }
    }
    return -1;
}

static esp_err_t nvs_get(const char *key, void *data, size_t *len)
{
    const int i = nvs_find(key);
    if (i < 0 || s_nvs[i].len > *len)
        return ESP_ERR_NVS_NOT_FOUND;
    memcpy(data, s_nvs[i].value, s_nvs[i].len);
    *len = s_nvs[i].len;
    return ESP_OK;
}

static esp_err_t nvs_put(const char *key, const void *data, size_t len)
{
    int i = nvs_find(key);
    if (i < 0)
        i = nvs_find("");
    if (i < 0 || len > sizeof s_nvs[0].value || strlen(key) >= sizeof s_nvs[0].key)
        return ESP_FAIL;
    strcpy(s_nvs[i].key, key);
    memcpy(s_nvs[i].value, data, len);
    s_nvs[i].len = len;
    return ESP_OK;
}

esp_err_t nvs_flash_init(void)
{
    return ESP_OK;
}

esp_err_t nvs_flash_erase(void)
{
    return ESP_OK;
}

esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *h)
{
    *h = 1;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t h)
{
    return ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
    const int i = nvs_find(key);
    if (i < 0)
        return ESP_ERR_NVS_NOT_FOUND;
    s_nvs[i].key[0] = 0;
    return ESP_OK;
}

esp_err_t nvs_get_i8(nvs_handle_t h, const char *key, int8_t *v)
{
    size_t len = sizeof *v;
    return nvs_get(key, v, &len);
}

esp_err_t nvs_set_i8(nvs_handle_t h, const char *key, int8_t v)
{
    return nvs_put(key, &v, sizeof v);
}

esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *data, size_t *len)
{
    return nvs_get(key, data, len);
}

esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *data, size_t len)
{
    return nvs_put(key, data, len);
}

esp_err_t nvs_get_str(nvs_handle_t h, const char *key, char *s, size_t *len)
{
    return nvs_get(key, s, len);
}

esp_err_t nvs_set_str(nvs_handle_t h, const char *key, const char *s)
{
    return nvs_put(key, s, strlen(s) + 1);
}

// ===================================================================
// Display and touch
// ===================================================================

void lcd_blit(int x, int y, int w, int h, const uint16_t *px)
{
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > LCD_WIDTH || y + h > LCD_HEIGHT)
    {
        fprintf(stderr, "Bereich %d, %d, %d x %d liegt außerhalb des Bildes\n", x, y, w, h);
        exit(1);
    }
    for (int row = 0; row < h; row++)
    {
        for (int i = 0; i < w; i++)
        {
            s_picture[y + row][x + i] = (uint16_t)(px[row * w + i] << 8 | px[row * w + i] >> 8);
            s_times[y + row][x + i] += s_times[y + row][x + i] < UINT8_MAX;
        }
    }
    s_pixels += (long)w * h;
}

bool lcd_read_row(int y, uint16_t *px)
{
    memcpy(px, s_picture[y], sizeof s_picture[y]);
    return !g_host.unreadable;
}

void lcd_apply_colors(void)
{
}

void lcd_backlight(int percent)
{
}

static touch_sample_t s_touch; ///< the finger, positions in pixels take the place of the raw values

static void press(int x, int y, int ms)
{
    s_touch = (touch_sample_t){ .x = (uint16_t)x, .y = (uint16_t)y, .pressed = true };
    host_run(ms);
}

void host_press(int x, int y)
{
    press(x, y, PRESS_MS);
}

void host_release(void)
{
    s_touch.pressed = false;
    host_run(PRESS_MS);
}

void host_touch_briefly(int x, int y)
{
    press(x, y, BRIEF_MS);
    host_release();
}

void touch_read(touch_sample_t *t)
{
    *t = s_touch;
}

void touch_map(const touch_sample_t *t, int *x, int *y)
{
    *x = t->x;
    *y = t->y;
}

bool touch_calibrated(void)
{
    return g_host.calibrated;
}

bool touch_calibrate(const touch_point_t points[TOUCH_CALIB_POINTS])
{
    g_host.calibrated = true;
    return true;
}

// ===================================================================
// Checks, called instead of the functions of the firmware
// ===================================================================

void __real_ui_show(ui_page_id_t page);

// Returns whether all pixels of a text lie in a field of the height h, whose first row is top rows above the line of text.
static bool ink_inside(const font_t *f, int top, int h, const char *s)
{
    while (*s)
    {
        const unsigned char c = (unsigned char)*s++;
        unsigned cp = c;
        if (c >= 0xC0)
        {
            cp = c & (c >= 0xE0 ? 0x0F : 0x1F);
            for (; (*s & 0xC0) == 0x80; s++)
                cp = cp << 6 | (*s & 0x3F);
        }
        for (int i = 0; i < f->count; i++)
        {
            const glyph_t *g = &f->glyphs[i];
            if (g->cp == cp && g->h > 0 && (top + g->yo < 0 || top + g->yo + g->h > h))
                return false;
        }
    }
    return true;
}

// Reports a character that the font does not have, the display shows "?" in its place.
static void check_characters(const font_t *f, const char *s)
{
    for (const char *p = s; *p;)
    {
        const uint32_t cp = utf8_next(&p);
        int i = 0;
        while (i < f->count && f->glyphs[i].cp != cp)
            i++;
        if (i == f->count)
            problem("\"%s\": U+%04X fehlt in der Schrift", s, (unsigned)cp);
    }
}

void __wrap_ui_show(ui_page_id_t page);
const ui_page_t *__real_pages_get(ui_page_id_t page);
const ui_page_t *__wrap_pages_get(ui_page_id_t page);
void __real_gfx_text(int x, int y, int w, int h, int base, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s);
void __wrap_gfx_text(int x, int y, int w, int h, int base, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s);
void __real_gfx_text_wrap(int x, int y, int w, int line_h, int max_lines, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s);
void __wrap_gfx_text_wrap(int x, int y, int w, int line_h, int max_lines, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s);

static bool may_be_long(const char *s)
{
    for (int i = 0; i < s_nlong; i++)
    {
        if (strstr(s_long[i], s))
        {
            return true;
        }
    }
    return false;
}

void __wrap_ui_show(ui_page_id_t page)
{
    for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++)
        s_picture[i / LCD_WIDTH][i % LCD_WIDTH] = UNDRAWN;
    __real_ui_show(page);
}

static const ui_page_t *s_drawn; ///< the page that is being drawn

static void draw_checked(void)
{
    check_transfers("vor dem Aufbau der Seite", false);
    s_drawn->draw();
    check_transfers(s_drawn->name, true);
}

// Returns the page with a function for drawing that checks the transfers.
const ui_page_t *__wrap_pages_get(ui_page_id_t page)
{
    static ui_page_t copy[PAGE_COUNT];
    s_drawn = __real_pages_get(page);
    copy[page] = *s_drawn;
    copy[page].draw = draw_checked;
    return &copy[page];
}

void __wrap_gfx_text(int x, int y, int w, int h, int base, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s)
{
    if (gfx_text_width(f, s) > w && !may_be_long(s))
        problem("\"%s\" ist %d statt höchstens %d Pixel breit", s, gfx_text_width(f, s), w);
    if (!ink_inside(f, base - f->ascent - y, h, s))
        problem("\"%s\" ragt oben oder unten aus dem Feld", s);
    check_characters(f, s);
    __real_gfx_text(x, y, w, h, base, f, fg, bg, align, s);
}

void __wrap_gfx_text_wrap(int x, int y, int w, int line_h, int max_lines, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s)
{
    char line[256] = "";
    int lines = 1;
    for (const char *p = s; *p;)
    {
        const size_t n = strcspn(p, " "), old = strlen(line);
        snprintf(line + old, sizeof line - old, "%s%.*s", old ? " " : "", (int)n, p);
        if (gfx_text_width(f, line) > w)
        {
            snprintf(line, sizeof line, "%.*s", (int)n, p);
            lines++;
        }
        p += n;
        while (*p == ' ')
            p++;
    }
    if (lines > max_lines && !may_be_long(s))
        problem("\"%s\" braucht %d statt höchstens %d Zeilen", s, lines, max_lines);
    check_characters(f, s);
    __real_gfx_text_wrap(x, y, w, line_h, max_lines, f, fg, bg, align, s);
}

time_t __wrap_time(time_t *t);

time_t __wrap_time(time_t *t)
{
    return g_host.time;
}

// ===================================================================
// Wi-Fi, sound and card
// ===================================================================

net_state_t net_state(void)
{
    return g_host.net;
}

int net_rssi(void)
{
    return g_host.net == NET_CONNECTED ? g_host.rssi : 0;
}

bool net_has_credentials(void)
{
    return g_host.credentials;
}

void net_start_ap(void)
{
    g_host.net = NET_AP;
}

void net_stop_ap(void)
{
    g_host.net = g_host.credentials ? NET_CONNECTED : NET_OFF;
}

const char *net_mac(void)
{
    return "AA:BB:CC:00:11:22";
}

net_try_t net_try_state(void)
{
    return g_host.attempt;
}

const char *net_address(void)
{
    return g_host.net == NET_CONNECTED ? "192.168.1.23" : "";
}

void net_try_credentials(const char *ssid, const char *pass)
{
    g_host.attempt = NET_TRY_RUNNING;
    if (g_host.on_join)
        g_host.on_join(ssid, pass);
}

int net_scan(net_ap_t *out, int max)
{
    static const net_ap_t found[LANG_COUNT][4] = {
        { { "Beispiel-WLAN", -52, true }, { "Musternetz \"5G\"", -61, true }, { "Gäste", -70, false }, { "WLAN mit einem sehr langen Namen", -82, true } },
        { { "Example Wi-Fi", -52, true }, { "Sample network \"5G\"", -61, true }, { "Guests", -70, false }, { "Wi-Fi network with a longer name", -82, true } },
    };
    const int n = COUNT(found[0]) < max ? COUNT(found[0]) : max;
    memcpy(out, found[s_lang], (size_t)n * sizeof *out);
    return n;
}

// Only one of the programs contains the real web server.
bool __attribute__((weak)) web_start(void)
{
    return true;
}

static audio_output_t s_output;

void audio_out_init(bt_pcm_cb_t pcm, bt_key_cb_t keys, bt_vol_cb_t bt_volume)
{
}

void audio_out_select(audio_output_t out)
{
    s_output = out;
}

void audio_out_volume(int step)
{
}

bool audio_out_ready(audio_output_t out)
{
    return s_output == out && !g_host.output_fails;
}

void audio_out_status(audio_status_t *st)
{
    *st = (audio_status_t){ .active = s_output, .wanted = s_output, .failed = s_output != OUT_NONE && g_host.output_fails };
}

const char *audio_out_name(audio_output_t out)
{
    return "";
}

void radio_play(const char *url, bool https)
{
    if (g_host.on_play)
        g_host.on_play(url, https);
}

void radio_stop(void)
{
    if (g_host.on_play)
        g_host.on_play(NULL, false);
}

size_t radio_pcm_read(uint8_t *dst, size_t len)
{
    return 0;
}

void radio_get_status(radio_status_t *st)
{
    *st = g_host.radio;
}

int radio_failure(void)
{
    return g_host.radio.state == RADIO_STATE_ERROR ? g_host.radio.error : RADIO_NO_ERROR;
}

void radio_level_take(uint32_t power[RADIO_CHANNELS])
{
    for (int i = 0; i < RADIO_CHANNELS; i++)
        power[i] = g_host.level[i] ? 1u << (15 + g_host.level[i]) : 0;
}

bt_state_t bt_audio_state(void)
{
    return g_host.bt;
}

uint32_t bt_audio_streaming_ms(void)
{
    return g_host.bt == BT_STREAMING ? 60000 : 0;
}

const char *bt_audio_peer_name(void)
{
    return g_host.peer;
}

void bt_audio_poll(void)
{
}

void bt_audio_scan_start(void)
{
    g_host.scanning = true;
    if (g_host.on_scan)
        g_host.on_scan(true);
}

void bt_audio_scan_stop(void)
{
    g_host.scanning = false;
    if (g_host.on_scan)
        g_host.on_scan(false);
}

bool bt_audio_scanning(void)
{
    return g_host.scanning;
}

int bt_audio_scan_results(bt_dev_t *out, int max)
{
    const int n = g_host.nfound < max ? g_host.nfound : max;
    memcpy(out, g_host.found, (size_t)n * sizeof *out);
    return n;
}

void bt_audio_set_volume(int step)
{
}

int bt_audio_volume_take(void)
{
    return -1;
}

void bt_audio_select(const bt_dev_t *dev)
{
    strcpy(g_host.peer, dev->name);
    g_host.bt = BT_CONNECTING;
    if (g_host.on_select)
        g_host.on_select();
}

void bt_audio_forget(void)
{
    g_host.peer[0] = 0;
    g_host.bt = BT_NO_DEVICE;
    if (g_host.on_select)
        g_host.on_select();
}

sd_state_t sdcard_state(void)
{
    return g_host.card;
}

int sdcard_mp3_files(void)
{
    return g_host.card_files;
}

// ===================================================================
// Program
// ===================================================================

void host_stations(const station_t *list, int count)
{
    static const station_t empty;
    bool ok = stations_replace_begin();
    for (int i = 0; i < STATIONS_SLOTS; i++)
        ok = ok && stations_replace_put(i, i < count ? &list[i] : &empty);
    if (!ok || !stations_replace_commit())
        exit(1);
}

static void run(const scene_t *scene)
{
    s_scene = scene->name;
    strcpy(g_host.peer, s_lang == LANG_DE ? "Wohnzimmer" : "Living room");
    flash_create();
    settings_init();
    stations_init();
    settings_set_language(s_lang);
    if (scene->prepare)
        scene->prepare();
    app_init();
    ui_start();
    host_run(START_MS);
    if (scene->run)
        scene->run();
    if (!s_shot)
        host_shot("");
    // Drawing the calibration again starts it from the first cross
    if (ui_current() != PAGE_CALIBRATE)
        host_expect_complete("das letzte Bild gleicht dem vollständig gezeichneten");
}

int main(int argc, char **argv)
{
    if (argc != 4)
    {
        for (int i = 0; i < g_nscenes; i++)
            puts(g_scenes[i].name);
        return 0;
    }
    s_lang = strcmp(argv[1], "de") == 0 ? LANG_DE : LANG_EN;
    s_folder = argv[3];
    for (int i = 0; i < g_nscenes; i++)
    {
        if (strcmp(g_scenes[i].name, argv[2]) == 0)
        {
            run(&g_scenes[i]);
            return s_problems > 0;
        }
    }
    fprintf(stderr, "Unbekannte Szene %s\n", argv[2]);
    return 1;
}
