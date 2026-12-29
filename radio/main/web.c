// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_attr.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "app.h"
#include "board.h"
#include "bt_audio.h"
#include "exchange.h"
#include "gfx.h"
#include "json.h"
#include "lcd.h"
#include "net.h"
#include "radio.h"
#include "sdcard.h"
#include "settings.h"
#include "stations.h"
#include "text.h"
#include "ui.h"
#include "wallclock.h"
#include "web.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

#define BUF_SIZE       1536          ///< buffer for requests and answers
#define HEAD_SIZE      200           ///< space for the head of an answer in front of its body
#define CHUNK_HEAD     8             ///< space for the length in front of a chunk
#define CHUNK_TAIL     2             ///< space for the line end behind it
#define BODY_MAX       480           ///< longest request body except for an import
#define PIECE_SIZE     1024          ///< bytes handed to the network at once
#define MEMORY_MIN     (24 * 1024)   ///< free memory in bytes below which the server sends nothing. Lies above the reserve of the Bluetooth output, so that sound comes first
#define SEND_TRIES     500           ///< attempts to send a piece, one every SEND_PAUSE_MS
#define SEND_PAUSE_MS  10            ///< time between two attempts
#define RECEIVE_TRIES  3             ///< a silent browser is waited for this many times, 5 seconds each
#define NETWORKS_MAX   12            ///< networks shown at most
#define SSID_MAX       32            ///< longest name of a network
#define PASSWORD_MIN   8             ///< shortest password of a protected network
#define PASSWORD_MAX   63            ///< longest password
#define ANSWER_MS      300           ///< time for the answer to reach the browser before the radio changes its network or restarts
#define SERVER_STACK   4096          ///< stack of the server task
#define SERVER_PRIO    3             ///< below everything that provides sound or serves the display
#define SERVER_SOCKETS 2             ///< connections at the same time, a further one replaces the one unused for the longest time
#define SERVER_BACKLOG 2             ///< connections waiting to be accepted
#define HEADER_MAX     2048          ///< longest head of a request, only its actual length is allocated
#define SHOT_ROWS      2             ///< rows of a screenshot read in one go. Each takes about 5 ms, during which the controller does nothing else
#define SHOT_RUN_MAX   128           ///< pixels in one group of a screenshot at most
#define SHOT_MS        20000         ///< a screenshot that takes longer than this is given up
#define MEMORY_TRIES   100           ///< a screenshot waits this many times SEND_PAUSE_MS for enough memory before the radio declines
#define GUARD_HEADER   "X-CYD-Radio" ///< header field every POST request must have. A page from another origin cannot send it without permission

static const char *TAG = "web";

/**
 * @brief A page in flash, compressed with gzip
 */
typedef struct
{
    const char *start; ///< first byte
    const char *end;   ///< behind the last byte
    char tag[12];      ///< checksum, lets the browser keep an unchanged page
} page_t;

extern const char setup_start[] asm("_binary_setup_html_gz_start");
extern const char setup_end[] asm("_binary_setup_html_gz_end");
extern const char radio_start[] asm("_binary_radio_html_gz_start");
extern const char radio_end[] asm("_binary_radio_html_gz_end");

static page_t s_setup_page = { setup_start, setup_end, "" }; ///< setup of the Wi-Fi
static page_t s_radio_page = { radio_start, radio_end, "" }; ///< operation of the radio

static httpd_handle_t s_server;
static SemaphoreHandle_t s_done; ///< given once the controller has finished a job
static unsigned s_import_id;     ///< number of the last import, belongs to its preview

// The server handles requests one after the other, all handlers share this buffer. It is in RTC memory, where one access takes about 0.7 µs. While the server waits for the controller, the buffer belongs to the job.
static RTC_SLOW_ATTR WORD_ALIGNED_ATTR char s_buf[BUF_SIZE];
static json_t s_json; ///< body of the answer under construction

// ===================================================================
// Sending
// ===================================================================

static bool setup_mode(void)
{
    return net_state() == NET_AP;
}

// Waits until the browser has received most of what was sent before and enough memory is free. This way, an answer never occupies more than about 4 KB.
static bool wait_for_space(httpd_req_t *req)
{
    const int fd = httpd_req_to_sockfd(req);
    for (int i = 0; fd >= 0 && i < SEND_TRIES; i++)
    {
        fd_set set;
        struct timeval now = { 0 };
        FD_ZERO(&set);
        FD_SET(fd, &set);
        if (esp_get_free_heap_size() >= MEMORY_MIN && lwip_select(fd + 1, NULL, &set, NULL, &now) == 1)
            return true;
        vTaskDelay(pdMS_TO_TICKS(SEND_PAUSE_MS));
    }
    ESP_LOGW(TAG, "Antwort abgebrochen, der Browser oder der Speicher ist blockiert");
    return false;
}

static esp_err_t send_bytes(httpd_req_t *req, const char *data, size_t len)
{
    while (len > 0)
    {
        if (!wait_for_space(req))
            return ESP_FAIL;
        const int n = httpd_send(req, data, len < PIECE_SIZE ? len : PIECE_SIZE);
        if (n <= 0)
            return ESP_FAIL;
        data += n;
        len -= (size_t)n;
    }
    return ESP_OK;
}

