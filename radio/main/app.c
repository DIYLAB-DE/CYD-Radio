// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "app.h"
#include "board.h"
#include "lcd.h"
#include "net.h"
#include "player.h"
#include "radio.h"
#include "settings.h"
#include "stations.h"
#include "ui.h"
#include "utf8.h"
#include "wallclock.h"
#include "web.h"

#define DAC_START_MIN   1     ///< lowest step of the DAC after a restart, so that the radio is not silent
#define JUMP_DELAY_MS   400   ///< a title goes on this long after the last jump, several in a row count as one
#define SWITCH_DELAY_MS 700   ///< the station starts this long after the last press, pressing repeatedly does not start every station on the way
#define STORE_DELAY_MS  3000  ///< station and volume are stored this long after the last change
#define SETTLE_MS       1000  ///< the audio channel must have been open for this long before a station starts
#define POLL_MS         1000  ///< time between two calls of bt_audio_poll()
#define SCAN_POLL_MS    100   ///< the same during a search, the pauses between its passes depend on it
#define LOST_MS         15000 ///< a connection counts as lost once it has been missing for this long
#define REFUSE_MS       500   ///< the radio reports the error of the previous station for up to this long after a start
#define KEY_GUARD_MS    5000  ///< after connecting, some devices send the play key on their own. It is ignored for this long

static const char *TAG = "app";

static bool s_want;             ///< the playback is wanted
static bool s_radio_on;         ///< a station has been handed to the radio
static bool s_setup;            ///< the setup of the Wi-Fi is running
static bool s_out_failed;       ///< the output has not started, the next attempt follows with the next start of the playback or selection of an output
static bool s_bt_ready;         ///< Bluetooth has been running since the last pass
static bool s_card;             ///< the SD card is selected instead of a station
static bool s_browsing;         ///< the folders of the SD card are shown
static int s_card_end;          ///< reason for which the playback of the SD card has ended, as player_message_t
static bool s_new_station;      ///< the selected station is not the one handed to the radio
static int s_refused;           ///< text of the reason why the station was given up, RADIO_NO_ERROR for none
static int s_station;           ///< slot of the selected station, -1 if the list is empty
static int s_stored;            ///< slot in the settings
static const char *s_url;       ///< address outside the station list, NULL while a station from the list is selected
static int64_t s_switch_at;     ///< time from which the selected station may start
static int64_t s_store_at;      ///< time from which station and volume are stored
static int64_t s_started_at;    ///< time of the last start of a station
static int64_t s_wifi_seen;     ///< time at which the Wi-Fi was last connected
static int64_t s_bt_seen;       ///< time at which the selected Bluetooth device was last connected or was not needed
static int64_t s_poll_next;     ///< time of the next call of bt_audio_poll()
static audio_output_t s_out;    ///< selected output
static int s_volume[OUT_COUNT]; ///< volume step per output

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

// ===================================================================
// Volume
// ===================================================================

static void apply_volume(void)
{
    audio_out_volume(s_volume[s_out]);
    if (app_bt_ready())
        bt_audio_set_volume(s_volume[OUT_BLUETOOTH]);
}

static void change_volume(audio_output_t out, int step)
{
    if (step == s_volume[out])
        return;
    s_volume[out] = step;
    s_store_at = now_ms() + STORE_DELAY_MS;
}

void app_set_volume(int step)
{
    change_volume(s_out, step < 0 ? 0 : step > VOLUME_MAX ? VOLUME_MAX
                                                          : step);
    apply_volume();
}

void app_step_volume(int dir)
{
    app_set_volume(s_volume[s_out] + dir);
}

// Returns the step an output starts with after a restart. Bluetooth keeps the last one, the DAC starts quietly.
static int start_step(audio_output_t out)
{
    const int step = s_volume[out];
    if (out == OUT_BLUETOOTH)
        return step;
    return step < DAC_START_MIN ? DAC_START_MIN : step > SETTINGS_DAC_START ? SETTINGS_DAC_START
                                                                            : step;
}

int app_volume(audio_output_t out)
{
    return s_volume[out];
}

// Adopts a volume changed on the Bluetooth device and tells the output who controls the volume.
static void bt_volume_news(int a, int b)
{
    if (!app_bt_ready())
        return;
    const int step = bt_audio_volume_take();
    if (step >= 0)
        change_volume(OUT_BLUETOOTH, step);
    apply_volume();
}

