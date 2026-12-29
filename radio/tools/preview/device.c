// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "app.h"
#include "card.h"
#include "esp_timer.h"
#include "host.h"
#include "httpd.h"
#include "settings.h"
#include "text.h"
#include "ui.h"
#include "wallclock.h"

// A radio that behaves like the real one for the web interface: stations start after a moment, devices and networks appear, credentials are checked. Lines on the standard input change what a browser cannot change.

#define COUNT(a)      ((int)(sizeof(a) / sizeof((a)[0])))
#define T(de, en)     (host_language() == LANG_DE ? (de) : (en))
#define STEP_MS       10   ///< time between two looks at the requests
#define START_MS      1200 ///< a station begins to play
#define FIND_MS       1500 ///< time between two found devices
#define CONNECT_MS    2500 ///< a device or a network answers
#define LINE_MAX_SIZE 128  ///< longest line of the standard input
#define NEVER         INT64_MAX

static const char *const s_names[] = { "Welle Musterstadt", "Klassik Beispiel", "Nachrichten rund um die Uhr", "Jazz am Abend", "Rock Beispiel", "Oldies Beispiel", "Radio <b>Ümlaut</b> & \"Söhne\"", "Kulturwelle", "Tanzmusik bis Mitternacht", "Regional Süd" };

// A full list for the pictures, only the favourites have a short name
static const struct
{
    const char *name[LANG_COUNT];       ///< name of the station
    const char *short_name[LANG_COUNT]; ///< short name of a favourite, otherwise NULL
} s_full[STATIONS_SLOTS] = {
    { { "Welle Musterstadt", "Radio Sampletown" }, { "Welle M.", "Sampletown" } }, { { "Klassik Beispiel", "Classical Example" } }, { { "Nachrichten rund um die Uhr", "News around the Clock" } }, { { "Jazz am Abend", "Jazz at Night" }, { "Jazz", "Jazz" } }, { { "Rock Beispiel", "Rock Example" } }, { { "Oldies Beispiel", "Oldies Example" }, { "Oldies", "Oldies" } }, { { "Kulturwelle", "Culture Wave" } }, { { "Tanzmusik bis Mitternacht", "Dance Music until Midnight" } }, { { "Regional Süd", "Regional South" } }, { { "Radio Hafenstadt", "Harbour Radio" } }, { { "Morgenwelle", "Morning Wave" } }, { { "Seefunk Nord", "Sea Radio North" } }, { { "Chillout Lounge", "Chillout Lounge" }, { "Chillout", "Chillout" } }, { { "Blues Bar", "Blues Bar" } }, { { "Country Express", "Country Express" } }, { { "Funkhaus Mitte", "Studio One" } }, { { "Soul Kitchen", "Soul Kitchen" }, { "Soul", "Soul" } }, { { "Landwelle", "Country Wave" } }, { { "Metal Zone", "Metal Zone" } }, { { "Indie Disco", "Indie Disco" } }, { { "Kinderradio", "Children's Radio" } }, { { "Hörspiel am Kamin", "Fireside Drama" } }, { { "Schlager Paradies", "Ballads for You" } }, { { "Volksmusik Alpen", "Alpine Folk" } }, { { "Radio Bergblick", "Radio Hillside" } }, { { "Filmmusik", "Film Music" } }, { { "Swing Time", "Swing Time" }, { "Swing", "Swing" } }, { { "Latin Nights", "Latin Nights" } }, { { "Reggae Beach", "Reggae Beach" } }, { { "Piano Pur", "Pure Piano" }, { "Piano", "Piano" } }, { { "Elektro Beat", "Electro Beat" } }, { { "Clubsound", "Clubsound" } }, { { "Achtziger Hits", "Eighties Hits" } }, { { "Neunziger Hits", "Nineties Hits" } }, { { "Siebziger Hits", "Seventies Hits" } }, { { "Rockabilly", "Rockabilly" } }, { { "Radio Kiez", "Radio Corner" } }, { { "Stadtradio", "City Radio" } }, { { "Campus FM", "Campus FM" } }, { { "Barock Musik", "Baroque Music" } }, { { "Oper und Ballett", "Opera and Ballet" } }, { { "Akustik Cafe", "Acoustic Cafe" }, { "Akustik", "Acoustic" } }, { { "Lounge am See", "Lakeside Lounge" } }, { { "Ambient Space", "Ambient Space" } }, { { "Deep House", "Deep House" } }, { { "Trance Welle", "Trance Wave" } }, { { "Hip Hop Block", "Hip Hop Block" } }, { { "Funk und Disco", "Funk and Disco" } }, { { "Punkrock", "Punk Rock" } }, { { "Alternative Rock", "Alternative Rock" } }, { { "Classic Rock", "Classic Rock" }, { "Classic Rock", "Classic Rock" } }, { { "Hard Rock", "Hard Rock" } }, { { "Folk Stube", "Folk Room" } }, { { "Celtic Radio", "Celtic Radio" } }, { { "Weltmusik", "World Music" } }, { { "Chanson", "Chanson" } }, { { "Bossa Nova", "Bossa Nova" } }, { { "Big Band", "Big Band" }, { "Big Band", "Big Band" } }, { { "Dixieland", "Dixieland" } }, { { "Weihnachtsradio", "Christmas Radio" } }, { { "Entspannung", "Relaxation" } }, { { "Naturklänge", "Sounds of Nature" } }, { { "Meeresrauschen", "Sound of the Sea" } }, { { "Sportreport", "Sports Report" } }, { { "Wirtschaft heute", "Business Today" } }, { { "Wissen", "Science" } }, { { "Technik Talk", "Tech Talk" } }, { { "Literatur", "Literature" } }, { { "Nachtprogramm", "Night Programme" } }, { { "Ländlerfunk Süd", "Folk Radio South" } }
};

