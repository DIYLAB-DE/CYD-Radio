// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include <stdio.h>
#include <string.h>
#include "app.h"
#include "card.h"
#include "host.h"
#include "settings.h"
#include "touch.h"
#include "ui.h"
#include "wallclock.h"

#define COUNT(a)  ((int)(sizeof(a) / sizeof((a)[0])))
#define T(de, en) (host_language() == LANG_DE ? (de) : (en))
#define LOST_MS   16000 ///< after this time, a missing connection counts as lost

// Every scene shows examples, never real stations, networks, devices or titles.

static const char *const s_names[LANG_COUNT][6] = {
    { "Welle Musterstadt", "Klassik Beispiel", "Nachrichten rund um die Uhr", "Jazz am Abend", "Rock Beispiel", "Oldies Beispiel" },
    { "Radio Sampletown", "Classical Example", "News around the Clock", "Jazz at Night", "Rock Example", "Oldies Example" },
};

// 70 stations. The list has favourites at the given slots.
static void use_stations(const int *favourites, int count)
{
    static station_t list[STATIONS_SLOTS];
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        station_t *s = &list[i];
        const char *name = i < COUNT(s_names[0]) ? s_names[host_language()][i] : i == 16 ? T("Schlager Beispiel", "Country Example")
                                                                             : i == 27   ? T("Welle Musterstadt", "Radio Sampletown")
                                                                             : i == 69   ? T("Ländlerfunk Süd", "Folk Radio South")
                                                                                         : NULL;
        if (name)
            snprintf(s->name, sizeof s->name, "%s", name);
        else
            snprintf(s->name, sizeof s->name, T("Beispiel %d", "Example %d"), i + 1);
        snprintf(s->url, sizeof s->url, "http://example.com/%d", i + 1);
        for (int k = 0; k < count; k++)
            s->preset |= favourites[k] == i + 1;
    }
    host_stations(list, COUNT(list));
}

static void on_select(int slot, int b)
{
    app_select_station(slot);
}

static void on_show(int page, int b)
{
    ui_show((ui_page_id_t)page);
}

static void on_play(int on, int b)
{
    app_play(on);
}

static void on_volume(int step, int b)
{
    app_set_volume(step);
}

static void on_output(int out, int b)
{
    app_set_output((audio_output_t)out);
}

static void open_page(ui_page_id_t page)
{
    ui_post(on_show, page, 0);
    host_run(400);
}

// Lets a station play. Its number in the list counts from 1.
static void play(int number, const char *title, int kbps, int left, int right)
{
    ui_post(on_select, number - 1, 0);
    host_run(1200);
    g_host.radio = (radio_status_t){ .state = RADIO_STATE_PLAYING, .error = RADIO_NO_ERROR, .bitrate_kbps = kbps, .sample_rate = 44100, .channels = 2 };
    snprintf(g_host.radio.title, sizeof g_host.radio.title, "%s", title);
    g_host.level[0] = left;
    g_host.level[1] = right;
    host_run(600);
}

static void volume(int step)
{
    ui_post(on_volume, step, 0);
    host_run(400);
}

static void fail(int number, int error)
{
    play(number, "", 0, 0, 0);
    g_host.radio.state = RADIO_STATE_ERROR;
    g_host.radio.error = error;
    host_run(600);
}

// ===================================================================
// Main view
// ===================================================================

static void prepare_usual(void)
{
    use_stations(NULL, 0);
}

static void prepare_star(void)
{
    static const int favourites[] = { 4, 6 };
    use_stations(favourites, COUNT(favourites));
}

static void run_main(void)
{
    volume(12);
    play(4, T("Beispiel Quartett - Titel des laufenden Stücks", "Example Quartet - Title of the present piece"), 128, 11, 9);
}

static void run_stopped(void)
{
    run_main();
    ui_post(on_play, false, 0);
    memset(&g_host.radio, 0, sizeof g_host.radio);
    g_host.level[0] = g_host.level[1] = 0;
    host_run(2000);
}

static void run_connecting(void)
{
    volume(8);
    ui_post(on_select, 1, 0);
    host_run(600);
}

static void prepare_long(void)
{
    static station_t s = { .url = "http://example.com/", .name = "Schlager und Oldies aus dem ganzen Land" };
    host_long_text(s.name);
    host_long_text("Großes Rundfunkorchester Musterstadt");
    host_long_text("Konzert für Klavier und Orchester Nr. 2 c-Moll, zweiter Satz, Aufnahme von 1998 im Großen Saal");
    host_stations(&s, 1);
    g_host.time -= (10 * 60 + 39) * 60;
}

static void run_long(void)
{
    volume(20);
    play(1, "Großes Rundfunkorchester Musterstadt - Konzert für Klavier und Orchester Nr. 2 c-Moll, zweiter Satz, Aufnahme von 1998 im Großen Saal", 320, 12, 11);
}

static void prepare_short_name(void)
{
    static station_t s = { .url = "http://example.com/", .name = "Schlager und Oldies aus dem ganzen Land", .short_name = "Schlager und Oldies" };
    host_stations(&s, 1);
}

static void run_text(void)
{
    volume(12);
    play(1, T("Sie hören die lange Samstagsshow mit Gästen und Musik", "You are listening to the long Saturday show with guests"), 192, 8, 8);
}

// Stations from abroad: Russian, Ukrainian, Serbian and Belarusian letters, a name that is too long for its row.
static void prepare_cyrillic(void)
{
    static const char *const names[] = { "Радио Примерск", "Ёлка и Щедрик", "Хвиля Ґанок, Їжак, Єва", "Вечерние песни, новости Примерска", "Њушкин џез", "Маё Мястэчка ў эфіры" };
    static station_t list[COUNT(names)];
    for (int i = 0; i < COUNT(names); i++)
    {
        list[i].preset = i == 1;
        snprintf(list[i].name, sizeof list[i].name, "%s", names[i]);
        snprintf(list[i].url, sizeof list[i].url, "http://example.com/%d", i + 1);
    }
    host_long_text(names[3]);
    host_stations(list, COUNT(list));
}

static void run_cyrillic(void)
{
    volume(12);
    play(1, "Ансамбль Пример - Вечерняя песня о лете", 128, 11, 9);
}

static void run_cyrillic_long(void)
{
    volume(12);
    play(4, "Оркестр Примерска - Концерт для фортепиано с оркестром, вторая часть", 192, 8, 10);
}

static void run_no_title(void)
{
    volume(12);
    play(2, "", 256, 7, 10);
}

static void run_error(void)
{
    volume(12);
    fail(5, TEXT_ERR_UNREACHABLE);
}

static void run_unplayable(void)
{
    volume(12);
    fail(3, TEXT_ERR_NOT_MP3);
}

static void prepare_no_wifi(void)
{
    use_stations(NULL, 0);
    g_host.credentials = false;
    g_host.net = NET_OFF;
    g_host.time = 5;
}

static void run_no_wifi(void)
{
    ui_post(on_volume, 12, 0);
    ui_post(on_play, true, 0);
    open_page(PAGE_RADIO);
    g_host.net = NET_OFF;
    host_run(600);
}