static void bt_volume_changed(void)
{
    ui_post(bt_volume_news, 0, 0);
}

// ===================================================================
// Station
// ===================================================================

// Allows a new attempt after an output has not started.
static void clear_failure(void)
{
    if (s_out_failed)
        audio_out_select(OUT_NONE);
    s_out_failed = false;
}

// Whether the address of the selected station rules out the selected output: the memory next to Bluetooth is too small for https.
static bool __attribute__((noinline)) dac_only(void)
{
    station_t s = { 0 };
    if (s_card || s_out != OUT_BLUETOOTH)
        return false;
    if (!s_url)
        stations_read(s_station, &s);
    return strncasecmp(s_url ? s_url : s.url, "https://", strlen("https://")) == 0;
}

void app_play(bool on)
{
    const bool refused = on && dac_only();
    s_want = on && !refused;
    s_refused = refused ? TEXT_ERR_DAC_ONLY : RADIO_NO_ERROR;
    s_card_end = PLAYER_OK;
    clear_failure();
}

bool app_playing(void)
{
    return s_want;
}

static void station_changed(void)
{
    s_new_station = true;
    s_switch_at = now_ms() + SWITCH_DELAY_MS;
    app_play(true);
}

// Returns whether a station of the list is selected.
static bool list_selected(void)
{
    return !s_url && !s_card;
}

void app_browse(bool on)
{
    if (on == s_browsing)
        return;
    s_browsing = on;
    player_browse(on);
}

bool app_browsing(void)
{
    return s_browsing;
}

bool app_card(void)
{
    return s_card;
}

// The player finds out at once where the selection leads, there is nothing to wait for.
static void title_changed(void)
{
    s_new_station = true;
    s_switch_at = 0;
    app_play(true);
}

bool app_pick(int row)
{
    if (!player_pick(row))
        return false;
    s_card = true;
    title_changed();
    return true;
}

void app_set_shuffle(bool on)
{
    if (on != settings_shuffle())
        settings_set_shuffle(on);
    player_shuffle(on);
}

bool app_play_folder(int row)
{
    if (!player_pick_folder(row))
        return false;
    app_set_shuffle(false);
    s_card = true;
    title_changed();
    return true;
}

static void leave_card(void)
{
    s_card = false;
    app_browse(false);
}

void app_select_station(int slot)
{
    leave_card();
    s_station = slot;
    s_url = NULL;
    s_store_at = now_ms() + STORE_DELAY_MS;
    station_changed();
}

void app_step(int dir)
{
    if (s_card)
    {
        player_step(dir);
        title_changed();
        return;
    }
    app_select_station(stations_step(s_station, dir));
}

void app_play_url(const char *url)
{
    leave_card();
    s_url = url;
    station_changed();
}

int app_station(void)
{
    return list_selected() ? s_station : -1;
}

static void read_card(player_status_t *st)
{
    radio_card_status(st);
    if (!st->chosen || !st->tags.album[0])
        utf8_copy(st->tags.album, sizeof st->tags.album, text(TEXT_CARD));
}

void app_station_name(char *name, char *short_name)
{
    stations_name(app_station(), name, short_name);
    if (s_card)
    {
        player_status_t st;
        read_card(&st);
        utf8_copy(name, STATION_NAME_SIZE, st.tags.album);
        return;
    }
    if (s_url)
        snprintf(name, STATION_NAME_SIZE, "%s", s_url);
}

void app_toggle_favourite(void)
{
    const int slot = app_station();
    if (stations_used(slot) && !stations_set_favourite(slot, !stations_favourite(slot)))
        ESP_LOGE(TAG, "Favorit nicht gespeichert");
}

// ===================================================================
// Changes to the station list
// ===================================================================

// Reads the address of a slot, "" if it is empty. The entry leaves the stack before the list is written.
static void __attribute__((noinline)) read_url(int slot, char url[STATION_URL_SIZE])
{
    station_t s;
    stations_read(slot, &s);
    strcpy(url, s.url);
}

static bool __attribute__((noinline)) has_url(int slot, const char *url)
{
    station_t s;
    return stations_read(slot, &s) && strcmp(s.url, url) == 0;
}