static const char s_long_name[] = "Der Sender mit dem allerlängsten Namen im Donaudampfschiffland";
static const bt_dev_t s_devices[LANG_COUNT][3] = {
    { { { 0xAA, 0xBB, 0xCC, 0, 0, 1 }, "Küche", -48 }, { { 0xAA, 0xBB, 0xCC, 0, 0, 2 }, "Kopfhörer Beispiel", -63 }, { { 0xAA, 0xBB, 0xCC, 0, 0, 3 }, "AA:BB:CC:00:00:03", -80 } },
    { { { 0xAA, 0xBB, 0xCC, 0, 0, 1 }, "Kitchen", -48 }, { { 0xAA, 0xBB, 0xCC, 0, 0, 2 }, "Example Headphones", -63 }, { { 0xAA, 0xBB, 0xCC, 0, 0, 3 }, "AA:BB:CC:00:00:03", -80 } },
};

static int64_t s_play_at = NEVER;    ///< the station begins to play
static int64_t s_find_at = NEVER;    ///< the next device is found
static int64_t s_connect_at = NEVER; ///< the device answers
static int64_t s_join_at = NEVER;    ///< the network answers
static bool s_join_ok;               ///< the credentials are correct
static time_t s_time;                ///< time of day at the start
static int s_error;                  ///< text of the reason why the station does not play, RADIO_NO_ERROR if it plays

static int64_t in(int ms)
{
    return esp_timer_get_time() / 1000 + ms;
}

static bool due(int64_t *at)
{
    if (*at > esp_timer_get_time() / 1000)
        return false;
    *at = NEVER;
    return true;
}

static void on_play(const char *url, bool https)
{
    memset(&g_host.radio, 0, sizeof g_host.radio);
    g_host.level[0] = g_host.level[1] = 0;
    s_play_at = NEVER;
    if (!url)
        return;
    g_host.radio.state = RADIO_STATE_CONNECTING;
    s_error = strstr(url, "kaputt") ? TEXT_ERR_UNREACHABLE : strstr(url, "umleitung") && !https ? TEXT_ERR_DAC_ONLY
                                                                                                : RADIO_NO_ERROR;
    s_play_at = in(START_MS);
}