static void run_wifi_lost(void)
{
    volume(12);
    ui_post(on_select, 3, 0);
    g_host.net = NET_CONNECTING;
    host_run(LOST_MS);
}

static void run_bt_lost(void)
{
    volume(1);
    ui_post(on_select, 3, 0);
    g_host.bt = BT_DISCONNECTED;
    host_run(LOST_MS);
}

static void run_bt_none(void)
{
    volume(12);
    ui_post(on_select, 3, 0);
    g_host.bt = BT_NO_DEVICE;
    host_run(600);
}

static void prepare_no_time(void)
{
    use_stations(NULL, 0);
    g_host.time = 5;
}

static void run_no_time(void)
{
    volume(12);
    play(4, T("Beispiel Quartett - Titel des laufenden Stücks", "Example Quartet - Title of the present piece"), 128, 9, 8);
}

static void run_dac_muted(void)
{
    ui_post(on_output, OUT_I2S, 0);
    volume(0);
    play(6, T("Beispiel Quartett - Titel des laufenden Stücks", "Example Quartet - Title of the present piece"), 192, 11, 10);
}

static void run_messages(void)
{
    // Every message of the controller must fit, the picture shows the last one
    for (int error = TEXT_ERR_NOT_MP3; error <= TEXT_ERR_MEMORY; error++)
        fail(2, error);
    g_host.output_fails = true;
    ui_post(on_output, OUT_I2S, 0);
    host_run(600);
}

// ===================================================================
// Station list
// ===================================================================

static void run_list(void)
{
    run_main();
    open_page(PAGE_STATIONS);
}

static void run_list_cyrillic(void)
{
    run_cyrillic_long();
    open_page(PAGE_STATIONS);
}

static void prepare_list_stars(void)
{
    static const int favourites[] = { 3, 4, 17, 28, 70, 40, 41, 42, 43, 44, 45, 46 };
    host_long_text(s_names[host_language()][2]);
    use_stations(favourites, COUNT(favourites));
}

static void run_filter(void)
{
    run_list();
    host_tap(180, 20);
    // The favourites 40 to 46 lie between those in the draft
    host_tap(294, 200);
}

static void run_list_end(void)
{
    run_list();
    for (int i = 0; i < 14; i++)
        host_tap(294, 200);
}

static void prepare_empty(void)
{
    host_stations(NULL, 0);
}

static void run_list_empty(void)
{
    open_page(PAGE_STATIONS);
}

// ===================================================================
// Other pages
// ===================================================================

static void run_menu(void)
{
    open_page(PAGE_MENU);
}

static void run_output(void)
{
    open_page(PAGE_OUTPUT);
}

static void run_bluetooth(void)
{
    open_page(PAGE_BLUETOOTH);
}

static void run_bluetooth_lost(void)
{
    g_host.bt = BT_DISCONNECTED;
    host_run(LOST_MS);
    open_page(PAGE_BLUETOOTH);
}

static void run_bluetooth_none(void)
{
    g_host.bt = BT_NO_DEVICE;
    open_page(PAGE_BLUETOOTH);
}

static void run_bluetooth_off(void)
{
    ui_post(on_output, OUT_I2S, 0);
    open_page(PAGE_BLUETOOTH);
}

static void run_forget(void)
{
    open_page(PAGE_FORGET);
}

static void run_search(void)
{
    open_page(PAGE_DEVICES);
}

static void run_devices(void)
{
    static const char *const names[LANG_COUNT][5] = {
        { "Wohnzimmer", "Kopfhörer", "Küchenradio Beispiel", "Tragbarer Lautsprecher mit Namen", "Beispielauto" },
        { "Living room", "Headphones", "Kitchen speaker", "Portable speaker with long name", "Example car" },
    };
    host_long_text(names[host_language()][3]);
    open_page(PAGE_DEVICES);
    g_host.nfound = COUNT(names[0]);
    for (int i = 0; i < g_host.nfound; i++)
        snprintf(g_host.found[i].name, sizeof g_host.found[i].name, "%s", names[host_language()][i]);
    g_host.scanning = false;
    host_run(500);
}

static void run_nothing(void)
{
    open_page(PAGE_DEVICES);
    g_host.scanning = false;
    host_run(500);
}

static void run_wifi(void)
{
    g_host.rssi = -65;
    open_page(PAGE_WIFI);
}

static void run_wifi_none(void)
{
    open_page(PAGE_WIFI);
    g_host.net = NET_OFF;
    host_run(500);
}

static void run_setup(void)
{
    open_page(PAGE_SETUP);
}

static void run_setup_trying(void)
{
    open_page(PAGE_SETUP);
    g_host.attempt = NET_TRY_RUNNING;
    host_run(500);
}

static void run_setup_done(void)
{
    open_page(PAGE_SETUP);
    g_host.attempt = NET_TRY_OK;
    host_run(500);
}

static void run_setup_failed(void)
{
    open_page(PAGE_SETUP);
    g_host.attempt = NET_TRY_FAILED;
    host_run(500);
}

static void run_settings(void)
{
    open_page(PAGE_SETTINGS);
}

static void run_language(void)
{
    open_page(PAGE_LANGUAGE);
}

static void run_zone(void)
{
    open_page(PAGE_ZONE);
}

static void run_brightness(void)
{
    open_page(PAGE_BRIGHTNESS);
}

static void run_info(void)
{
    open_page(PAGE_INFO);
}

static void run_calibration(void)
{
    open_page(PAGE_CALIBRATE);
}

static void run_calibration_short(void)
{
    open_page(PAGE_CALIBRATE);
    for (int i = 0; i < 2; i++)
        host_tap(100, 100);
    host_touch_briefly(100, 100);
}

// ===================================================================
// Operation, checks the effect of every key instead of the picture
// ===================================================================

#define EXPECT(x) host_expect((x), #x)

// Taps and expects a page afterwards.
static void lead(int x, int y, ui_page_id_t page, const char *what)
{
    host_tap(x, y);
    host_expect(ui_current() == page, what);
}

// The pages may only draw what changes, a page at rest draws nothing.
static void rest(const char *what)
{
    host_run(1000);
    host_pixels();
    host_run(5000);
    host_expect(host_pixels() == 0, what);
}

static void prepare_gaps(void)
{
    static station_t list[STATIONS_SLOTS];
    for (int i = 2; i < STATIONS_SLOTS; i += 3)
    {
        snprintf(list[i].name, sizeof list[i].name, "Beispiel %d", i + 1);
        snprintf(list[i].url, sizeof list[i].url, "http://example.com/%d", i + 1);
    }
    host_stations(list, STATIONS_SLOTS);
}

static void prepare_three(void)
{
    static station_t list[3];
    for (int i = 0; i < COUNT(list); i++)
    {
        snprintf(list[i].name, sizeof list[i].name, "Beispiel %d", i + 1);
        snprintf(list[i].url, sizeof list[i].url, "http://example.com/%d", i + 1);
    }
    host_stations(list, COUNT(list));
}

static void on_clear(int slot, int b)
{
    const station_t none = { 0 };
    EXPECT(app_edit_station(slot, &none));
}