static void move_selection(int slot)
{
    s_station = slot;
    s_store_at = now_ms() + STORE_DELAY_MS;
}

// Selects another station after the selected one has disappeared, without starting it.
static void replace_selection(int slot)
{
    move_selection(slot);
    if (!list_selected())
        return;
    s_new_station = true;
    app_play(false);
}

bool app_edit_station(int slot, const station_t *s)
{
    const bool selected = stations_used(s_station), same = has_url(slot, s->url);
    if (!stations_write(slot, s))
        return false;
    if (!selected && s->url[0])
    {
        replace_selection(slot);
    }
    else if (slot == s_station && !s->url[0])
    {
        const int next = stations_step(slot, 1);
        replace_selection(stations_used(next) ? next : -1);
    }
    else if (slot == s_station && !same && list_selected())
    {
        s_new_station = true;
        if (s_want)
            station_changed();
        else
            app_play(false);
    }
    return true;
}

bool app_reorder_stations(const uint8_t order[STATIONS_SLOTS])
{
    if (!stations_reorder(order))
        return false;
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        if (order[i] == s_station)
        {
            move_selection(i);
            break;
        }
    }
    return true;
}

bool app_apply_import(void)
{
    char url[STATION_URL_SIZE];
    read_url(s_station, url);
    if (!stations_replace_commit())
        return false;
    int slot = stations_used(s_station) && has_url(s_station, url) ? s_station : 0;
    while (slot < STATIONS_SLOTS && !(url[0] && has_url(slot, url)))
        slot++;
    if (slot < STATIONS_SLOTS)
        move_selection(slot);
    else
        replace_selection(stations_used(s_station) ? s_station : stations_at(0, false));
    return true;
}

// ===================================================================
// Playback
// ===================================================================

// Runs after a key on the Bluetooth device.
static void bt_key(int key, int b)
{
    if (!app_bt_ready())
        return;
    switch ((bt_key_t)key)
    {
    case BT_KEY_PLAY:
        if (bt_audio_streaming_ms() >= KEY_GUARD_MS)
            app_play(true);
        break;
    case BT_KEY_PAUSE:
    case BT_KEY_STOP: app_play(false); break;
    case BT_KEY_NEXT: app_step(1); break;
    case BT_KEY_PREV: app_step(-1); break;
    }
}

static void bt_key_pressed(bt_key_t key)
{
    ui_post(bt_key, key, 0);
}

static bool has_station(void)
{
    return s_url || stations_used(s_station);
}

static bool may_play(void)
{
    const bool source = s_card || (has_station() && net_state() == NET_CONNECTED && !s_browsing);
    return s_want && source && !s_setup && !(app_bt_ready() && bt_audio_scanning());
}

// Bluetooth stays open as long as it is selected, so that the device remains connected. The DAC is only open during playback, its data line silences the console.
static void apply_output(void)
{
    audio_status_t st;
    audio_out_status(&st);
    if (st.failed && !s_out_failed)
    {
        s_out_failed = true;
        s_want = false;
        ESP_LOGE(TAG, "Ausgabe %s startet nicht", audio_out_name(s_out));
    }
    const bool open = !s_out_failed && (s_out == OUT_BLUETOOTH || may_play());
    const audio_output_t wanted = open ? s_out : OUT_NONE;
    if (st.wanted != wanted)
        audio_out_select(wanted);
}

static bool output_settled(void)
{
    if (s_out == OUT_I2S)
        return audio_out_ready(OUT_I2S);
    // Right after the audio channel opens, the Bluetooth link is congested and the stack fills the memory with waiting audio packets. The decoder needs 31 KB when it starts and is therefore only allocated afterwards.
    return app_bt_ready() && (s_radio_on ? bt_audio_state() >= BT_CONNECTED : bt_audio_streaming_ms() >= SETTLE_MS);
}

static void start_station(void)
{
    station_t s;
    const bool https = s_out != OUT_BLUETOOTH;
    if (s_card)
        radio_play_card();
    else if (s_url)
        radio_play(s_url, https);
    else if (stations_read(s_station, &s))
        radio_play(s.url, https);
    s_started_at = now_ms();
}