// Sends s_json with a head in front of it. The body must begin at HEAD_SIZE, both leave in one piece.
static esp_err_t send_json(httpd_req_t *req, const char *status)
{
    if (s_json.full)
    {
        ESP_LOGE(TAG, "Antwort auf %s passt nicht in den Puffer", req->uri);
        return ESP_FAIL;
    }
    const int n = snprintf(s_buf, HEAD_SIZE, "HTTP/1.1 %s\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nContent-Length: %u\r\n\r\n", status, (unsigned)s_json.len);
    char *const start = s_buf + HEAD_SIZE - n;
    memmove(start, s_buf, (size_t)n);
    return send_bytes(req, start, (size_t)n + s_json.len);
}

static void begin_json(void)
{
    json_begin(&s_json, s_buf + HEAD_SIZE, sizeof s_buf - HEAD_SIZE);
}

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *error)
{
    begin_json();
    json_add(&s_json, "{\"error\":\"%s\"}", error);
    return send_json(req, status);
}

// Begins an answer of unknown length, `more` contains further lines of the head.
static esp_err_t begin_chunks(httpd_req_t *req, const char *more)
{
    const int n = snprintf(s_buf, sizeof s_buf, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nTransfer-Encoding: chunked\r\n%s\r\n", more);
    return send_bytes(req, s_buf, (size_t)n);
}

static void begin_chunk(void)
{
    json_begin(&s_json, s_buf + CHUNK_HEAD, sizeof s_buf - CHUNK_HEAD - CHUNK_TAIL);
}

// Sends s_json as a chunk, an empty one ends the answer.
static esp_err_t send_chunk(httpd_req_t *req)
{
    char head[CHUNK_HEAD + 1];
    const int n = snprintf(head, sizeof head, "%x\r\n", (unsigned)s_json.len);
    char *const start = s_json.buf - n;
    memcpy(start, head, (size_t)n);
    memcpy(s_json.buf + s_json.len, "\r\n", CHUNK_TAIL);
    return s_json.full ? ESP_FAIL : send_bytes(req, start, (size_t)n + s_json.len + CHUNK_TAIL);
}

// Makes room for another part of up to `size` bytes, sends the chunk if necessary.
static esp_err_t reserve(httpd_req_t *req, size_t size)
{
    if (s_json.size - s_json.len > size)
        return ESP_OK;
    const esp_err_t e = send_chunk(req);
    begin_chunk();
    return e;
}

static esp_err_t end_chunks(httpd_req_t *req)
{
    if (s_json.len > 0 && send_chunk(req) != ESP_OK)
        return ESP_FAIL;
    begin_chunk();
    return send_chunk(req);
}

// ===================================================================
// Jobs for the controller
// ===================================================================

/**
 * @brief A function that runs in the controller task
 */
typedef void (*job_t)(int a, int b);

static job_t s_job;

static void run_job(int a, int b)
{
    s_job(a, b);
    xSemaphoreGive(s_done);
}

// Has a function executed in the controller task and waits for it. Returns false if the queue of the controller stays full.
static bool in_controller(job_t job, int a, int b)
{
    s_job = job;
    for (int i = 0; i < SEND_TRIES; i++)
    {
        if (ui_post(run_job, a, b))
        {
            xSemaphoreTake(s_done, portMAX_DELAY);
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(SEND_PAUSE_MS));
    }
    return false;
}

static const char *boolean(bool on)
{
    return on ? "true" : "false";
}

static void add_text(const char *name, const char *value)
{
    json_add(&s_json, ",\"%s\":", name);
    json_string(&s_json, value);
}

static int reception(void)
{
    const int rssi = net_rssi();
    return net_state() != NET_CONNECTED ? 0 : rssi >= RSSI_STRONG ? 3
                                          : rssi >= RSSI_GOOD     ? 2
                                                                  : 1;
}

// Writes everything the page shows permanently.
static void job_state(int a, int b)
{
    static const char *const joins[] = { "none", "running", "ok", "failed" };                                     // the order corresponds to net_try_t
    static const char *const states[] = { "plays", "waits", "problem" };                                          // the order corresponds to app_state_t
    static const char *const devices[] = { "off", "failed", "starting", "none", "connected", "waiting", "lost" }; // the order corresponds to app_device_t
    char first[APP_LINE_SIZE], second[APP_LINE_SIZE], name[STATION_NAME_SIZE];
    struct tm now;
    const app_state_t state = app_state(first, second);
    const int slot = app_station();
    app_station_name(name, NULL);
    begin_json();
    json_add(&s_json, "{\"language\":\"%s\",\"join\":\"%s\",\"list\":%u,\"wanted\":%s,\"state\":\"%s\",\"slot\":%d,\"favourite\":%s,\"volume\":%d", text_language_code(), joins[net_try_state()], stations_generation(), boolean(app_playing()), states[state],
             slot + 1, boolean(stations_favourite(slot)), app_volume(app_output()));
    json_add(&s_json, ",\"device\":\"%s\",\"scanning\":%s,\"reception\":%d,\"zone\":%d,\"brightness\":%d,\"rotated\":%s,\"card\":%s,\"shuffle\":%s", devices[app_device()], boolean(app_bt_ready() && bt_audio_scanning()), reception(), wallclock_zone(), settings_brightness(),
             boolean(settings_rotated()), boolean(app_card()), boolean(settings_shuffle()));
    // The local time in the time zone of the radio, missing as long as it is unknown
    if (wallclock_now(&now))
        json_add(&s_json, ",\"now\":\"%04d-%02d-%02dT%02d:%02d:%02d\"", now.tm_year + 1900, now.tm_mon + 1, now.tm_mday, now.tm_hour, now.tm_min, now.tm_sec);
    add_text("station", name);
    add_text("first", first);
    add_text("second", second);
    add_text("deviceName", app_device() > DEVICE_NONE ? bt_audio_peer_name() : "");
    if (state == APP_PLAYS)
    {
        radio_status_t st;
        radio_get_status(&st);
        json_add(&s_json, ",\"rate\":%d", st.bitrate_kbps);
        add_text("title", st.title[0] ? st.title : st.name);
    }
    json_add(&s_json, "}");
}

static void job_info(int a, int b)
{
    char card[APP_LINE_SIZE] = "";
    const sd_state_t state = sdcard_state();
    if (state == SD_READABLE)
        snprintf(card, sizeof card, text(TEXT_INFO_CARD_FILES), sdcard_mp3_files());
    else
        snprintf(card, sizeof card, "%s", text(state == SD_CHECKING ? TEXT_INFO_CARD_CHECKING : state == SD_NONE ? TEXT_INFO_CARD_NONE
                                                                                                                 : TEXT_INFO_CARD_BAD));
    begin_json();
    json_add(&s_json, "{\"version\":\"%s\",\"address\":\"%s\",\"mac\":\"%s\"", APP_VERSION, net_address(), net_mac());
    add_text("card", card);
    json_add(&s_json, "}");
}

static void address_text(const uint8_t bda[6], char text[18])
{
    snprintf(text, 18, "%02X:%02X:%02X:%02X:%02X:%02X", bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);
}

static void job_devices(int a, int b)
{
    bt_dev_t found[BT_SCAN_MAX];
    const int n = app_bt_ready() ? bt_audio_scan_results(found, BT_SCAN_MAX) : 0;
    begin_json();
    json_add(&s_json, "[");
    for (int i = 0; i < n; i++)
    {
        char address[18];
        address_text(found[i].bda, address);
        json_add(&s_json, "%s{\"id\":\"%s\"", i ? "," : "", address);
        add_text("name", found[i].name);
        json_add(&s_json, "}");
    }
    json_add(&s_json, "]");
}

static bool s_job_ok; ///< result of the last job that can fail

// Pages of the display that do not notice a change by themselves
static void refresh_display(void)
{
    const ui_page_id_t page = ui_current();
    if (page == PAGE_OUTPUT || page == PAGE_ZONE || page == PAGE_BRIGHTNESS)
        ui_redraw();
}

// Ends a job that changes something: the answer is the new state.
static void finish_change(bool ok)
{
    s_job_ok = ok;
    refresh_display();
    job_state(0, 0);
}

// ===================================================================
// Simple commands
// ===================================================================

static bool do_play(int on, int b)
{
    app_play(on);
    return true;
}

static bool do_step(int dir, int b)
{
    app_step(dir);
    return true;
}

static bool do_station(int slot, int b)
{
    if (!stations_used(slot - 1))
        return false;
    app_select_station(slot - 1);
    return true;
}

static bool do_volume(int step, int b)
{
    app_set_volume(step);
    return true;
}

static bool do_favourite(int slot, int on)
{
    return stations_set_favourite(slot - 1, on);
}

static bool do_bluetooth(int on, int b)
{
    app_set_output(on ? OUT_BLUETOOTH : OUT_I2S);
    return true;
}

static bool do_scan(int on, int b)
{
    return app_bt_scan(on);
}

static bool do_forget(int a, int b)
{
    return app_bt_forget();
}

static bool do_language(int language, int b)
{
    app_set_language((text_lang_t)language);
    return true;
}

static bool do_zone(int zone, int b)
{
    if (zone >= wallclock_zones())
        return false;
    wallclock_set_zone(zone);
    return true;
}

static bool do_brightness(int percent, int b)
{
    app_set_brightness(percent);
    return true;
}

static bool do_rotated(int on, int b)
{
    if (settings_rotated() != (bool)on)
        ui_rotate();
    return true;
}

static bool do_shuffle(int on, int b)
{
    app_set_shuffle(on);
    return true;
}

static bool do_apply(int id, int b)
{
    return id == (int)s_import_id && app_apply_import();
}

static bool do_discard(int id, int b)
{
    if (id == (int)s_import_id)
        stations_replace_cancel();
    return true;
}

/**
 * @brief A command with up to two numbers
 */
typedef struct
{
    const char *name;         ///< name in the request
    int min;                  ///< smallest first number
    int max;                  ///< largest first number
    bool (*fn)(int a, int b); ///< carries it out in the controller task, returns false if that is not possible at the moment
    bool setup;               ///< also allowed during the setup
} command_t;

static const command_t s_commands[] = {
    { "play", 0, 1, do_play, false },
    { "step", -1, 1, do_step, false },
    { "station", 1, STATIONS_SLOTS, do_station, false },
    { "volume", 0, VOLUME_MAX, do_volume, false },
    { "favourite", 1, STATIONS_SLOTS, do_favourite, false }, // the second number says whether it is one
    { "bluetooth", 0, 1, do_bluetooth, false },              // 0 selects the DAC
    { "scan", 0, 1, do_scan, false },
    { "forget", 0, 0, do_forget, false },
    { "language", 0, LANG_COUNT - 1, do_language, true }, // value from text_lang_t
    { "zone", 0, INT16_MAX, do_zone, false },
    { "brightness", SETTINGS_BRIGHTNESS_MIN, SETTINGS_BRIGHTNESS_MAX, do_brightness, false },
    { "rotated", 0, 1, do_rotated, false },
    { "shuffle", 0, 1, do_shuffle, false },
    { "apply", 1, INT32_MAX, do_apply, false },
    { "discard", 1, INT32_MAX, do_discard, false },
};

static const command_t *s_command; ///< command being carried out

static void job_command(int a, int b)
{
    finish_change(s_command->fn(a, b));
}

static void job_restart(int a, int b)
{
    app_restart();
}

// ===================================================================
// Requests that read
// ===================================================================

static esp_err_t send_job(httpd_req_t *req, job_t job)
{
    return in_controller(job, 0, 0) ? send_json(req, "200 OK") : ESP_FAIL;
}

static esp_err_t h_state(httpd_req_t *req)
{
    return send_job(req, job_state);
}

static esp_err_t h_info(httpd_req_t *req)
{
    return send_job(req, job_info);
}

static esp_err_t h_devices(httpd_req_t *req)
{
    return send_job(req, job_devices);
}

static esp_err_t h_page(httpd_req_t *req)
{
    page_t *const page = setup_mode() ? &s_setup_page : &s_radio_page;
    char known[sizeof page->tag] = "";
    httpd_req_get_hdr_value_str(req, "If-None-Match", known, sizeof known);
    const bool same = strcmp(known, page->tag) == 0;
    const size_t len = (size_t)(page->end - page->start);
    int n = snprintf(s_buf, sizeof s_buf, "HTTP/1.1 %s\r\nETag: %s\r\nCache-Control: no-cache\r\n", same ? "304 Not Modified" : "200 OK", page->tag);
    if (!same)
    {
        n += snprintf(s_buf + n, sizeof s_buf - (size_t)n,
                      "Content-Type: text/html; charset=utf-8\r\nContent-Encoding: gzip\r\nContent-Length: %u\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
                      "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data:; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n",
                      (unsigned)len);
    }
    n += snprintf(s_buf + n, sizeof s_buf - (size_t)n, "\r\n");
    const esp_err_t e = send_bytes(req, s_buf, (size_t)n);
    return e != ESP_OK || same ? e : send_bytes(req, page->start, len);
}

// Adds an array with the names or the short names of all stations.
static esp_err_t add_names(httpd_req_t *req, bool short_names)
{
    char name[STATION_NAME_SIZE], short_name[STATION_SHORT_SIZE];
    esp_err_t e = ESP_OK;
    json_add(&s_json, "[");
    for (int i = 0; e == ESP_OK && i < STATIONS_SLOTS; i++)
    {
        e = reserve(req, 2 * sizeof name + 4);
        stations_name(i, name, short_name);
        json_add(&s_json, i ? "," : "");
        json_string(&s_json, short_names ? short_name : name);
    }
    e = e == ESP_OK ? reserve(req, 20) : e;
    json_add(&s_json, "]");
    return e;
}

// Names and short names of all stations and the slots of the favourites.
static esp_err_t h_stations(httpd_req_t *req)
{
    esp_err_t e = begin_chunks(req, "");
    begin_chunk();
    json_add(&s_json, "{\"list\":%u,\"names\":", stations_generation());
    e = e == ESP_OK ? add_names(req, false) : e;
    json_add(&s_json, ",\"short\":");
    e = e == ESP_OK ? add_names(req, true) : e;
    json_add(&s_json, ",\"favourites\":[");
    for (int i = 0, n = 0; e == ESP_OK && i < STATIONS_SLOTS; i++)
    {
        if (!stations_favourite(i))
            continue;
        e = reserve(req, 8);
        json_add(&s_json, "%s%d", n++ ? "," : "", i + 1);
    }
    e = e == ESP_OK ? reserve(req, 4) : e;
    json_add(&s_json, "]}");
    return e == ESP_OK ? end_chunks(req) : e;
}

// All texts of a station, its slot is the query of the address.
static esp_err_t h_station(httpd_req_t *req)
{
    station_t s;
    const char *query = strchr(req->uri, '?');
    if (!query || !stations_read(atoi(query + 1) - 1, &s))
        return send_error(req, "404 Not Found", "slot");
    begin_json();
    json_add(&s_json, "{\"preset\":%s", boolean(s.preset));
    add_text("shortName", s.short_name);
    add_text("name", s.name);
    add_text("url", s.url);
    json_add(&s_json, "}");
    return send_json(req, "200 OK");
}

static esp_err_t h_zones(httpd_req_t *req)
{
    esp_err_t e = begin_chunks(req, "");
    begin_chunk();
    json_add(&s_json, "[");
    for (int i = 0; e == ESP_OK && i < wallclock_zones(); i++)
    {
        const char *name = text(wallclock_zone_name(i)), *cities = text(wallclock_zone_cities(i));
        e = reserve(req, strlen(name) + strlen(cities) + 12);
        json_add(&s_json, i ? "," : "");
        json_string(&s_json, name);
        json_add(&s_json, ",");
        json_string(&s_json, cities);
    }
    e = e == ESP_OK ? reserve(req, 4) : e;
    json_add(&s_json, "]");
    return e == ESP_OK ? end_chunks(req) : e;
}

static esp_err_t h_networks(httpd_req_t *req)
{
    net_ap_t found[NETWORKS_MAX];
    const int n = net_scan(found, NETWORKS_MAX);
    begin_json();
    json_add(&s_json, "[");
    // The strongest ones come first, what might not fit is left out
    for (int i = 0; i < n && s_json.size - s_json.len > 2 * sizeof found[i].ssid + 40; i++)
    {
        json_add(&s_json, "%s{\"secure\":%s", i ? "," : "", boolean(found[i].secure));
        add_text("name", found[i].ssid);
        json_add(&s_json, "}");
    }
    json_add(&s_json, "]");
    return send_json(req, "200 OK");
}

static esp_err_t h_export(httpd_req_t *req)
{
    export_t ex;
    int n = 0;
    export_begin(&ex);
    esp_err_t e = begin_chunks(req, "Content-Disposition: attachment; filename=\"CYD-Radio.json\"\r\n");
    while (e == ESP_OK)
    {
        begin_chunk();
        n = export_read(&ex, s_json.buf, s_json.size);
        if (n <= 0)
            break;
        s_json.len = (size_t)n;
        e = send_chunk(req);
    }
    // Without the final chunk, the browser reports an incomplete file
    return e == ESP_OK && n == 0 ? end_chunks(req) : ESP_FAIL;
}

// ===================================================================
// Screenshot
// ===================================================================

#define SHOT_ROW_MAX (LCD_WIDTH * 2 + (LCD_WIDTH + SHOT_RUN_MAX - 1) / SHOT_RUN_MAX) ///< longest row of a screenshot in bytes

// Appends a row to s_json in groups that begin with a byte n. Below 128, n + 1 different pixels follow. From 128, one pixel follows that appears n - 126 times. A pixel is RGB565, low byte first.
static void add_row(const uint16_t px[LCD_WIDTH])
{
    char *out = s_json.buf + s_json.len;
    for (int x = 0; x < LCD_WIDTH;)
    {
        int n = 1;
        while (x + n < LCD_WIDTH && n < SHOT_RUN_MAX && px[x + n] == px[x])
            n++;
        const bool same = n > 1;
        // A group of different pixels ends in front of two equal ones
        while (!same && x + n < LCD_WIDTH && n < SHOT_RUN_MAX && (x + n + 1 == LCD_WIDTH || px[x + n] != px[x + n + 1]))
            n++;
        const size_t len = (same ? 1 : (size_t)n) * sizeof *px;
        *out++ = (char)(same ? 126 + n : n - 1);
        memcpy(out, &px[x], len);
        out += len;
        x += n;
    }
    s_json.len = (size_t)(out - s_json.buf);
}

static void job_screenshot(int first, int b)
{
    uint16_t px[LCD_WIDTH];
    s_job_ok = true;
    for (int y = first; s_job_ok && y < first + SHOT_ROWS; y++)
    {
        s_job_ok = lcd_read_row(y, px);
        if (s_job_ok)
            add_row(px);
    }
}

// Tells the browser that the radio cannot send a picture now. A short answer is harmless even below MEMORY_MIN, without it the page could not name the reason.
static esp_err_t decline_screenshot(httpd_req_t *req)
{
    static const char answer[] = "HTTP/1.1 503 Service Unavailable\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nContent-Length: 16\r\n\r\n{\"error\":\"busy\"}";
    ESP_LOGW(TAG, "Screenshot abgelehnt, %u Byte frei", (unsigned)esp_get_free_heap_size());
    return httpd_send(req, answer, sizeof answer - 1) == (int)sizeof answer - 1 ? ESP_OK : ESP_FAIL;
}

// Sends the picture of the display from the top left to the bottom right, see add_row(). The controller reads a few rows at a time and serves the display and the touch in between, so the picture can change while it is being read.
static esp_err_t h_screenshot(httpd_req_t *req)
{
    static const char head[] = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nTransfer-Encoding: chunked\r\n\r\n";
    const int64_t end = esp_timer_get_time() + SHOT_MS * 1000LL;
    esp_err_t e = ESP_OK;
    for (int i = 0; esp_get_free_heap_size() < MEMORY_MIN; i++)
    {
        if (i == MEMORY_TRIES)
            return decline_screenshot(req);
        vTaskDelay(pdMS_TO_TICKS(SEND_PAUSE_MS));
    }
    begin_chunk();
    for (int y = 0; e == ESP_OK && y < LCD_HEIGHT; y += SHOT_ROWS)
    {
        e = reserve(req, SHOT_ROWS * SHOT_ROW_MAX);
        if (e != ESP_OK || esp_timer_get_time() > end || !in_controller(job_screenshot, y, 0))
            return ESP_FAIL;
        if (!s_job_ok)
            return y == 0 ? send_error(req, "503 Service Unavailable", "display") : ESP_FAIL;
        // The head only leaves once the display has answered
        if (y == 0)
            e = send_bytes(req, head, sizeof head - 1);
    }
    // Without the final chunk, the browser reports an incomplete picture
    return e == ESP_OK ? end_chunks(req) : e;
}

// ===================================================================
// Requests that change something
// ===================================================================

// Receives a part of the body. Returns 0 if the connection is broken or the browser sends nothing for too long.
static size_t receive(httpd_req_t *req, char *dst, size_t len)
{
    for (int i = 0; i < RECEIVE_TRIES; i++)
    {
        const int n = httpd_req_recv(req, dst, len);
        if (n > 0)
            return (size_t)n;
        if (n != HTTPD_SOCK_ERR_TIMEOUT)
            break;
    }
    return 0;
}

// Reads a body completely into s_buf, null-terminated.
static bool read_body(httpd_req_t *req)
{
    size_t got = 0;
    while (got < req->content_len)
    {
        const size_t n = receive(req, s_buf + got, req->content_len - got);
        if (n == 0)
            return false;
        got += n;
    }
    s_buf[got] = 0;
    return true;
}

static esp_err_t send_change(httpd_req_t *req, job_t job, int a, int b, const char *error)
{
    if (!in_controller(job, a, b))
        return ESP_FAIL;
    return s_job_ok ? send_json(req, "200 OK") : send_error(req, "409 Conflict", error);
}

// Body: name of the command and its numbers, separated by spaces.
static esp_err_t h_do(httpd_req_t *req)
{
    char *rest = strchr(s_buf, ' ');
    int numbers[2] = { 0 };
    if (rest)
        *rest++ = 0;
    for (int i = 0; rest && i < COUNT(numbers); i++)
        numbers[i] = (int)strtol(rest, &rest, 10);
    if (strcmp(s_buf, "restart") == 0 && !setup_mode())
    {
        begin_json();
        json_add(&s_json, "{}");
        const esp_err_t e = send_json(req, "200 OK");
        vTaskDelay(pdMS_TO_TICKS(ANSWER_MS));
        ui_post(job_restart, 0, 0);
        return e;
    }
    for (int i = 0; i < COUNT(s_commands); i++)
    {
        s_command = &s_commands[i];
        if (strcmp(s_buf, s_command->name) == 0 && numbers[0] >= s_command->min && numbers[0] <= s_command->max && (s_command->setup || !setup_mode()))
            return send_change(req, job_command, numbers[0], numbers[1], "refused");
    }
    return send_error(req, "400 Bad Request", "command");
}

static const station_t *s_entry; ///< entry being stored

// Both jobs refuse a request that refers to a list that has changed meanwhile, `list` is the number of the list the page shows.
static void job_edit(int slot, int list)
{
    finish_change((unsigned)list == stations_generation() && app_edit_station(slot, s_entry));
}

static void job_order(int a, int list)
{
    finish_change((unsigned)list == stations_generation() && app_reorder_stations((const uint8_t *)s_buf));
}

static esp_err_t send_field_error(httpd_req_t *req, import_error_t error, const char *field)
{
    begin_json();
    json_add(&s_json, "{\"error\":\"%s\",\"field\":\"%s\"}", import_error_name(error), field ? field : "");
    return send_json(req, "400 Bad Request");
}

// Body: number of the list, slot, 1 for a favourite, short name, name and address, each in a line of its own.
static esp_err_t h_edit(httpd_req_t *req)
{
    station_t s = { 0 };
    char *lines[6];
    char *rest = s_buf;
    for (int i = 0; i < COUNT(lines); i++)
    {
        if (!rest)
            return send_field_error(req, IMPORT_MISSING, NULL);
        // strsep() of the ESP32 returns NULL for an empty last line, which is the address of an emptied slot
        lines[i] = rest;
        rest = strchr(rest, '\n');
        if (rest)
            *rest++ = 0;
    }

    const struct
    {
        const char *field; ///< name in the exchange file
        char *dst;         ///< destination
        size_t size;       ///< its size
    } texts[] = { { "shortName", s.short_name, sizeof s.short_name }, { "name", s.name, sizeof s.name }, { "url", s.url, sizeof s.url } };

    for (int i = 0; i < COUNT(texts); i++)
    {
        if (strlen(lines[i + 3]) >= texts[i].size)
            return send_field_error(req, IMPORT_LONG, texts[i].field);
        strcpy(texts[i].dst, lines[i + 3]);
    }
    s.preset = strcmp(lines[2], "1") == 0;
    const char *field;
    const import_error_t error = rest ? IMPORT_CHARS : import_check_error(stations_check(&s), &field);
    if (error != IMPORT_OK)
        return send_field_error(req, error, rest ? NULL : field);
    s_entry = &s;
    return send_change(req, job_edit, atoi(lines[1]) - 1, atoi(lines[0]), "changed");
}

// Body: number of the list, then for every slot the present slot of its new entry, separated by spaces.
static esp_err_t h_order(httpd_req_t *req)
{
    char *rest = s_buf;
    const int list = (int)strtol(rest, &rest, 10);
    // A number and its separator take at least two characters, so the slots can take the place of the text
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        const long slot = strtol(rest, &rest, 10);
        if (slot < 1 || slot > STATIONS_SLOTS || (i < STATIONS_SLOTS - 1 ? *rest != ' ' : *rest != 0))
            return send_error(req, "400 Bad Request", "order");
        s_buf[i] = (char)(slot - 1);
    }
    return send_change(req, job_order, 0, list, "changed");
}