static void on_scan(bool on)
{
    if (on)
        g_host.nfound = 0;
    s_find_at = on ? in(FIND_MS) : NEVER;
}

static void on_select(void)
{
    s_connect_at = g_host.bt == BT_NO_DEVICE ? NEVER : in(CONNECT_MS);
}

static void on_join(const char *ssid, const char *pass)
{
    s_join_ok = strncmp(pass, "falsch", 6) != 0;
    s_join_at = in(CONNECT_MS);
    // Tells the test what has arrived, both are examples
    printf("wifi %s|%s\n", ssid, pass);
    fflush(stdout);
}

static void tick(void)
{
    if (g_card.plays)
    {
        g_card.plays = false;
        s_error = RADIO_NO_ERROR;
        s_play_at = in(START_MS);
    }
    if (due(&s_play_at))
    {
        g_host.radio = (radio_status_t){ .state = RADIO_STATE_PLAYING, .error = RADIO_NO_ERROR, .bitrate_kbps = 128, .sample_rate = 44100, .channels = 2 };
        if (s_error != RADIO_NO_ERROR)
        {
            g_host.radio.state = RADIO_STATE_ERROR;
            g_host.radio.error = s_error;
        }
        snprintf(g_host.radio.title, sizeof g_host.radio.title, "%s", T("Beispiel Quartett - Titel des laufenden Stücks", "Example Quartet - Title of the present piece"));
        g_host.level[0] = 11;
        g_host.level[1] = 9;
    }
    if (due(&s_find_at))
    {
        g_host.found[g_host.nfound] = s_devices[host_language()][g_host.nfound];
        if (++g_host.nfound < COUNT(s_devices[0]))
            s_find_at = in(FIND_MS);
        else
            g_host.scanning = false;
    }
    if (due(&s_connect_at))
        g_host.bt = BT_STREAMING;
    if (due(&s_join_at))
    {
        g_host.attempt = s_join_ok ? NET_TRY_OK : NET_TRY_FAILED;
        if (s_join_ok)
            g_host.credentials = true;
    }
}

static void on_show(int page, int b)
{
    ui_show((ui_page_id_t)page);
}

static void on_language(int language, int b)
{
    app_set_language((text_lang_t)language);
}

static void on_volume(int step, int b)
{
    app_set_volume(step);
}

static void on_shuffle(int on, int b)
{
    app_set_shuffle(on);
}

static void on_card(int a, int b)
{
    g_card.rows[0] = (player_row_t){ .number = -1, .name = "x" };
    g_card.status = (player_status_t){ .chosen = true };
    snprintf(g_card.status.tags.album, sizeof g_card.status.tags.album, "%s", T("Sommerabend", "Summer Evening"));
    app_pick(0);
}

// Replaces the station list by the first stations of the full one. With long texts, every station has the longest name, every second one is a favourite and every fourth one has the longest short name.
static void on_stations(int count, int longest)
{
    bool ok = stations_replace_begin();
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        station_t s = { 0 };
        if (i < count)
        {
            const char *const short_name = longest ? (i % 4 == 0 ? "Der Kurzname ist lang 1" : NULL) : s_full[i].short_name[host_language()];
            snprintf(s.name, sizeof s.name, "%s", longest ? s_long_name : s_full[i].name[host_language()]);
            snprintf(s.short_name, sizeof s.short_name, "%s", short_name ? short_name : "");
            snprintf(s.url, sizeof s.url, "http://example.com/%d", i + 1);
            s.preset = longest ? i % 2 == 0 : short_name != NULL;
        }
        ok = ok && stations_replace_put(i, &s);
    }
    if (!ok || !app_apply_import())
        exit(1);
}