// The station list changes over the web interface while the finger is on a row: nothing is selected, the row may contain another station or none by now.
static void run_keys_list(void)
{
    ui_post(on_select, 1, 0);
    open_page(PAGE_STATIONS);
    host_press(100, 140);
    ui_post(on_clear, 2, 0);
    host_release();
    EXPECT(ui_current() == PAGE_STATIONS && app_station() == 1 && app_playing());
    host_expect_complete("Liste ohne den letzten Sender");
    host_press(100, 60);
    ui_post(on_clear, 0, 0);
    host_release();
    EXPECT(ui_current() == PAGE_STATIONS && app_station() == 1 && app_playing());
    lead(100, 60, PAGE_RADIO, "eine Zeile der geänderten Liste führt zur Hauptansicht");
    EXPECT(app_station() == 1 && app_playing());
}

static void run_keys_radio(void)
{
    EXPECT(app_station() == 2 && !app_playing());
    host_tap(130, 216);
    EXPECT(app_station() == 5 && app_playing());
    host_tap(26, 216);
    host_tap(26, 216);
    EXPECT(app_station() == 68);
    host_tap(78, 216);
    EXPECT(!app_playing());
    const int step = app_volume(app_output());
    host_tap(238, 216);
    host_tap(238, 216);
    host_tap(185, 216);
    EXPECT(app_volume(app_output()) == step + 1);
    host_tap(300, 46);
    EXPECT(stations_favourite(68) && stations_count(true) == 1);
    host_tap(270, 10);
    EXPECT(stations_count(true) == 0);
    rest("Hauptansicht in Ruhe");

    // The finger slides off a key: nothing happens. It returns to it: the key counts
    host_press(78, 216);
    host_press(78, 100);
    host_press(78, 216);
    host_release();
    EXPECT(!app_playing());
    host_press(78, 216);
    host_press(80, 180);
    host_release();
    EXPECT(app_playing());

    lead(292, 216, PAGE_STATIONS, "die Listentaste öffnet die Senderliste");
    rest("Senderliste in Ruhe");
    lead(234, 43, PAGE_MENU, "die Regler reichen bis unter den Kopf der Liste");
    lead(300, 20, PAGE_RADIO, "das Kreuz im Menü führt zur Hauptansicht");
    lead(292, 216, PAGE_STATIONS, "die Senderliste öffnet sich noch einmal");
    lead(300, 43, PAGE_RADIO, "das Kreuz der Liste führt zur Hauptansicht");
    host_tap(292, 216);
    host_tap(294, 90);
    host_tap(294, 90);
    lead(234, 46, PAGE_RADIO, "die erste Zeile ist unter dem Kopf der Liste zu treffen");
    EXPECT(app_station() == 26 && app_playing());
}

static void run_keys_menu(void)
{
    static const struct
    {
        int x, y;
        ui_page_id_t page;
    } menu[] = { { 80, 80, PAGE_OUTPUT }, { 240, 80, PAGE_BLUETOOTH }, { 80, 140, PAGE_WIFI }, { 240, 140, PAGE_SETTINGS }, { 240, 200, PAGE_INFO } },
      settings[] = { { 80, 80, PAGE_LANGUAGE }, { 240, 80, PAGE_ZONE }, { 80, 140, PAGE_BRIGHTNESS } };

    open_page(PAGE_MENU);
    rest("Menü in Ruhe");
    for (int i = 0; i < COUNT(menu); i++)
    {
        lead(menu[i].x, menu[i].y, menu[i].page, "eine Kachel im Menü öffnet ihre Seite");
        rest("Seite aus dem Menü in Ruhe");
        lead(300, 20, PAGE_MENU, "das Kreuz führt zurück ins Menü");
    }
    host_tap(240, 140);
    for (int i = 0; i < COUNT(settings); i++)
    {
        lead(settings[i].x, settings[i].y, settings[i].page, "eine Kachel in den Einstellungen öffnet ihre Seite");
        rest("Seite aus den Einstellungen in Ruhe");
        lead(300, 20, PAGE_SETTINGS, "das Kreuz führt zurück in die Einstellungen");
    }

    const bool rotated = settings_rotated();
    lead(240, 140, PAGE_SETTINGS, "Bild drehen bleibt in den Einstellungen");
    EXPECT(settings_rotated() != rotated);
    host_tap(80, 140);
    host_tap(80, 216);
    host_tap(80, 216);
    host_tap(240, 216);
    EXPECT(settings_brightness() == 70);
    for (int i = 0; i < 12; i++)
        host_tap(80, 216);
    EXPECT(settings_brightness() == SETTINGS_BRIGHTNESS_MIN);
    host_tap(300, 20);
    host_tap(240, 80);
    host_tap(100, 80);
    EXPECT(settings_zone() == 12);
    host_tap(294, 190);
    host_tap(294, 190);
    host_tap(294, 90);
    host_tap(100, 80);
    EXPECT(settings_zone() == 15);
    host_tap(300, 20);
    host_tap(80, 80);
    host_tap(100, host_language() == LANG_DE ? 120 : 70);
    EXPECT(text_language() != host_language() && settings_language() != (int)host_language());
}

static void run_keys_bluetooth(void)
{
    open_page(PAGE_BLUETOOTH);
    lead(80, 216, PAGE_DEVICES, "Gerät suchen öffnet die Suche");
    EXPECT(g_host.scanning);
    g_host.nfound = 5;
    for (int i = 0; i < 5; i++)
        snprintf(g_host.found[i].name, sizeof g_host.found[i].name, "Beispiel %d", i + 1);
    host_run(500);
    host_tap(240, 20);
    EXPECT(!g_host.scanning);
    rest("Geräteliste in Ruhe");
    host_tap(294, 190);
    lead(100, 210, PAGE_BLUETOOTH, "ein Gerät führt zurück zu Bluetooth");
    EXPECT(strcmp(g_host.peer, "Beispiel 5") == 0);
    lead(240, 216, PAGE_FORGET, "Vergessen fragt nach");
    lead(80, 216, PAGE_BLUETOOTH, "Behalten führt zurück");
    EXPECT(g_host.bt != BT_NO_DEVICE);
    host_tap(240, 216);
    lead(240, 216, PAGE_BLUETOOTH, "Vergessen führt zurück");
    EXPECT(g_host.bt == BT_NO_DEVICE);
    lead(240, 216, PAGE_BLUETOOTH, "ohne Gerät gibt es nichts zu vergessen");
    host_tap(80, 216);
    EXPECT(g_host.scanning);
    lead(300, 20, PAGE_BLUETOOTH, "das Kreuz verlässt die Suche");
    EXPECT(!g_host.scanning);
    host_tap(300, 20);
    host_tap(80, 80);
    host_tap(100, 140);
    EXPECT(app_output() == OUT_I2S);
    host_tap(300, 20);
    host_tap(240, 80);
    host_tap(160, 216);
    EXPECT(app_output() == OUT_BLUETOOTH);
}