// Selects the device whose address is in s_buf.
static void job_device(int a, int b)
{
    bt_dev_t found[BT_SCAN_MAX];
    const int n = app_bt_ready() ? bt_audio_scan_results(found, BT_SCAN_MAX) : 0;
    bool ok = false;
    for (int i = 0; i < n && !ok; i++)
    {
        char address[18];
        address_text(found[i].bda, address);
        ok = strcmp(address, s_buf) == 0 && app_bt_select(&found[i]);
    }
    finish_change(ok);
}

static esp_err_t h_device(httpd_req_t *req)
{
    return send_change(req, job_device, 0, 0, "refused");
}

// Joins the network whose name is in s_buf, its password follows behind the terminator.
static void job_join(int a, int b)
{
    net_try_credentials(s_buf, s_buf + strlen(s_buf) + 1);
}

// Body: name of the network, line feed, password.
static esp_err_t h_wifi(httpd_req_t *req)
{
    esp_err_t e;
    char *const line_end = strchr(s_buf, '\n');
    const size_t name_len = line_end ? (size_t)(line_end - s_buf) : 0, password_len = line_end ? strlen(line_end + 1) : 0;
    if (name_len == 0 || name_len > SSID_MAX || password_len > PASSWORD_MAX || (password_len > 0 && password_len < PASSWORD_MIN))
    {
        e = send_error(req, "400 Bad Request", "invalid");
    }
    else
    {
        *line_end = 0;
        ESP_LOGI(TAG, "neue WLAN-Zugangsdaten");
        // Sent without s_buf, which still contains the password
        static const char answer[] = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nContent-Length: 2\r\n\r\n{}";
        e = send_bytes(req, answer, sizeof answer - 1);
        vTaskDelay(pdMS_TO_TICKS(ANSWER_MS));
        in_controller(job_join, 0, 0);
    }
    memset(s_buf, 0, sizeof s_buf); // do not leave the password in memory
    return e;
}