// Gives up a station that cannot play whatever happens. Its message stays until the next start.
static void refuse_station(void)
{
    const int reason = radio_failure();
    if (!s_radio_on || s_new_station || now_ms() - s_started_at < REFUSE_MS || (reason != TEXT_ERR_NOT_MP3 && reason != TEXT_ERR_ADDRESS && reason != TEXT_ERR_DAC_ONLY))
        return;
    app_play(false);
    s_refused = reason;
}

// Ends the playback after the last title or an error of the SD card. Its message stays until the next start.
static void end_card(void)
{
    player_status_t st;
    if (!s_card || !s_radio_on || s_new_station)
        return;
    radio_card_status(&st);
    if (st.message < PLAYER_END)
        return;
    app_play(false);
    s_card_end = st.message;
}

static void apply_playback(void)
{
    if (s_card)
        end_card();
    else
        refuse_station();
    const bool can = may_play() && output_settled();
    if (!can)
    {
        if (s_radio_on)
            radio_stop();
        s_radio_on = false;
        return;
    }
    if (s_radio_on && !s_new_station)
        return;
    if (now_ms() < s_switch_at)
        return;
    start_station();
    s_radio_on = true;
    s_new_station = false;
}

// ===================================================================
// Output, language and Bluetooth device
// ===================================================================

void app_set_output(audio_output_t out)
{
    clear_failure();
    if (out == s_out)
        return;
    s_out = out;
    settings_set_output(out);
    // Whether the station may play depends on the output
    if (s_want)
        app_play(true);
    else if (s_refused == TEXT_ERR_DAC_ONLY)
        s_refused = RADIO_NO_ERROR;
    apply_output();
    audio_out_volume(s_volume[out]);
}

audio_output_t app_output(void)
{
    return s_out;
}

void app_set_language(text_lang_t lang)
{
    if (lang == text_language())
        return;
    text_set_language(lang);
    settings_set_language(lang);
    ui_redraw();
}

void app_set_brightness(int percent)
{
    percent = percent < SETTINGS_BRIGHTNESS_MIN ? SETTINGS_BRIGHTNESS_MIN : percent > SETTINGS_BRIGHTNESS_MAX ? SETTINGS_BRIGHTNESS_MAX
                                                                                                              : percent;
    if (percent == settings_brightness())
        return;
    settings_set_brightness(percent);
    lcd_backlight(percent);
}

bool app_bt_ready(void)
{
    return s_out == OUT_BLUETOOTH && audio_out_ready(OUT_BLUETOOTH);
}

bool app_bt_scan(bool on)
{
    if (!app_bt_ready())
        return false;
    if (on)
        bt_audio_scan_start();
    else
        bt_audio_scan_stop();
    s_poll_next = 0;
    return true;
}

bool app_bt_select(const bt_dev_t *dev)
{
    if (!app_bt_ready())
        return false;
    bt_audio_select(dev);
    s_bt_seen = now_ms();
    return true;
}

bool app_bt_forget(void)
{
    if (!app_bt_ready() || bt_audio_state() == BT_NO_DEVICE)
        return false;
    bt_audio_forget();
    return true;
}

static void bt_service(void)
{
    if (!app_bt_ready())
    {
        s_bt_ready = false;
        return;
    }
    if (!s_bt_ready)
    {
        // Bluetooth has just started and does not know the volume yet
        s_bt_ready = true;
        s_poll_next = 0;
        apply_volume();
    }
    if (now_ms() < s_poll_next)
        return;
    s_poll_next = now_ms() + (bt_audio_scanning() ? SCAN_POLL_MS : POLL_MS);
    bt_audio_poll();
    // The report from bt_volume_changed() is lost while the queue of the controller is full
    bt_volume_news(0, 0);
}

// ===================================================================
// Setup and state
// ===================================================================

void app_setup(bool on)
{
    if (on == s_setup)
        return;
    s_setup = on;
    if (on)
    {
        apply_playback();
        net_start_ap();
    }
    else
    {
        net_stop_ap();
        s_wifi_seen = now_ms();
    }
}

static void watch_connections(void)
{
    if (net_state() == NET_CONNECTED)
        s_wifi_seen = now_ms();
    if (!app_bt_ready() || bt_audio_state() == BT_NO_DEVICE || bt_audio_state() >= BT_CONNECTED)
        s_bt_seen = now_ms();
}