static void run_keys_setup(void)
{
    open_page(PAGE_WIFI);
    lead(160, 216, PAGE_SETUP, "WLAN neu einrichten öffnet die Einrichtung");
    EXPECT(g_host.net == NET_AP);
    lead(300, 20, PAGE_RADIO, "das Kreuz verlässt die Einrichtung");
    EXPECT(g_host.net != NET_AP);
    open_page(PAGE_SETUP);
    g_host.attempt = NET_TRY_OK;
    host_run(6000);
    EXPECT(ui_current() == PAGE_RADIO);
    open_page(PAGE_SETTINGS);
    lead(160, 210, PAGE_CALIBRATE, "Touch einstellen öffnet die Kalibrierung");
    host_run(31000);
    EXPECT(ui_current() == PAGE_SETTINGS);
    host_tap(160, 210);
    for (int i = 0; i < TOUCH_CALIB_POINTS; i++)
        host_tap(100, 100);
    EXPECT(ui_current() == PAGE_SETTINGS);
}

static void on_zone(int index, int b)
{
    wallclock_set_zone(index);
}

// Shows every text that depends on a value once, the host reports those that do not fit.
static void run_values(void)
{
    static const bt_state_t states[] = { BT_NO_DEVICE, BT_CONNECTED };
    for (int i = 0; i < wallclock_zones(); i++)
    {
        ui_post(on_zone, i, 0);
        open_page(PAGE_SETTINGS);
        open_page(PAGE_ZONE);
    }
    open_page(PAGE_RADIO);
    for (int i = 0; i < 365; i++)
    {
        g_host.time += 24 * 60 * 60;
        host_run(300);
    }
    for (int i = 0; i < COUNT(states); i++)
    {
        g_host.bt = states[i];
        open_page(PAGE_MENU);
        open_page(PAGE_INFO);
    }
    for (sd_state_t card = SD_CHECKING; card <= SD_READABLE; card++)
    {
        g_host.card = card;
        g_host.card_files = 99999;
        host_run(300);
    }
    g_host.net = NET_CONNECTING;
    open_page(PAGE_WIFI);
    open_page(PAGE_MENU);
    g_host.net = NET_CONNECTED;
    for (g_host.rssi = -90; g_host.rssi < -40; g_host.rssi += 10)
        open_page(PAGE_WIFI);
    g_host.output_fails = true;
    ui_post(on_output, OUT_I2S, 0);
    open_page(PAGE_MENU);
    ui_post(on_output, OUT_BLUETOOTH, 0);
    open_page(PAGE_BLUETOOTH);
    open_page(PAGE_MENU);
}

static void prepare_first(void)
{
    g_host.calibrated = false;
    g_host.credentials = false;
    g_host.net = NET_OFF;
}

static void run_first(void)
{
    EXPECT(ui_current() == PAGE_CALIBRATE);
    host_run(60000);
    EXPECT(ui_current() == PAGE_CALIBRATE);
    for (int i = 0; i < TOUCH_CALIB_POINTS; i++)
        host_tap(100, 100);
    EXPECT(ui_current() == PAGE_SETUP);
}

static void run_first_calibration(void)
{
    EXPECT(ui_current() == PAGE_CALIBRATE);
}

// ===================================================================
// SD player
// ===================================================================

#define FOLDER (-2) ///< row for a folder
#define NOTE   (-1) ///< row for a title without a number

typedef struct
{
    int number;
    const char *de, *en;
} name_t;

static void on_pick(int row, int b)
{
    app_pick(row);
}

static void show_page(ui_page_id_t page)
{
    open_page(page);
    host_run(300);
}

static void use_list(const char *folder, int first, int count, int chosen, const name_t *names, int n)
{
    g_card.list = (player_list_t){ .state = LIST_READY, .root = !folder, .first = first, .count = count, .chosen = chosen };
    snprintf(g_card.list.folder, sizeof g_card.list.folder, "%s", folder ? folder : "");
    memset(g_card.rows, 0, sizeof g_card.rows);
    for (int i = 0; i < n; i++)
    {
        g_card.rows[i] = (player_row_t){ .folder = names[i].number == FOLDER, .number = names[i].number < 0 ? -1 : names[i].number, .chosen = first + i == chosen };
        snprintf(g_card.rows[i].name, sizeof g_card.rows[i].name, "%s", T(names[i].de, names[i].en));
    }
    card_changed();
}

static void use_title(const char *album, const char *performer, const char *title, int seconds, int length)
{
    g_card.status = (player_status_t){ .chosen = true, .seconds = seconds, .length = length };
    snprintf(g_card.status.tags.album, sizeof g_card.status.tags.album, "%s", album);
    snprintf(g_card.status.tags.performer, sizeof g_card.status.tags.performer, "%s", performer);
    snprintf(g_card.status.tags.title, sizeof g_card.status.tags.title, "%s", title);
}

static void use_place(int number, int titles)
{
    g_card.status.number = number;
    g_card.status.titles = titles;
}

static void play_card(int kbps, int left, int right)
{
    g_card.rows[0] = (player_row_t){ .number = -1, .name = "x" };
    ui_post(on_pick, 0, 0);
    host_run(600);
    g_host.radio = (radio_status_t){ .state = RADIO_STATE_PLAYING, .error = RADIO_NO_ERROR, .bitrate_kbps = kbps, .sample_rate = 44100, .channels = 2 };
    g_host.level[0] = left;
    g_host.level[1] = right;
    host_run(600);
}

static void stop_sound(void)
{
    memset(&g_host.radio, 0, sizeof g_host.radio);
    g_host.level[0] = g_host.level[1] = 0;
}

static void usual_title(void)
{
    use_title(T("Sommerabend", "Summer Evening"), T("Beispiel Quartett", "Example Quartet"), T("Titel des laufenden Stücks", "Title of the present piece"), 154, 245);
    use_place(4, 14);
}

// ===================================================================
// SD player: main view
// ===================================================================

static void run_card_plays(void)
{
    usual_title();
    play_card(320, 11, 9);
}

static void on_shuffle(int on, int b)
{
    app_set_shuffle(on);
}

static void run_card_shuffled(void)
{
    ui_post(on_shuffle, true, 0);
    run_card_plays();
    use_place(311, 412);
    host_run(500);
}

// The place is not known yet, and the shortest bar.
static void run_card_begins(void)
{
    run_card_plays();
    use_place(0, 0);
    g_card.status.seconds = 1;
    host_run(500);
}

static void run_card_stopped(void)
{
    run_card_plays();
    ui_post(on_play, false, 0);
    stop_sound();
    host_run(2000);
}

static void run_card_long(void)
{
    const char *album = T("Die schönsten Konzerte aus Musterstadt", "The finest concerts from Sampletown");
    const char *performer = T("Großes Rundfunkorchester Musterstadt", "Great Radio Orchestra of Sampletown");
    host_long_text(album);
    host_long_text(performer);
    use_title(album, performer,
              T("Konzert für Klavier und Orchester Nr. 2 c-Moll, zweiter Satz, Aufnahme von 1998", "Concerto for piano and orchestra No. 2 in C minor, second movement, 1998"), 728, 3754);
    use_place(137, 1412);
    ui_post(on_shuffle, true, 0);
    play_card(192, 9, 10);
}

static void run_card_cyrillic(void)
{
    use_title("Летний вечер", "Ансамбль Пример", "Щедрый июль и ёжик", 154, 245);
    use_place(4, 14);
    play_card(320, 11, 9);
}