static esp_err_t send_import_result(httpd_req_t *req, const import_result_t *r)
{
    begin_json();
    if (r->error != IMPORT_OK)
    {
        json_add(&s_json, "{\"error\":\"%s\",\"field\":\"%s\",\"slot\":%d,\"entry\":%d}", import_error_name(r->error), r->field ? r->field : "", r->slot, r->entry);
        return send_json(req, "400 Bad Request");
    }
    s_import_id++;
    json_add(&s_json, "{\"id\":%u,\"stations\":%d,\"favourites\":%d,\"changed\":[", s_import_id, r->used, r->favourites);
    for (int i = 0, n = 0; i < STATIONS_SLOTS; i++)
    {
        if (r->changed[i / 8] >> i % 8 & 1)
            json_add(&s_json, "%s%d", n++ ? "," : "", i + 1);
    }
    json_add(&s_json, "]}");
    return send_json(req, "200 OK");
}

// Body: exchange file. Checks it completely and keeps the new list ready, only the command "apply" puts it into effect.
static esp_err_t h_import(httpd_req_t *req)
{
    import_t *const im = (import_t *)s_buf;
    char *const piece = s_buf + sizeof *im;
    size_t left = req->content_len;
    import_begin(im);
    if (left > EXCHANGE_MAX)
        im->result.error = IMPORT_LARGE;
    while (left > 0 && im->result.error == IMPORT_OK)
    {
        const size_t room = sizeof s_buf - sizeof *im;
        const size_t n = receive(req, piece, left < room ? left : room);
        if (n == 0)
        {
            ESP_LOGW(TAG, "Import abgebrochen");
            import_cancel(im);
            return ESP_FAIL;
        }
        import_feed(im, piece, n);
        left -= n;
    }
    import_end(im);
    const import_result_t r = im->result; // the answer overwrites the buffer
    if (r.error != IMPORT_OK)
        ESP_LOGW(TAG, "Import abgelehnt: %s, Feld %s, Platz %d, Eintrag %d", import_error_name(r.error), r.field ? r.field : "-", r.slot, r.entry);
    const esp_err_t e = send_import_result(req, &r);
    return r.error == IMPORT_LARGE ? ESP_FAIL : e; // the rest of an endless file is not received
}