// Executes a line of the standard input: "page N" opens a page of the display, "language N" and "volume N" operate it, "card" plays a title of the SD card, "shuffle N" switches its random order, "stations N" leaves this many stations in the list, "long N" gives them the longest texts, "heap N" sets the free memory, "time N" makes the time unknown with 0, "display N" makes the display unreadable with 0, "bt N" sets the state of the connection, "title N" sets a title that consists of a character with this code, "shot" writes a picture.
static void command(const char *line)
{
    char name[16] = "";
    int n = 0;
    sscanf(line, "%15s %d", name, &n);
    if (strcmp(name, "page") == 0)
        ui_post(on_show, n, 0);
    else if (strcmp(name, "language") == 0)
        ui_post(on_language, n, 0);
    else if (strcmp(name, "volume") == 0)
        ui_post(on_volume, n, 0);
    else if (strcmp(name, "card") == 0)
        ui_post(on_card, 0, 0);
    else if (strcmp(name, "shuffle") == 0)
        ui_post(on_shuffle, n, 0);
    else if (strcmp(name, "stations") == 0)
        ui_post(on_stations, n, 0);
    else if (strcmp(name, "long") == 0)
        ui_post(on_stations, n, 1);
    else if (strcmp(name, "time") == 0)
        g_host.time = n ? s_time : 0;
    else if (strcmp(name, "display") == 0)
        g_host.unreadable = n == 0;
    else if (strcmp(name, "heap") == 0)
        g_host.free_heap = (uint32_t)n;
    else if (strcmp(name, "bt") == 0)
        g_host.bt = (bt_state_t)n;
    else if (strcmp(name, "title") == 0)
        memset(g_host.radio.title, n, sizeof g_host.radio.title - 1);
    else if (strcmp(name, "shot") == 0)
        host_shot("");
    else if (strcmp(name, "ready") != 0)
        printf("? ");
    puts(name);
    fflush(stdout);
}

static void read_commands(void)
{
    static char line[LINE_MAX_SIZE];
    static size_t len;
    char c;
    ssize_t n;
    while ((n = read(STDIN_FILENO, &c, 1)) == 1)
    {
        if (c != '\n' && len < sizeof line - 1)
        {
            line[len++] = c;
            continue;
        }
        line[len] = 0;
        len = 0;
        command(line);
    }
}

static void prepare(void)
{
    static station_t list[STATIONS_SLOTS];
    static const int favourites[] = { 1, 4, 6, 12 };
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        station_t *s = &list[i];
        if (i >= 24 && i < STATIONS_SLOTS - 1)
            continue; // empty slots
        if (i < COUNT(s_names))
            snprintf(s->name, sizeof s->name, "%s", s_names[i]);
        else
            snprintf(s->name, sizeof s->name, "Beispiel %d", i + 1);
        snprintf(s->url, sizeof s->url, i == 7 ? "https://example.com/%d" : i == 4 ? "http://example.com/kaputt/%d"
                                                                                   : "http://example.com/%d",
                 i + 1);
        for (int k = 0; k < COUNT(favourites); k++)
            s->preset |= favourites[k] == i + 1;
    }
    strcpy(list[3].short_name, "Jazz");
    host_stations(list, STATIONS_SLOTS);
    s_time = g_host.time;
    g_host.on_play = on_play;
    g_host.on_scan = on_scan;
    g_host.on_select = on_select;
    g_host.on_join = on_join;
    fcntl(STDIN_FILENO, F_SETFL, fcntl(STDIN_FILENO, F_GETFL) | O_NONBLOCK);
}

static int64_t clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void run(void)
{
    // The controller sometimes runs longer than requested, the difference is made up for
    const int64_t start = clock_ms() - esp_timer_get_time() / 1000;
    puts("ready");
    fflush(stdout);
    for (;;)
    {
        httpd_host_serve(STEP_MS);
        const int64_t behind = clock_ms() - start - esp_timer_get_time() / 1000;
        if (behind > 0)
            host_run((int)behind);
        tick();
        read_commands();
    }
}

const scene_t g_scenes[] = { { "device", prepare, run } };
const int g_nscenes = COUNT(g_scenes);