static void run_card_file_name(void)
{
    use_title(T("Urlaub", "Holiday"), "", T("Aufnahme am Strand", "Recording on the beach"), 7, 0);
    play_card(128, 7, 6);
}

static void prepare_card_no_wifi(void)
{
    g_host.credentials = false;
    g_host.net = NET_OFF;
    g_host.time = 0;
}

static void run_card_no_wifi(void)
{
    open_page(PAGE_RADIO);
    run_card_plays();
}

static void run_card_message(player_message_t message)
{
    run_card_plays();
    g_card.status.message = message;
    if (message == PLAYER_FOLDER_END)
        use_place(0, 14);
    stop_sound();
    host_run(2000);
}

static void run_card_unplayable(void)
{
    run_card_message(PLAYER_SKIPS);
    host_expect(app_playing(), "ein übersprungener Titel beendet die Wiedergabe nicht");
}

static void run_card_removed(void)
{
    run_card_message(PLAYER_NO_CARD);
    host_expect(!app_playing(), "ohne Karte endet die Wiedergabe");
}

static void run_card_end(void)
{
    run_card_message(PLAYER_END);
    host_expect(!app_playing(), "am Ende der Karte endet die Wiedergabe");
}

static void run_card_folder_end(void)
{
    run_card_message(PLAYER_FOLDER_END);
    host_expect(!app_playing(), "am Ende des Ordners endet die Wiedergabe");
}

// Every message must fit, the picture shows the last one.
static void run_card_messages(void)
{
    for (player_message_t m = PLAYER_SKIPS; m <= PLAYER_NO_MEMORY; m++)
        run_card_message(m);
}

// ===================================================================
// SD player: list
// ===================================================================

static void run_card_top(void)
{
    static const name_t names[] = { { FOLDER, "Hörspiele", "Audio plays" }, { FOLDER, "Jazz", "Jazz" }, { FOLDER, "Kinderlieder", "Songs for children" }, { FOLDER, "Übungen für Klavier", "Piano practice" }, { FOLDER, "Urlaub", "Holiday" } };
    use_list(NULL, 0, 12, -1, names, COUNT(names));
    show_page(PAGE_CARD);
}

static void run_card_titles(void)
{
    static const name_t names[] = { { 2, "Am Fluss", "By the River" }, { 3, "Langsamer Walzer", "Slow Waltz" }, { 4, "Titel des laufenden Stücks", "Title of the present piece" }, { 5, "Regen im August", "Rain in August" }, { 6, "Das letzte Boot", "The Last Boat" } };
    use_list(T("Sommerabend", "Summer Evening"), 1, 14, 3, names, COUNT(names));
    show_page(PAGE_CARD);
}

static void run_card_parent(void)
{
    static const name_t names[] = { { FOLDER, "Frühe Aufnahmen", "Early Recordings" }, { FOLDER, "Im Kellerclub", "At the Cellar Club" }, { FOLDER, "Sommerabend", "Summer Evening" }, { FOLDER, "Zugaben", "Encores" }, { NOTE, "Ansage", "Announcement" } };
    use_list("Jazz", 0, 9, 2, names, COUNT(names));
    show_page(PAGE_CARD);
}

static void run_card_long_names(void)
{
    static const name_t names[] = {
        { FOLDER, "Aufnahmen aus dem Großen Saal, Winter", "Recordings from the Great Hall, winter" },
        { 9, "Konzert für Klavier und Orchester Nr. 2", "Concerto for piano and orchestra No. 2" },
        { 10, "Konzert für Klavier und Orchester Nr. 2, Zugabe", "Concerto for piano and orchestra No. 2, encore" },
        { NOTE, "Einspielprobe vor dem Konzert", "Sound check before the concert" },
        { NOTE, "Schlussapplaus", "Final applause" },
    };
    const char *folder = T("Die schönsten Konzerte aus Musterstadt", "The finest concerts from Sampletown");
    host_long_text(folder);
    for (int i = 0; i < 4; i++)
        host_long_text(T(names[i].de, names[i].en));
    use_list(folder, 996, 1234, 998, names, COUNT(names));
    show_page(PAGE_CARD);
}

static void run_card_names_cyrillic(void)
{
    static const name_t names[] = {
        { FOLDER, "Концерты", "Концерты" },
        { 1, "Вечерняя песня", "Вечерняя песня" },
        { 2, "Щедрый июль и ёжик", "Щедрый июль и ёжик" },
        { 3, "Концерт для фортепиано с оркестром", "Концерт для фортепиано с оркестром" },
        { NOTE, "Ґудзик, Їжак, Єва", "Ґудзик, Їжак, Єва" },
    };
    host_long_text(names[3].de);
    use_list("Летний вечер", 0, 9, 2, names, COUNT(names));
    show_page(PAGE_CARD);
}

static void run_card_state(player_list_state_t state)
{
    show_page(PAGE_CARD);
    g_card.list = (player_list_t){ .state = state, .chosen = -1 };
    card_changed();
    host_run(700);
}

static void run_card_reading(void)
{
    run_card_state(LIST_READING);
}

static void run_card_no_card(void)
{
    run_card_state(LIST_NO_CARD);
}

static void run_card_unreadable(void)
{
    run_card_state(LIST_UNREADABLE);
}

static void run_card_nothing(void)
{
    use_list(NULL, 0, 0, -1, NULL, 0);
    show_page(PAGE_CARD);
}

static void run_card_empty_folder(void)
{
    use_list(T("Urlaub", "Holiday"), 0, 0, -1, NULL, 0);
    show_page(PAGE_CARD);
}

static void run_card_menu(void)
{
    run_card_plays();
    show_page(PAGE_MENU);
}

// ===================================================================
// SD player: operation
// ===================================================================

static bool s_station; ///< a station is wanted

static void on_station_play(const char *url, bool https)
{
    s_station = url != NULL;
}