// ===================================================================
// Distribution
// ===================================================================

/**
 * @brief A path of the server
 */
typedef struct
{
    const char *path;                    ///< path without the query
    esp_err_t (*handler)(httpd_req_t *); ///< answers the request. A POST request finds its body in s_buf
    bool setup;                          ///< also available during the setup
    bool stream;                         ///< the handler receives the body itself
} route_t;

static const route_t s_get[] = {
    { "/", h_page, true, false },
    { "/api/state", h_state, true, false },
    { "/api/stations", h_stations, false, false },
    { "/api/station", h_station, false, false },
    { "/api/devices", h_devices, false, false },
    { "/api/networks", h_networks, true, false },
    { "/api/zones", h_zones, false, false },
    { "/api/info", h_info, false, false },
    { "/api/export", h_export, false, false },
    { "/api/screenshot", h_screenshot, false, false },
};

static const route_t s_post[] = {
    { "/api/do", h_do, true, false },
    { "/api/edit", h_edit, false, false },
    { "/api/order", h_order, false, false },
    { "/api/device", h_device, false, false },
    { "/api/wifi", h_wifi, true, false },
    { "/api/import", h_import, false, true },
};

static const route_t *find_route(const route_t *routes, int count, const char *uri)
{
    const size_t len = strcspn(uri, "?");
    for (int i = 0; i < count; i++)
    {
        if (strlen(routes[i].path) == len && strncmp(uri, routes[i].path, len) == 0)
            return routes[i].setup || !setup_mode() ? &routes[i] : NULL;
    }
    return NULL;
}