// Whether the Wi-Fi has not been connected for so long that the user should know.
static bool wifi_lost(void)
{
    return now_ms() - s_wifi_seen >= LOST_MS;
}

// The same for the selected Bluetooth device.
static bool bt_lost(void)
{
    return now_ms() - s_bt_seen >= LOST_MS;
}

app_device_t app_device(void)
{
    if (s_out != OUT_BLUETOOTH)
        return DEVICE_OFF;
    if (!app_bt_ready())
        return s_out_failed ? DEVICE_FAILED : DEVICE_STARTING;
    if (bt_audio_state() == BT_NO_DEVICE)
        return DEVICE_NONE;
    if (bt_audio_state() >= BT_CONNECTED)
        return DEVICE_CONNECTED;
    return bt_lost() ? DEVICE_LOST : DEVICE_WAITING;
}

/**
 * @brief Two lines for the main view
 */
typedef struct
{
    app_state_t state; ///< kind of the message
    int first;         ///< text of the first line, NO_LINE for none
    int second;        ///< text of the second line, NO_LINE for none. The one for a lost Bluetooth device contains its name
} message_t;

#define NO_LINE (-1)

static message_t playback_message(void)
{
    radio_status_t st;
    radio_get_status(&st);
    if (st.state == RADIO_STATE_PLAYING)
        return (message_t){ APP_PLAYS, NO_LINE, NO_LINE };
    if (st.state == RADIO_STATE_ERROR && st.error != RADIO_NO_ERROR)
        return (message_t){ APP_PROBLEM, st.error, TEXT_RETRY };
    return (message_t){ APP_WAITS, st.state == RADIO_STATE_BUFFERING ? TEXT_LOADING : TEXT_CONNECTING, NO_LINE };
}

// Returns the message for the reason why the SD card does not play.
static message_t card_message(int reason)
{
    switch ((player_message_t)reason)
    {
    case PLAYER_SKIPS: return (message_t){ APP_PROBLEM, TEXT_CARD_SKIPS, TEXT_CARD_SKIPS_HINT };
    case PLAYER_END: return (message_t){ APP_WAITS, TEXT_CARD_END, TEXT_CARD_END_HINT };
    case PLAYER_FOLDER_END: return (message_t){ APP_WAITS, TEXT_CARD_FOLDER_END, TEXT_CARD_END_HINT };
    case PLAYER_NO_MUSIC: return (message_t){ APP_PROBLEM, TEXT_CARD_NO_MUSIC, TEXT_CARD_NO_TITLE_HINT };
    case PLAYER_NO_CARD: return (message_t){ APP_PROBLEM, TEXT_CARD_GONE, TEXT_CARD_GONE_HINT };
    case PLAYER_UNREADABLE: return (message_t){ APP_PROBLEM, TEXT_CARD_BAD, TEXT_CARD_BAD_HINT };
    case PLAYER_NO_TITLE: return (message_t){ APP_PROBLEM, TEXT_CARD_NO_TITLE, TEXT_CARD_NO_TITLE_HINT };
    case PLAYER_NO_MEMORY: return (message_t){ APP_PROBLEM, TEXT_CARD_MEMORY, TEXT_OUTPUT_FAILED_HINT };
    default: return (message_t){ APP_PLAYS, NO_LINE, NO_LINE };
    }
}