static void run_card_keys(void)
{
    g_host.on_play = on_station_play;
    ui_post(on_select, 1, 0);
    host_run(1500);
    EXPECT(s_station && !app_card());

    // The station pauses while the folders are shown and continues if nothing is chosen
    run_card_top();
    EXPECT(g_card.browsing && !s_station);
    rest("Liste der Karte in Ruhe");
    host_tap(294, 190);
    host_tap(294, 90);
    EXPECT(g_card.turned == 1 && g_card.left == 0);
    host_tap(180, 20);
    EXPECT(g_card.left == 0);
    host_tap(300, 20);
    host_run(1500);
    EXPECT(ui_current() == PAGE_RADIO && !g_card.browsing && s_station && app_station() == 1);

    // Folders open in the list, a title leads to the main view
    show_page(PAGE_MENU);
    host_tap(80, 200);
    EXPECT(ui_current() == PAGE_CARD);
    host_tap(100, 60);
    EXPECT(g_card.picked == 0 && ui_current() == PAGE_CARD && !g_card.plays);
    run_card_titles();
    host_tap(180, 20);
    EXPECT(g_card.left == 1);
    host_tap(294, 90);
    EXPECT(g_card.turned == 0);
    usual_title();
    host_tap(100, 140);
    host_run(600);
    EXPECT(g_card.picked == 2 && ui_current() == PAGE_RADIO && !g_card.browsing && g_card.plays && app_card() && app_playing() && !s_station && app_station() < 0);
    g_host.radio.state = RADIO_STATE_PLAYING;
    rest("Hauptansicht mit Karte in Ruhe");
    host_tap(300, 20);
    EXPECT(stations_count(true) == 0 && !settings_shuffle());
    // For the card, the row has seven keys, the header has none
    host_expect_complete("Tastenreihe für die Karte");
    const int volume = app_volume(app_output());
    host_tap(161, 216);
    EXPECT(g_card.shuffled && settings_shuffle() && app_playing());
    rest("Hauptansicht mit Zufallswiedergabe in Ruhe");
    host_tap(100, 20);
    host_tap(232, 20);
    host_tap(161, 180);
    EXPECT(g_card.shuffled && settings_shuffle());
    host_tap(139, 194);
    EXPECT(!g_card.shuffled && !settings_shuffle());
    host_tap(183, 238);
    EXPECT(g_card.shuffled && settings_shuffle() && g_card.stepped == 0 && app_volume(app_output()) == volume);
    host_tap(94, 216);
    host_tap(136, 216);
    host_tap(23, 216);
    EXPECT(g_card.stepped == 1);
    host_tap(186, 216);
    EXPECT(app_volume(app_output()) == volume - 1);
    host_tap(231, 216);
    host_tap(272, 216);
    EXPECT(app_volume(app_output()) == volume + 1);
    host_tap(206, 216);
    host_tap(69, 216);
    EXPECT(!app_playing() && app_volume(app_output()) == volume && settings_shuffle());

    // The source changes while the page is shown, and while the finger is on the key that goes away
    ui_post(on_select, 3, 0);
    host_run(1500);
    EXPECT(ui_current() == PAGE_RADIO && !app_card());
    host_expect_complete("Tastenreihe nach dem Wechsel zum Sender");
    host_tap(161, 216);
    EXPECT(settings_shuffle() && app_volume(app_output()) == volume - 1);
    host_tap(238, 216);
    ui_post(on_pick, 2, 0);
    host_run(1500);
    EXPECT(ui_current() == PAGE_RADIO && app_card());
    host_expect_complete("Tastenreihe nach dem Wechsel zur Karte");
    host_press(161, 216);
    ui_post(on_select, 3, 0);
    host_run(1500);
    host_release();
    EXPECT(!app_card() && settings_shuffle() && app_volume(app_output()) == volume);
    host_expect_complete("Tastenreihe nach dem Wechsel mit dem Finger auf der Taste");
    ui_post(on_pick, 2, 0);
    host_run(1500);
    host_tap(297, 216);
    EXPECT(ui_current() == PAGE_CARD);

    // The menu leads back to the stations, the selection of one ends the use of the card
    host_tap(234, 20);
    EXPECT(ui_current() == PAGE_MENU);
    host_tap(80, 200);
    EXPECT(ui_current() == PAGE_STATIONS && app_card());
    host_tap(100, 60);
    host_run(1500);
    EXPECT(ui_current() == PAGE_RADIO && !app_card() && s_station);
    host_tap(300, 20);
    EXPECT(settings_shuffle() && stations_count(true) == 1);
    show_page(PAGE_CARD);
    ui_post(on_select, 2, 0);
    host_run(1500);
    EXPECT(ui_current() == PAGE_RADIO && s_station && !g_card.browsing);

    // Without a Wi-Fi the card plays, the station does not
    g_host.net = NET_OFF;
    host_run(500);
    show_page(PAGE_CARD);
    g_card.plays = false;
    host_tap(100, 140);
    host_run(600);
    EXPECT(g_card.plays && app_playing());
}

// The key at the right of a folder and a long press on its row play it, a short touch opens it.
static void run_card_folder(void)
{
    usual_title();
    ui_post(on_shuffle, true, 0);
    run_card_parent();
    host_expect_complete("Liste mit Abspieltasten");
    host_tap(218, 60);
    EXPECT(g_card.picked == 0 && g_card.folder < 0 && ui_current() == PAGE_CARD && !g_card.plays && settings_shuffle());
    host_tap(225, 100);
    host_run(300);
    EXPECT(g_card.picked == 0 && g_card.folder == 1 && ui_current() == PAGE_RADIO && !g_card.browsing && g_card.plays);
    EXPECT(app_card() && app_playing() && !settings_shuffle() && !g_card.shuffled);
    run_card_parent();
    host_tap(265, 158);
    EXPECT(g_card.folder == 2 && ui_current() == PAGE_RADIO);

    // The long press takes effect while the finger is still on the glass. The release has no effect, neither has the key that is now below the finger
    run_card_parent();
    g_card.folder = g_card.picked = -1;
    host_press(69, 170);
    host_run(200);
    EXPECT(g_card.folder < 0 && ui_current() == PAGE_CARD);
    host_run(400);
    EXPECT(g_card.folder == 3 && ui_current() == PAGE_RADIO);
    host_press(69, 216);
    host_run(1000);
    host_release();
    EXPECT(app_playing() && g_card.folder == 3 && g_card.picked < 0);

    // A title, a key and a finger that leaves the row behave as before
    run_card_parent();
    host_press(100, 220);
    host_run(1500);
    EXPECT(g_card.picked < 0 && g_card.folder == 3 && ui_current() == PAGE_CARD);
    host_release();
    EXPECT(g_card.picked == 4 && g_card.folder == 3 && ui_current() == PAGE_RADIO);
    run_card_parent();
    g_card.folder = g_card.picked = -1;
    host_press(180, 20);
    host_run(1500);
    EXPECT(g_card.left == 0);
    host_release();
    EXPECT(g_card.left == 1 && g_card.folder < 0);
    host_press(244, 60);
    host_run(1500);
    EXPECT(g_card.folder < 0);
    host_press(244, 160);
    host_run(1000);
    host_release();
    host_press(100, 60);
    host_press(100, 160);
    host_run(1000);
    host_release();
    EXPECT(g_card.folder < 0 && g_card.picked < 0 && ui_current() == PAGE_CARD);
    host_expect_complete("Liste nach dem Abrutschen");
    // The title in the last row has no play key
    host_tap(244, 220);
    EXPECT(g_card.folder < 0 && g_card.picked == 4);
}

// Checks after a change how many pixels it has cost, and that the picture is complete.
static void cost(long most, const char *what)
{
    const long pixels = host_pixels();
    host_expect(pixels > 0 && pixels <= most, what);
    host_expect_complete(what);
    host_pixels();
}

static void on_favourite(int slot, int on)
{
    stations_set_favourite(slot, on);
}