// Returns whether the browser has called the radio by its address or by a name without a dot. Every other name could belong to a page on the internet that directs its own name to this address. Leaves the host in s_buf.
static bool own_host(httpd_req_t *req)
{
    if (httpd_req_get_hdr_value_str(req, "Host", s_buf, sizeof s_buf / 2) != ESP_OK)
        return false;
    const size_t len = strcspn(s_buf, ":");
    const char *const addresses[] = { net_address(), setup_mode() ? NET_AP_ADDRESS : "" };
    for (int i = 0; i < COUNT(addresses); i++)
    {
        if (len > 0 && strlen(addresses[i]) == len && strncmp(s_buf, addresses[i], len) == 0)
        {
            return true;
        }
    }
    return len > 0 && !memchr(s_buf, '.', len);
}

// Returns whether a POST request comes from a page of this radio. Needs the host from own_host() in s_buf.
static bool own_page(httpd_req_t *req)
{
    char *const origin = s_buf + sizeof s_buf / 2;
    if (httpd_req_get_hdr_value_len(req, GUARD_HEADER) == 0)
        return false;
    if (httpd_req_get_hdr_value_len(req, "Origin") == 0)
        return true; // a program, no browser
    if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof s_buf / 2) != ESP_OK)
        return false;
    return strncmp(origin, "http://", 7) == 0 && strcasecmp(origin + 7, s_buf) == 0;
}