static message_t message(void)
{
    if (s_out_failed)
        return (message_t){ APP_PROBLEM, TEXT_OUTPUT_FAILED, TEXT_OUTPUT_FAILED_HINT };
    if (!s_card && !net_has_credentials())
        return (message_t){ APP_PROBLEM, TEXT_NO_WIFI, TEXT_NO_WIFI_HINT };
    if (app_bt_ready() && bt_audio_state() == BT_NO_DEVICE)
        return (message_t){ APP_PROBLEM, TEXT_BT_NONE, TEXT_BT_NONE_HINT };
    if (!s_card && !has_station())
        return (message_t){ APP_PROBLEM, TEXT_NO_STATION, TEXT_NO_STATION_HINT };
    if (s_card_end != PLAYER_OK)
        return card_message(s_card_end);
    if (s_refused != RADIO_NO_ERROR)
        return (message_t){ APP_PROBLEM, TEXT_UNPLAYABLE, s_refused };
    if (!s_want || (s_browsing && !s_card))
        return (message_t){ APP_WAITS, s_card ? TEXT_CARD_PAUSED : TEXT_STOPPED, NO_LINE };
    if (!s_card && net_state() != NET_CONNECTED)
        return wifi_lost() ? (message_t){ APP_PROBLEM, TEXT_WIFI_LOST, TEXT_WIFI_LOST_HINT } : (message_t){ APP_WAITS, TEXT_WIFI_CONNECTING, NO_LINE };
    if (s_out == OUT_BLUETOOTH && !app_bt_ready())
        return (message_t){ APP_WAITS, TEXT_BT_STARTING, NO_LINE };
    if (s_out == OUT_BLUETOOTH && bt_audio_state() < BT_CONNECTED)
        return bt_lost() ? (message_t){ APP_PROBLEM, TEXT_BT_LOST, TEXT_BT_LOST_HINT } : (message_t){ APP_WAITS, TEXT_BT_CONNECTING, NO_LINE };
    if (s_card)
    {
        player_status_t st;
        radio_card_status(&st);
        return card_message(st.message);
    }
    if (!s_radio_on || s_new_station)
        return (message_t){ APP_WAITS, TEXT_CONNECTING, NO_LINE };
    return playback_message();
}

// The title that continues with the next start.
static void stopped_title(char *line)
{
    player_status_t st;
    radio_card_status(&st);
    utf8_copy(line, APP_LINE_SIZE, st.chosen ? st.tags.title : "");
}

app_card_t app_card_status(player_status_t *st)
{
    const int first = message().first;
    read_card(st);
    if (!s_card || !st->chosen)
        return APP_CARD_MESSAGE;
    if (first == TEXT_CARD_FOLDER_END)
        return APP_CARD_FOLDER_END;
    return first == NO_LINE || first == TEXT_CARD_PAUSED ? APP_CARD_TITLE : APP_CARD_MESSAGE;
}

void app_seek(int part, int whole)
{
    player_status_t st;
    if (app_card_status(&st) != APP_CARD_TITLE || !player_seek((int)((int64_t)st.length * part / whole)) || !s_want)
        return;
    s_new_station = true;
    s_switch_at = now_ms() + JUMP_DELAY_MS;
}

app_state_t app_state(char *first, char *second)
{
    const message_t m = message();
    snprintf(first, APP_LINE_SIZE, "%s", m.first == NO_LINE ? "" : text((text_key_t)m.first));
    if (m.second == TEXT_BT_LOST_HINT)
        snprintf(second, APP_LINE_SIZE, text(TEXT_BT_LOST_HINT), bt_audio_peer_name());
    else if (m.first == TEXT_CARD_PAUSED)
        stopped_title(second);
    else
        snprintf(second, APP_LINE_SIZE, "%s", m.second == NO_LINE ? "" : text((text_key_t)m.second));
    return m.state;
}

// Stores station and volumes if they differ from the stored values.
static void store_changes(void)
{
    if (s_station != s_stored && s_station >= 0)
    {
        s_stored = s_station;
        settings_set_station(s_station);
    }
    for (audio_output_t out = OUT_NONE + 1; out < OUT_COUNT; out++)
        settings_set_volume(out, start_step(out));
}

void app_tick(void)
{
    wallclock_tick();
    watch_connections();
    apply_output();
    bt_service();
    apply_playback();
    if (now_ms() >= s_store_at)
        store_changes();
}

void app_restart(void)
{
    store_changes();
    esp_restart();
}

void app_init(void)
{
    text_set_language((text_lang_t)settings_language());
    s_out = (audio_output_t)settings_output();
    s_stored = settings_station();
    s_station = stations_used(s_stored) ? s_stored : stations_at(0, false);
    s_refused = RADIO_NO_ERROR;
    player_shuffle(settings_shuffle());
    wallclock_init();
    for (audio_output_t out = OUT_NONE + 1; out < OUT_COUNT; out++)
    {
        s_volume[out] = settings_volume(out);
        s_volume[out] = start_step(out);
    }
    audio_out_init(radio_pcm_read, bt_key_pressed, bt_volume_changed);
    audio_out_volume(s_volume[s_out]);
    web_start();
}