// Every change on a page may only draw the rows, keys and texts that it concerns.
static void run_parts(void)
{
    const long row = 268 * 40, tall = 268 * 48, wide = 320 * 60, arrow = 52 * 99, title = 160 * 40, header = 215 * 44, label = 160 * 48, line = 300 * 26, hint = 300 * 51;

    open_page(PAGE_STATIONS);
    host_pixels();
    host_tap(294, 200);
    cost(5 * row + 3 * arrow, "Senderliste: erste Seite weiter");
    host_tap(294, 200);
    cost(5 * row + 2 * arrow, "Senderliste: nächste Seite weiter");
    ui_post(on_select, 11, 0);
    host_run(400);
    cost(row + title, "Senderliste: Auswahl rückt in die Liste");
    ui_post(on_select, 13, 0);
    host_run(400);
    cost(2 * row + title, "Senderliste: Auswahl wechselt die Zeile");
    ui_post(on_favourite, 12, 1);
    host_run(400);
    cost(row, "Senderliste: Favorit");
    host_tap(180, 20);
    cost(5 * row + 2 * 44 * 40 + title + 2 * arrow, "Senderliste: nur Favoriten");
    ui_post(on_favourite, 12, 0);
    host_run(400);
    cost(LCD_WIDTH * LCD_HEIGHT, "Senderliste: letzter Favorit entfällt");

    run_card_titles();
    host_pixels();
    g_card.rows[2].chosen = false;
    g_card.rows[3].chosen = true;
    g_card.list.chosen++;
    card_changed();
    host_run(400);
    cost(2 * row + title, "SD-Karte: der nächste Titel spielt");
    g_card.list.first = 0;
    card_changed();
    host_run(400);
    cost(arrow, "SD-Karte: Anfang der Liste");

    ui_post(on_zone, 10, 0);
    open_page(PAGE_ZONE);
    host_pixels();
    host_tap(100, 70);
    cost(3 * tall, "Zeitzone: andere Zeile gewählt");
    host_tap(100, 70);
    cost(2 * tall, "Zeitzone: gewählte Zeile noch einmal");
    host_tap(294, 200);
    cost(4 * tall + 2 * arrow, "Zeitzone: eine Seite weiter");

    open_page(PAGE_OUTPUT);
    host_pixels();
    host_tap(100, 140);
    cost(3 * wide, "Ton: andere Ausgabe");
    host_tap(100, 80);
    cost(3 * wide, "Ton: zurück");

    open_page(PAGE_BRIGHTNESS);
    host_pixels();
    host_tap(80, 216);
    cost(2 * label + 206 * 6 + 52 * 36, "Helligkeit: eine Stufe");

    open_page(PAGE_WIFI);
    host_pixels();
    g_host.rssi = -80;
    host_run(400);
    cost(line, "WLAN: Empfang");

    open_page(PAGE_BLUETOOTH);
    host_pixels();
    g_host.bt = BT_CONNECTING;
    host_run(400);
    cost(line + hint, "Bluetooth: Verbindung weg");
    ui_post(on_output, OUT_I2S, 0);
    host_run(400);
    cost(LCD_WIDTH * LCD_HEIGHT, "Bluetooth: ausgeschaltet");
    ui_post(on_output, OUT_BLUETOOTH, 0);
    host_run(400);

    open_page(PAGE_DEVICES);
    for (int i = 0; i < 6; i++)
    {
        snprintf(g_host.found[i].name, sizeof g_host.found[i].name, "Beispiel %d", i + 1);
        g_host.nfound = i + 1;
        host_pixels();
        host_run(400);
        cost(i == 0 ? LCD_WIDTH * LCD_HEIGHT : i < 4 ? tall + header
                                                     : header + arrow,
             "Bluetooth-Suche: ein Gerät mehr");
    }
    host_tap(294, 200);
    cost(4 * tall + 3 * arrow, "Bluetooth-Suche: eine Seite weiter");
    g_host.scanning = false;
    host_run(400);
    cost(52 * 44, "Bluetooth-Suche: beendet");
}

// The bar only changes at its end, whichever way it goes.
static void run_progress(void)
{
    static const int lengths[] = { 10, 245, 3754 };
    static const int percent[] = { 0, 1, 2, 3, 4, 2, 1, 50, 51, 99, 100, 98, 3, 0, 100, 0, 60 };
    const long time = 80 * 20, header = 320 * 36;
    run_card_plays();
    stop_sound();
    host_run(3000);
    for (int i = 0; i < COUNT(lengths); i++)
    {
        g_card.status.length = lengths[i];
        for (int k = 0; k < COUNT(percent); k++)
        {
            g_card.status.seconds = lengths[i] * percent[k] / 100;
            host_run(300);
            host_expect_complete("Fortschritt");
        }
    }
    usual_title();
    host_run(300);
    host_pixels();
    for (int i = 0; i < 5; i++)
    {
        g_card.status.seconds++;
        host_run(300);
        cost((2 + 4) * 8 + time, "SD-Karte: eine Sekunde weiter");
    }
    use_place(5, 14);
    host_run(300);
    cost(header, "SD-Karte: Zählung");
    use_title(T("Sommerabend", "Summer Evening"), T("Beispiel Quartett", "Example Quartet"), T("Regen im August", "Rain in August"), 0, 0);
    host_run(300);
    cost(header + 300 * 64 + 300 * 8 + 2 * time, "SD-Karte: nächster Titel");
}

// Touches the progress bar at a column and expects the moment to which the title then moves, -1 for none.
static void jump(int x, int y, int seconds)
{
    const int before = g_card.seeks, starts = g_card.starts;
    g_card.sought = -1;
    host_tap(x, y);
    EXPECT(g_card.sought == seconds && g_card.seeks == before + (seconds >= 0));
    host_expect_complete("Sprung im Titel");
    host_run(500);
    EXPECT(g_card.starts == starts + (seconds >= 0 && app_playing()));
    host_expect_complete("nach dem Sprung im Titel");
}

static void run_jumps(void)
{
    run_card_plays();
    stop_sound();
    host_run(3000);
    g_card.status.length = 300;
    jump(160, 109, 150);
    jump(10, 109, 0);
    jump(309, 109, 299);
    jump(110, 86, 100);
    jump(210, 131, 200);
    // Outside of the area nothing happens
    jump(160, 82, -1);
    jump(160, 136, -1);
    jump(5, 109, -1);
    jump(314, 109, -1);
    // Several touches in a row are one jump
    const int starts = g_card.starts;
    host_touch_briefly(40, 109);
    host_touch_briefly(200, 109);
    host_touch_briefly(70, 109);
    EXPECT(g_card.starts == starts && g_card.sought == 60);
    host_run(500);
    EXPECT(g_card.starts == starts + 1 && app_playing());
    // The place where the finger arrives counts, one that leaves the area does nothing
    g_card.sought = -1;
    host_press(110, 109);
    host_press(140, 109);
    host_release();
    EXPECT(g_card.sought == 100);
    g_card.sought = -1;
    host_press(110, 109);
    host_press(110, 220);
    host_run(300);
    host_release();
    host_run(500);
    EXPECT(g_card.sought == -1 && app_playing());
    // The length is unknown
    g_card.status.length = 0;
    host_run(300);
    jump(160, 109, -1);
    g_card.status.length = 300;
    // A paused title stays paused
    ui_post(on_play, false, 0);
    host_run(500);
    jump(160, 109, 150);
    EXPECT(!app_playing() && g_card.status.seconds == 150);
    jump(40, 109, 30);
    EXPECT(!app_playing());
    // With a message and with a station the area does not react
    run_card_message(PLAYER_FOLDER_END);
    jump(160, 109, -1);
    run_card_message(PLAYER_SKIPS);
    jump(160, 109, -1);
    ui_post(on_select, 1, 0);
    host_run(1500);
    jump(160, 109, -1);
    EXPECT(!app_card());
}