static esp_err_t redirect_to_address(httpd_req_t *req)
{
    const int n = snprintf(s_buf, sizeof s_buf, "HTTP/1.1 302 Found\r\nLocation: http://%s/\r\nCache-Control: no-store\r\nContent-Length: 0\r\n\r\n", setup_mode() ? NET_AP_ADDRESS : net_address());
    return send_bytes(req, s_buf, (size_t)n);
}

static esp_err_t h_get(httpd_req_t *req)
{
    const route_t *const r = find_route(s_get, COUNT(s_get), req->uri);
    if (!r)
        return send_error(req, "404 Not Found", "path");
    if (own_host(req))
        return r->handler(req);
    return r->handler == h_page ? redirect_to_address(req) : send_error(req, "403 Forbidden", "host");
}

static esp_err_t h_post(httpd_req_t *req)
{
    const route_t *const r = find_route(s_post, COUNT(s_post), req->uri);
    const bool allowed = own_host(req) && own_page(req);
    // After an error, the connection ends unless the rest of the body is short
    const esp_err_t refused = req->content_len > BODY_MAX ? ESP_FAIL : ESP_OK;
    if (!allowed)
    {
        ESP_LOGW(TAG, "%s von fremder Webseite abgelehnt", req->uri);
        return send_error(req, "403 Forbidden", "foreign") == ESP_OK ? refused : ESP_FAIL;
    }
    if (!r)
        return send_error(req, "404 Not Found", "path") == ESP_OK ? refused : ESP_FAIL;
    if (r->stream)
        return r->handler(req);
    if (refused != ESP_OK)
    {
        send_error(req, "413 Content Too Large", "large");
        return ESP_FAIL;
    }
    return read_body(req) ? r->handler(req) : ESP_FAIL;
}

// ===================================================================
// Start
// ===================================================================

static void tag_page(page_t *page)
{
    snprintf(page->tag, sizeof page->tag, "\"%08x\"", (unsigned)esp_rom_crc32_le(0, (const uint8_t *)page->start, (uint32_t)(page->end - page->start)));
}

bool web_start(void)
{
    _Static_assert(sizeof(import_t) + PIECE_SIZE / 2 <= BUF_SIZE, "the import leaves room for a piece of the file");
    _Static_assert(BUF_SIZE - CHUNK_HEAD - CHUNK_TAIL > EXPORT_ENTRY_MAX, "every entry of the export fits into a chunk");
    _Static_assert(BUF_SIZE - CHUNK_HEAD - CHUNK_TAIL > SHOT_ROWS * SHOT_ROW_MAX && LCD_HEIGHT % SHOT_ROWS == 0, "the rows of a screenshot read in one go fit into a chunk");
    static const httpd_uri_t uris[] = {
        { .uri = "*", .method = HTTP_GET, .handler = h_get },
        { .uri = "*", .method = HTTP_POST, .handler = h_post },
    };
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = COUNT(uris);
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.max_open_sockets = SERVER_SOCKETS;
    cfg.backlog_conn = SERVER_BACKLOG;
    cfg.lru_purge_enable = true;
    cfg.stack_size = SERVER_STACK;
    cfg.task_priority = SERVER_PRIO;
    cfg.max_req_hdr_len = HEADER_MAX;
    tag_page(&s_setup_page);
    tag_page(&s_radio_page);
    s_done = xSemaphoreCreateBinary();
    if (!s_done || httpd_start(&s_server, &cfg) != ESP_OK)
    {
        ESP_LOGE(TAG, "Webserver startet nicht");
        return false;
    }
    for (int i = 0; i < COUNT(uris); i++)
        httpd_register_uri_handler(s_server, &uris[i]);
    ESP_LOGI(TAG, "Webserver läuft");
    return true;
}