// Sets the measured level of both channels and returns how many segments with this height change within a second.
static int segments_changed(int level, int height)
{
    const int pixels = 7 * height;
    g_host.level[0] = g_host.level[1] = level;
    host_pixels();
    host_run(1000);
    return (int)(host_pixels() / pixels);
}

static void run_level(void)
{
    ui_post(on_select, 1, 0);
    host_run(3000);
    EXPECT(segments_changed(14, 14) == 2 * 14);
    EXPECT(segments_changed(0, 14) == 2 * 10);
    EXPECT(segments_changed(0, 14) == 2 * 4);
    EXPECT(segments_changed(0, 14) == 0);
    run_card_plays();
    stop_sound();
    host_run(3000);
    EXPECT(segments_changed(1, 10) == 2 * 1);
    EXPECT(segments_changed(7, 10) == 2 * 10);
    EXPECT(segments_changed(14, 10) == 2 * 12);
    EXPECT(segments_changed(0, 10) == 2 * 17);
    EXPECT(segments_changed(0, 10) == 2 * 6);
    EXPECT(segments_changed(0, 10) == 0);
}

const scene_t g_scenes[] = {
    { "hauptansicht", prepare_usual, run_main },
    { "hauptansicht-angehalten", prepare_star, run_stopped },
    { "hauptansicht-verbindet", prepare_usual, run_connecting },
    { "hauptansicht-langer-titel", prepare_long, run_long },
    { "hauptansicht-kurzname", prepare_short_name, run_text },
    { "hauptansicht-kyrillisch", prepare_cyrillic, run_cyrillic },
    { "hauptansicht-kyrillisch-langer-titel", prepare_cyrillic, run_cyrillic_long },
    { "hauptansicht-ohne-titel", prepare_usual, run_no_title },
    { "hauptansicht-fehler", prepare_usual, run_error },
    { "hauptansicht-nicht-spielbar", prepare_usual, run_unplayable },
    { "hauptansicht-kein-wlan", prepare_no_wifi, run_no_wifi },
    { "hauptansicht-wlan-weg", prepare_usual, run_wifi_lost },
    { "hauptansicht-bluetooth-weg", prepare_usual, run_bt_lost },
    { "hauptansicht-bluetooth-ohne", prepare_usual, run_bt_none },
    { "hauptansicht-ohne-uhrzeit", prepare_no_time, run_no_time },
    { "hauptansicht-dac-stumm", prepare_star, run_dac_muted },
    { "hauptansicht-meldungen", prepare_usual, run_messages },
    { "senderliste", prepare_usual, run_list },
    { "senderliste-kyrillisch", prepare_cyrillic, run_list_cyrillic },
    { "senderliste-sterne", prepare_list_stars, run_list },
    { "senderliste-favoriten", prepare_list_stars, run_filter },
    { "senderliste-ende", prepare_list_stars, run_list_end },
    { "senderliste-ohne-favoriten", prepare_usual, run_filter },
    { "senderliste-leer", prepare_empty, run_list_empty },
    { "menü", NULL, run_menu },
    { "ton", NULL, run_output },
    { "bluetooth-verbunden", NULL, run_bluetooth },
    { "bluetooth-weg", NULL, run_bluetooth_lost },
    { "bluetooth-ohne", NULL, run_bluetooth_none },
    { "bluetooth-aus", NULL, run_bluetooth_off },
    { "bluetooth-suche", NULL, run_search },
    { "bluetooth-treffer", NULL, run_devices },
    { "bluetooth-nichts", NULL, run_nothing },
    { "bluetooth-vergessen", NULL, run_forget },
    { "wlan", NULL, run_wifi },
    { "wlan-ohne", prepare_no_wifi, run_wifi_none },
    { "wlan-einrichten", NULL, run_setup },
    { "wlan-verbindet", NULL, run_setup_trying },
    { "wlan-fertig", NULL, run_setup_done },
    { "wlan-fehler", NULL, run_setup_failed },
    { "einstellungen", NULL, run_settings },
    { "sprache", NULL, run_language },
    { "zeitzone", NULL, run_zone },
    { "helligkeit", NULL, run_brightness },
    { "info", NULL, run_info },
    { "kalibrierung", NULL, run_calibration },
    { "kalibrierung-hinweis", NULL, run_calibration_short },
    { "kalibrierung-erster-start", prepare_first, run_first_calibration },
    { "sd-hauptansicht", NULL, run_card_plays },
    { "sd-hauptansicht-zufällig", NULL, run_card_shuffled },
    { "sd-hauptansicht-anfang", NULL, run_card_begins },
    { "sd-hauptansicht-angehalten", NULL, run_card_stopped },
    { "sd-hauptansicht-langer-titel", NULL, run_card_long },
    { "sd-hauptansicht-kyrillisch", NULL, run_card_cyrillic },
    { "sd-hauptansicht-ohne-angaben", NULL, run_card_file_name },
    { "sd-hauptansicht-ohne-wlan", prepare_card_no_wifi, run_card_no_wifi },
    { "sd-hauptansicht-nicht-spielbar", NULL, run_card_unplayable },
    { "sd-hauptansicht-karte-entfernt", NULL, run_card_removed },
    { "sd-hauptansicht-ende", NULL, run_card_end },
    { "sd-hauptansicht-ordner-zu-ende", NULL, run_card_folder_end },
    { "sd-liste", NULL, run_card_top },
    { "sd-liste-titel", NULL, run_card_titles },
    { "sd-liste-ebene-höher", NULL, run_card_parent },
    { "sd-liste-lange-namen", NULL, run_card_long_names },
    { "sd-liste-kyrillisch", NULL, run_card_names_cyrillic },
    { "sd-liste-liest", NULL, run_card_reading },
    { "sd-liste-keine-karte", NULL, run_card_no_card },
    { "sd-liste-nicht-lesbar", NULL, run_card_unreadable },
    { "sd-liste-keine-dateien", NULL, run_card_nothing },
    { "sd-liste-leerer-ordner", NULL, run_card_empty_folder },
    { "sd-menü-karte-spielt", NULL, run_card_menu },
    { "bedienung-radio", prepare_gaps, run_keys_radio },
    { "bedienung-senderliste", prepare_three, run_keys_list },
    { "bedienung-menü", NULL, run_keys_menu },
    { "bedienung-bluetooth", NULL, run_keys_bluetooth },
    { "bedienung-einrichtung", NULL, run_keys_setup },
    { "bedienung-werte", NULL, run_values },
    { "bedienung-pegel", NULL, run_level },
    { "bedienung-teile", prepare_usual, run_parts },
    { "bedienung-sd-fortschritt", NULL, run_progress },
    { "bedienung-sd-springen", NULL, run_jumps },
    { "bedienung-sd", NULL, run_card_keys },
    { "bedienung-sd-ordner", NULL, run_card_folder },
    { "bedienung-sd-meldungen", NULL, run_card_messages },
    { "bedienung-erster-start", prepare_first, run_first },
};
const int g_nscenes = COUNT(g_scenes);
