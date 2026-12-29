// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include <string.h>
#include "esp_timer.h"

#include "app.h"
#include "bt_audio.h"
#include "gfx.h"
#include "net.h"
#include "radio.h"
#include "settings.h"
#include "stations.h"
#include "text.h"
#include "view.h"
#include "wallclock.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

#define SHOW_MS 250 ///< time between two checks whether a page has to change

static int64_t s_show_next; ///< time of the next check

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

// ===================================================================
// Main view
// ===================================================================

#define NAME_H        36  ///< height of the yellow header of the main view
#define NAME_W        268 ///< room for the station name
#define STAR_X        280 ///< left edge of the star
#define COUNT_GAP     12  ///< least distance between the name of an album and the place of the title in it
#define LINES_Y       36  ///< top edge of the area for performer and title
#define LINES_END     100 ///< its bottom edge
#define LINE_W        300 ///< width of a line of text
#define METER_X       10  ///< left edge of the level meter
#define SEGMENTS_MAX  23  ///< highest number of segments per row
#define SEGMENT_PITCH 9   ///< distance between two segments
#define SEGMENT_W     7   ///< width of a segment
#define POWER_LOWEST  15  ///< the level meter begins at a mean square of 2^POWER_LOWEST
#define POWER_RANGE   14  ///< and shows this many doublings, which are 3 dB each
#define POWER_PARTS   8   ///< steps of a doubling, a power of two
#define CLOCK_X       150 ///< left edge of clock and date
#define CLOCK_W       160 ///< width of the clock
#define TRACK_Y       105 ///< top edge of the progress bar
#define TRACK_H       8   ///< its height
#define TRACK_TOUCH_H 48  ///< height of its area for the finger
#define TIMES_Y       114 ///< top edge of the line with the times below it
#define TIMES_H       20  ///< height of this line
#define TIMES_BASE    129 ///< baseline of the times
#define TIME_W        80  ///< width of a time
#define TIME_SIZE     12  ///< size of its text including the terminator
#define CARD_METER_Y  138 ///< top edge of the area with level meter and clock for the SD card
#define CARD_METER_H  30  ///< its height
#define CARD_CLOCK_X  240 ///< left edge of this clock
#define STATUS_Y      170 ///< top edge of the line with the volume
#define STATUS_H      16  ///< height of this line
#define BAR_X         32  ///< left edge of the volume bar
#define BAR_W         216 ///< width of the volume bar
#define KEYS_Y        192 ///< top edge of the row of keys
#define KEYS_H        48  ///< height of the row of keys

#define TITLE_SEPARATOR " - " ///< separates performer and title in the text of a station

/**
 * @brief Keys of the main view, the first ones form the row at the bottom from left to right
 */
enum
{
    RADIO_PREV,
    RADIO_PLAY,
    RADIO_NEXT,
    RADIO_SHUFFLE, ///< only for the SD card
    RADIO_QUIETER,
    RADIO_LOUDER,
    RADIO_LIST,
    RADIO_ROW_KEYS,
    RADIO_STAR = RADIO_ROW_KEYS, ///< only for a station
    RADIO_TRACK                  ///< progress bar, only for the SD card
};

/**
 * @brief Areas of the main view that are only drawn when their content has changed
 */
enum
{
    AREA_NAME,
    AREA_STAR,
    AREA_LINES,
    AREA_PLAYED,
    AREA_LENGTH,
    AREA_RATE,
    AREA_CLOCK,
    AREA_DATE,
    AREA_VOLUME,
    AREA_BT,
    AREA_WIFI,
    AREA_PLAY,
    AREA_SHUFFLE,
    AREA_KEYS,
    AREA_COUNT
};

_Static_assert(AREA_COUNT <= UI_AREAS, "every area has its checksum");

/**
 * @brief Measures of the level meter
 */
typedef struct
{
    int16_t top;     ///< top edge of the area that the level meter fills
    int16_t bottom;  ///< bottom edge of this area
    int16_t right;   ///< right edge of this area
    int16_t y;       ///< top edge of the upper row
    int16_t pitch_y; ///< distance between the two rows
    int16_t h;       ///< height of a segment
    int8_t segments; ///< segments per row
    int8_t loud;     ///< the segments from this one on are yellow
    int8_t fall_ms;  ///< the level falls by one segment in this time
} meter_t;

static const meter_t s_station_meter = { .top = LINES_END, .bottom = 148, .right = CLOCK_X, .y = 104, .pitch_y = 20, .h = 14, .segments = 14, .loud = 10, .fall_ms = 90 };
static const meter_t s_card_meter = { .top = CARD_METER_Y, .bottom = CARD_METER_Y + CARD_METER_H, .right = CARD_CLOCK_X, .y = 141, .pitch_y = 13, .h = 10, .segments = SEGMENTS_MAX, .loud = 17, .fall_ms = 55 };

static const meter_t *s_meter = &s_station_meter; ///< measures of the level meter as drawn
static bool s_player;                             ///< the view as drawn is laid out for the SD card
static int8_t s_segments[RADIO_CHANNELS];         ///< lit segments per row
static int64_t s_fall_next;                       ///< time from which the level falls again
static int s_count_w;                             ///< width of the place of the title in the header, is kept while it is unknown
static int s_filled;                              ///< filled width of the progress bar as drawn, -1 before it has been drawn
static int s_fill;                                ///< filled width it should have

static void show_name(void)
{
    char name[STATION_NAME_SIZE], short_name[STATION_SHORT_SIZE];
    app_station_name(name, short_name);
    if (!ui_changed(AREA_NAME, name, short_name, 0))
        return;
    const bool fits = !short_name[0] || gfx_text_width(&font_19b, name) <= NAME_W;
    gfx_fill(0, 0, UI_PAD, NAME_H, COL_BAR);
    gfx_text(UI_PAD, 0, NAME_W, NAME_H, 25, &font_19b, COL_BAR_TEXT, COL_BAR, ALIGN_LEFT, fits ? name : short_name);
    gfx_fill(UI_PAD + NAME_W, 0, STAR_X - UI_PAD - NAME_W, NAME_H, COL_BAR);
}

static void draw_star(int key, bool pressed)
{
    const rect_t r = { STAR_X, 0, LCD_WIDTH - STAR_X, NAME_H };
    const int slot = app_station();
    ui_icon(&r, slot < 0 ? "" : stations_favourite(slot) ? ICON_STAR_FULL
                                                         : ICON_STAR,
            COL_BAR_TEXT, COL_BAR, pressed);
}

static void show_star(void)
{
    static const rect_t touch = { 264, 0, 56, 48 };
    const int slot = app_station();
    if (ui_changed(AREA_STAR, "", "", stations_used(slot) + 2 * stations_favourite(slot)))
        ui_key(RADIO_STAR, stations_used(slot) ? &touch : NULL, draw_star);
}

// Shows album or folder and which title of how many is playing. The name gives way to the count.
static void show_album(const player_status_t *st, app_card_t shown)
{
    char count[32] = "";
    if (shown == APP_CARD_TITLE && st->number > 0)
        snprintf(count, sizeof count, text(TEXT_CARD_PLACE), st->number, st->titles);
    else if (shown == APP_CARD_FOLDER_END && st->titles > 0)
        snprintf(count, sizeof count, text(st->titles == 1 ? TEXT_CARD_TITLE : TEXT_CARD_TITLES), st->titles);
    if (count[0])
        s_count_w = gfx_text_width(&font_15, count) + COUNT_GAP;
    if (!ui_changed(AREA_NAME, st->tags.album, count, s_count_w))
        return;
    const int x = LCD_WIDTH - UI_PAD - s_count_w;
    gfx_fill(0, 0, UI_PAD, NAME_H, COL_BAR);
    gfx_text(UI_PAD, 0, x - UI_PAD, NAME_H, 25, &font_19b, COL_BAR_TEXT, COL_BAR, ALIGN_LEFT, st->tags.album);
    gfx_text(x, 0, s_count_w, NAME_H, 25, &font_15, COL_BAR_TEXT, COL_BAR, ALIGN_RIGHT, count);
    gfx_fill(LCD_WIDTH - UI_PAD, 0, UI_PAD, NAME_H, COL_BAR);
}

static void write_time(char dst[TIME_SIZE], int seconds)
{
    const unsigned s = (unsigned)seconds % 60, m = (unsigned)seconds / 60 % 60, h = (unsigned)seconds / 3600 % 100;
    if (h > 0)
        snprintf(dst, TIME_SIZE, "%u:%02u:%02u", h, m, s);
    else
        snprintf(dst, TIME_SIZE, "%u:%02u", m, s);
}

// Draws only the part of the progress bar that changes. It looks the same while the finger is on it.
static void draw_track(int key, bool pressed)
{
    if (s_filled < 0)
        gfx_bar(UI_PAD, TRACK_Y, LINE_W, TRACK_H, s_fill, COL_BAR, COL_TRACK, COL_BG);
    else
        gfx_bar_change(UI_PAD, TRACK_Y, LINE_W, TRACK_H, s_filled, s_fill, COL_BAR, COL_TRACK, COL_BG);
    s_filled = s_fill;
}

// Shows how far the title has got.
static void show_progress(const player_status_t *st, bool title)
{
    static const rect_t touch = { UI_PAD, TRACK_Y + TRACK_H / 2 - TRACK_TOUCH_H / 2, LINE_W, TRACK_TOUCH_H };
    char played[TIME_SIZE] = "", length[TIME_SIZE] = "";
    int filled = 0;
    if (title)
        write_time(played, st->seconds);
    if (title && st->length > 0)
    {
        write_time(length, st->length);
        filled = (int)(((int64_t)LINE_W * st->seconds + st->length / 2) / st->length);
        // The round ends need a minimum width
        if (st->seconds > 0 && filled < TRACK_H)
            filled = TRACK_H;
    }
    s_fill = filled;
    if (s_filled < 0)
        ui_key(RADIO_TRACK, &touch, draw_track);
    else if (s_filled != s_fill)
        ui_key_redraw(RADIO_TRACK);
    if (ui_changed(AREA_PLAYED, played, "", 0))
        gfx_text(UI_PAD, TIMES_Y, TIME_W, TIMES_H, TIMES_BASE, &font_15, COL_TEXT, COL_BG, ALIGN_LEFT, played);
    if (ui_changed(AREA_LENGTH, length, "", 0))
        gfx_text(UI_PAD + LINE_W - TIME_W, TIMES_Y, TIME_W, TIMES_H, TIMES_BASE, &font_15, COL_TEXT, COL_BG, ALIGN_RIGHT, length);
}

// Draws performer and title, a title that is too long for one line gets two.
static void draw_piece(const char *performer, const char *title, uint16_t color)
{
    if (gfx_text_width(&font_15, title) <= LINE_W)
    {
        gfx_text(UI_PAD, LINES_Y, LINE_W, 30, 61, &font_17b, color, COL_BG, ALIGN_LEFT, performer);
        gfx_text(UI_PAD, LINES_Y + 30, LINE_W, LINES_END - LINES_Y - 30, 83, &font_15, COL_CYAN, COL_BG, ALIGN_LEFT, title);
        return;
    }
    gfx_text(UI_PAD, LINES_Y, LINE_W, 25, 56, &font_17b, color, COL_BG, ALIGN_LEFT, performer);
    gfx_text_wrap(UI_PAD, LINES_Y + 25, LINE_W, 19, 2, &font_15, COL_CYAN, COL_BG, ALIGN_LEFT, title);
    gfx_fill(UI_PAD, LINES_END - 1, LINE_W, 1, COL_BG);
}

// Draws a text that is not divided into performer and title.
static void draw_text(const char *t)
{
    gfx_fill(UI_PAD, LINES_Y, LINE_W, 6, COL_BG);
    gfx_text_wrap(UI_PAD, LINES_Y + 6, LINE_W, 26, 2, &font_17b, COL_TEXT, COL_BG, ALIGN_LEFT, t);
    gfx_fill(UI_PAD, LINES_Y + 58, LINE_W, LINES_END - LINES_Y - 58, COL_BG);
}

// Shows performer and title of the SD card. Without a performer the title gets both lines.
static void show_title(const tags_t *tags)
{
    if (!ui_changed(AREA_LINES, tags->performer, tags->title, APP_PLAYS))
        return;
    if (tags->performer[0])
        draw_piece(tags->performer, tags->title, COL_TEXT);
    else
        draw_text(tags->title);
}

// Shows what the station sends about the current piece: performer and title, or its text as it is.
static void show_piece(radio_status_t *st)
{
    if (!ui_changed(AREA_LINES, st->title, st->name, APP_PLAYS))
        return;
    char *separator = strstr(st->title, TITLE_SEPARATOR);
    if (separator && separator > st->title)
    {
        *separator = 0;
        draw_piece(st->title, separator + strlen(TITLE_SEPARATOR), COL_TEXT);
        return;
    }
    const char *t = st->title[0] ? st->title : st->name[0] ? st->name
                                                           : text(TEXT_PLAYING);
    draw_text(t);
}

static void draw_rate(const char *rate)
{
    if (s_player)
        gfx_text(UI_PAD + TIME_W, TIMES_Y, LINE_W - 2 * TIME_W, TIMES_H, TIMES_BASE - 1, &font_12, COL_GREY, COL_BG, ALIGN_CENTER, rate);
    else
        gfx_text(UI_PAD, 148, CLOCK_X - UI_PAD, 20, 162, &font_12, COL_GREY, COL_BG, ALIGN_LEFT, rate);
}

// Shows what is playing or a message. tags: texts of the title on the SD card, NULL for a station.
static void show_message(const tags_t *tags)
{
    char first[APP_LINE_SIZE], second[APP_LINE_SIZE], rate[24] = "";
    const app_state_t state = app_state(first, second);
    if (state == APP_PLAYS)
    {
        radio_status_t st;
        radio_get_status(&st);
        if (st.bitrate_kbps > 0)
            snprintf(rate, sizeof rate, text(TEXT_RATE), st.bitrate_kbps);
        if (tags)
            show_title(tags);
        else
            show_piece(&st);
    }
    else if (ui_changed(AREA_LINES, first, second, state))
    {
        draw_piece(first, second, state == APP_PROBLEM ? COL_BAR : COL_TEXT);
    }
    if (ui_changed(AREA_RATE, rate, "", 0))
        draw_rate(rate);
}

static void show_clock(void)
{
    struct tm t;
    char clock[8] = "--:--", date[32];
    const bool known = wallclock_now(&t);
    if (known)
    {
        snprintf(clock, sizeof clock, "%02u:%02u", (unsigned)t.tm_hour % 100, (unsigned)t.tm_min % 100);
        snprintf(date, sizeof date, text(TEXT_DATE), text(TEXT_SUNDAY + t.tm_wday), t.tm_mday, text(TEXT_JANUARY + t.tm_mon));
    }
    else
    {
        snprintf(date, sizeof date, "%s", text(net_has_credentials() ? TEXT_TIME_WAITING : TEXT_TIME_NO_WIFI));
    }
    if (s_player)
    {
        if (ui_changed(AREA_CLOCK, clock, "", 0))
            gfx_text(CARD_CLOCK_X, CARD_METER_Y, UI_PAD + LINE_W - CARD_CLOCK_X, CARD_METER_H, 160, &font_19b, known ? COL_TEXT : COL_OFF, COL_BG, ALIGN_RIGHT, clock);
        return;
    }
    if (ui_changed(AREA_CLOCK, clock, "", 0))
        gfx_text(CLOCK_X, LINES_END, CLOCK_W, 48, 141, &font_clock, known ? COL_TEXT : COL_OFF, COL_BG, ALIGN_RIGHT, clock);
    if (ui_changed(AREA_DATE, date, "", 0))
        gfx_text(CLOCK_X, 148, CLOCK_W - 2, 20, 162, &font_12, COL_GREY, COL_BG, ALIGN_RIGHT, date);
}

static void show_volume(void)
{
    const int step = app_volume(app_output());
    char t[8];
    if (!ui_changed(AREA_VOLUME, "", "", step))
        return;
    snprintf(t, sizeof t, "%d", step);
    gfx_icon(9, STATUS_Y, 18, STATUS_H, &font_status, COL_BAR, COL_BG, step > 0 ? ICON_SPEAKER : ICON_MUTE);
    gfx_bar(BAR_X, STATUS_Y + 5, BAR_W, 6, (BAR_W * step + VOLUME_MAX / 2) / VOLUME_MAX, COL_BAR, COL_TRACK, COL_BG);
    gfx_text(256, STATUS_Y, 20, STATUS_H, 182, &font_12, COL_TEXT, COL_BG, ALIGN_LEFT, t);
}

static void show_symbols(void)
{
    const bool bt = app_output() == OUT_BLUETOOTH, linked = bt && app_bt_ready() && bt_audio_state() >= BT_CONNECTED, online = net_state() == NET_CONNECTED;
    if (ui_changed(AREA_BT, "", "", bt + 2 * linked))
        gfx_icon(276, STATUS_Y, 12, STATUS_H, &font_status, linked ? COL_CYAN : COL_OFF, COL_BG, bt ? ICON_BT_SMALL : "");
    if (ui_changed(AREA_WIFI, "", "", online))
        gfx_icon(294, STATUS_Y, 18, STATUS_H, &font_status, online ? COL_CYAN : COL_OFF, COL_BG, ICON_WIFI_SMALL);
}

// Returns the area of a key in the row at the bottom, for a station the one of the random order has no width.
static rect_t row_key(int key)
{
    static const int16_t station[RADIO_ROW_KEYS + 1] = { 0, 53, 106, 159, 159, 212, 265, LCD_WIDTH };
    static const int16_t card[RADIO_ROW_KEYS + 1] = { 0, 46, 92, 138, 184, 229, 274, LCD_WIDTH };
    const int16_t *x = s_player ? card : station;
    return (rect_t){ x[key], KEYS_Y, x[key + 1] - x[key], KEYS_H };
}

static const char *key_icon(int key)
{
    static const char *const icons[RADIO_ROW_KEYS] = { ICON_PREV, ICON_PLAY, ICON_NEXT, ICON_SHUFFLE, ICON_MINUS, ICON_PLUS, ICON_LIST };
    if (key == RADIO_PLAY && app_playing())
        return s_player ? ICON_PAUSE : ICON_STOP;
    return key == RADIO_LIST && s_player ? ICON_FOLDER : icons[key];
}

static void draw_radio_key(int key, bool pressed)
{
    rect_t r = row_key(key);
    uint16_t color = key == RADIO_LIST ? COL_BAR : COL_KEY_TEXT, area = COL_KEY;
    if (r.w == 0)
        return;
    if (key == RADIO_SHUFFLE && settings_shuffle())
    {
        color = COL_BAR_TEXT;
        area = COL_BAR;
    }
    // The last pixel separates the key from the next one
    if (key != RADIO_LIST)
    {
        r.w--;
        gfx_fill(r.x + r.w, r.y, 1, r.h, COL_BG);
    }
    ui_icon(&r, key_icon(key), color, area, pressed);
}

static void show_keys(void)
{
    const bool play = ui_changed(AREA_PLAY, "", "", app_playing()), shuffle = ui_changed(AREA_SHUFFLE, "", "", settings_shuffle());
    if (ui_changed(AREA_KEYS, "", "", 0))
    {
        for (int key = 0; key < RADIO_ROW_KEYS; key++)
        {
            const rect_t touch = row_key(key);
            ui_key(key, &touch, draw_radio_key);
        }
        return;
    }
    if (play)
        ui_key_redraw(RADIO_PLAY);
    if (shuffle)
        ui_key_redraw(RADIO_SHUFFLE);
}

static uint16_t segment_color(int segment, bool lit)
{
    return !lit ? COL_UNLIT : segment < s_meter->loud ? COL_CYAN
                                                      : COL_BAR;
}

static void draw_segment(int row, int segment, bool lit)
{
    gfx_round(METER_X + SEGMENT_PITCH * segment, s_meter->y + s_meter->pitch_y * row, SEGMENT_W, s_meter->h, 1, segment_color(segment, lit), COL_BG);
}

// Returns how many segments a mean square lights up. Between two powers of two, its logarithm is taken as a straight line.
static int segments_of(uint32_t power)
{
    if (power >> POWER_LOWEST == 0)
        return 0;
    int doublings = POWER_LOWEST;
    while (power >> (doublings + 1))
        doublings++;
    const int parts = (int)((uint64_t)power * POWER_PARTS >> doublings) - POWER_PARTS + POWER_PARTS * (doublings - POWER_LOWEST);
    const int n = parts * s_meter->segments / (POWER_PARTS * POWER_RANGE);
    return n > s_meter->segments ? s_meter->segments : n;
}

// Shows the level of the sound that is playing. It rises at once and falls slowly, only segments that change are drawn.
static void show_level(void)
{
    uint32_t power[RADIO_CHANNELS];
    const bool fall = now_ms() >= s_fall_next;
    radio_level_take(power);
    if (fall)
        s_fall_next = now_ms() + s_meter->fall_ms;
    for (int row = 0; row < RADIO_CHANNELS; row++)
    {
        const int level = segments_of(power[row]);
        while (s_segments[row] < level)
            draw_segment(row, s_segments[row]++, true);
        if (fall && s_segments[row] > level)
            draw_segment(row, --s_segments[row], false);
    }
}

// Draws the whole level meter including the background around its rows.
static void draw_level(void)
{
    const meter_t *m = s_meter;
    const int end = METER_X + SEGMENT_PITCH * m->segments;
    int filled = m->top;
    for (int row = 0; row < RADIO_CHANNELS; row++)
    {
        uint16_t colors[SEGMENTS_MAX];
        const int y = m->y + m->pitch_y * row;
        for (int i = 0; i < m->segments; i++)
            colors[i] = segment_color(i, i < s_segments[row]);
        gfx_fill(METER_X, filled, m->right - METER_X, y - filled, COL_BG);
        gfx_round_row(METER_X, y, SEGMENT_W, m->h, 1, SEGMENT_PITCH, m->segments, colors, COL_BG);
        gfx_fill(end, y, m->right - end, m->h, COL_BG);
        filled = y + m->h;
    }
    gfx_fill(METER_X, filled, m->right - METER_X, m->bottom - filled, COL_BG);
}

static void clear_level(void)
{
    memset(s_segments, 0, sizeof s_segments);
    // Discards the peak measured so far, it may belong to sound that has already ended
    uint32_t old[RADIO_CHANNELS];
    radio_level_take(old);
}

static void show_card(void)
{
    player_status_t st;
    const app_card_t shown = app_card_status(&st);
    show_album(&st, shown);
    show_progress(&st, shown == APP_CARD_TITLE);
    show_message(&st.tags);
}

static void show_station(void)
{
    show_name();
    show_star();
    show_message(NULL);
}

static void show_source(void)
{
    if (s_player)
        show_card();
    else
        show_station();
}

static void show_rest(void)
{
    show_clock();
    show_volume();
    show_symbols();
    show_keys();
}

static void radio_draw(void)
{
    // Areas that no text and no icon fills
    static const rect_t gaps[] = {
        { 0, LINES_Y, UI_PAD, STATUS_Y - LINES_Y - 2 },
        { UI_PAD + LINE_W, LINES_Y, LCD_WIDTH - UI_PAD - LINE_W, STATUS_Y - LINES_Y - 2 },
        { 0, 168, LCD_WIDTH, STATUS_Y - 168 },
        { 0, STATUS_Y, 9, STATUS_H },
        { 27, STATUS_Y, BAR_X - 27, STATUS_H },
        { BAR_X, STATUS_Y, BAR_W, 5 },
        { BAR_X, STATUS_Y + 11, BAR_W, STATUS_H - 11 },
        { BAR_X + BAR_W, STATUS_Y, 256 - BAR_X - BAR_W, STATUS_H },
        { 288, STATUS_Y, 6, STATUS_H },
        { 312, STATUS_Y, LCD_WIDTH - 312, STATUS_H },
        { 0, STATUS_Y + STATUS_H, LCD_WIDTH, KEYS_Y - STATUS_Y - STATUS_H },
    };
    static const rect_t station_gaps[] = {
        { CLOCK_X + CLOCK_W - 2, 148, 2, 20 },
    };
    static const rect_t card_gaps[] = {
        { UI_PAD, LINES_END, LINE_W, TRACK_Y - LINES_END },
        { UI_PAD, TRACK_Y + TRACK_H, LINE_W, TIMES_Y - TRACK_Y - TRACK_H },
        { UI_PAD, TIMES_Y + TIMES_H, LINE_W, CARD_METER_Y - TIMES_Y - TIMES_H },
    };
    ui_clear();
    s_filled = -1;
    if (s_player != app_card())
    {
        s_player = !s_player;
        s_meter = s_player ? &s_card_meter : &s_station_meter;
        clear_level();
    }
    show_source();
    ui_gaps(gaps, COUNT(gaps));
    if (s_player)
        ui_gaps(card_gaps, COUNT(card_gaps));
    else
        ui_gaps(station_gaps, COUNT(station_gaps));
    draw_level();
    show_rest();
}

// Shows what has changed. Stations and the SD card have different layouts, a change between them needs a new picture.
static void radio_update(void)
{
    if (s_player != app_card())
    {
        radio_draw();
        return;
    }
    show_source();
    show_rest();
}

static void radio_enter(void)
{
    s_count_w = 0;
    clear_level();
}

static void radio_tap(int key)
{
    switch (key)
    {
    case RADIO_PREV: app_step(-1); break;
    case RADIO_PLAY: app_play(!app_playing()); break;
    case RADIO_NEXT: app_step(1); break;
    case RADIO_SHUFFLE:
        // The source may have changed while the key was pressed
        if (app_card())
            app_set_shuffle(!settings_shuffle());
        break;
    case RADIO_QUIETER: app_step_volume(-1); break;
    case RADIO_LOUDER: app_step_volume(1); break;
    case RADIO_LIST: ui_show(app_card() ? PAGE_CARD : PAGE_STATIONS); return;
    case RADIO_STAR: app_toggle_favourite(); break;
    case RADIO_TRACK: app_seek(ui_touch_x() - UI_PAD, LINE_W); break;
    default: break;
    }
    radio_update();
}

static void radio_tick(void)
{
    const bool other = s_player != app_card();
    if (!other)
        show_level();
    if (!other && now_ms() < s_show_next)
        return;
    s_show_next = now_ms() + SHOW_MS;
    radio_update();
}

const ui_page_t g_view_radio = { .name = "radio", .enter = radio_enter, .draw = radio_draw, .tap = radio_tap, .tick = radio_tick };

// ===================================================================
// Station list
// ===================================================================

#define LIST_TOP       40                       ///< height of the header, the rows begin below
#define ROW_H          40                       ///< height of a row
#define ROWS           5                        ///< rows on the display
#define FILTER_X       160                      ///< left edge of the star that shows only the favourites
#define FILTER_W       44                       ///< its width
#define SLIDERS_X      208                      ///< left edge of the key that leads to the menu
#define SLIDERS_W      52                       ///< its width
#define LIST_TOUCH_H   44                       ///< height of the keys in the header for the finger, they reach into the first row
#define NUMBER_X       10                       ///< left edge of the number
#define NAME_X         38                       ///< left edge of the name
#define ROW_STAR_X     248                      ///< left edge of the small star
#define ROW_STAR_W     14                       ///< its width
#define TITLE_BASELINE 26                       ///< baseline of the texts in the header
#define TITLE_NOTE     13                       ///< distance between the title and the position in the list
#define MESSAGE_Y      56                       ///< top edge of the title of a message in place of the rows
#define MESSAGE_H      26                       ///< height of this title
#define MESSAGE_TEXT_Y 86                       ///< top edge of the text below it
#define MESSAGE_W      (UI_SIDE_X - 8 - UI_PAD) ///< width of the text
#define MESSAGE_LINE_H 20                       ///< height of a line of the text
#define MESSAGE_LINES  4                        ///< number of its lines
#define MESSAGE_END    (MESSAGE_TEXT_Y + MESSAGE_LINES * MESSAGE_LINE_H)

/**
 * @brief Keys of the station list, the rows come first. Each of them is also an area that is only drawn when its content has changed
 */
enum
{
    LIST_FILTER = ROWS,
    LIST_SLIDERS,
    LIST_TITLE,  ///< not a key: title and position
    LIST_MESSAGE ///< not a key: message in place of the rows
};

_Static_assert(LIST_MESSAGE < UI_AREAS, "every area has its checksum");

static bool s_only_favourites; ///< the list shows only the favourites
static int s_top;              ///< position of the first row in the list
static int s_chosen;           ///< slot of the selected station as shown
static unsigned s_generation;  ///< state of the station list as shown
static bool s_listed;          ///< the page as shown has rows, otherwise a message

static void draw_list_icon(int x, int w, const char *icon, uint16_t color, bool pressed)
{
    const rect_t r = { (int16_t)x, 0, (int16_t)w, LIST_TOP };
    ui_icon(&r, icon, color, COL_KEY, pressed);
}

static void draw_list_key(int key, bool pressed)
{
    if (key == LIST_FILTER)
        draw_list_icon(FILTER_X, FILTER_W, s_only_favourites ? ICON_STAR_FULL : ICON_STAR, s_only_favourites ? COL_BAR : COL_KEY_TEXT, pressed);
    else if (key == LIST_SLIDERS)
        draw_list_icon(SLIDERS_X, SLIDERS_W, ICON_SLIDERS, COL_KEY_TEXT, pressed);
    else
        draw_list_icon(UI_SIDE_X, UI_SIDE_W, ICON_CLOSE, COL_KEY_TEXT, pressed);
}

static void list_header(void)
{
    static const rect_t filter = { FILTER_X - 2, 0, FILTER_W + 4, LIST_TOUCH_H };
    static const rect_t sliders = { SLIDERS_X - 2, 0, SLIDERS_W + 4, LIST_TOUCH_H };
    static const rect_t close = { UI_SIDE_X - 4, 0, UI_SIDE_W + 4, LIST_TOUCH_H };
    const char *title = text(s_only_favourites ? TEXT_FAVOURITES : TEXT_STATIONS);
    const int n = stations_count(s_only_favourites), i = stations_index(s_chosen, s_only_favourites);
    const int x = UI_PAD + gfx_text_width(&font_17b, title) + TITLE_NOTE;
    char position[24] = "";
    if (i >= 0)
        snprintf(position, sizeof position, text(TEXT_POSITION), i + 1, n);
    else if (n > 0)
        snprintf(position, sizeof position, "%d", n);
    if (ui_changed(LIST_TITLE, title, position, 0))
    {
        gfx_fill(0, 0, UI_PAD, LIST_TOP, COL_KEY);
        gfx_text(UI_PAD, 0, x - UI_PAD, LIST_TOP, TITLE_BASELINE, &font_17b, COL_BAR, COL_KEY, ALIGN_LEFT, title);
        gfx_text(x, 0, FILTER_X - x, LIST_TOP, TITLE_BASELINE, &font_12, COL_GREY, COL_KEY, ALIGN_LEFT, position);
    }
    if (ui_changed(LIST_FILTER, "", "", s_only_favourites))
        ui_key(LIST_FILTER, &filter, draw_list_key);
    if (!ui_changed(LIST_SLIDERS, "", "", 0))
        return;
    gfx_fill(FILTER_X + FILTER_W, 0, SLIDERS_X - FILTER_X - FILTER_W, LIST_TOP, COL_KEY);
    ui_key(LIST_SLIDERS, &sliders, draw_list_key);
    gfx_fill(SLIDERS_X + SLIDERS_W, 0, UI_SIDE_X - SLIDERS_X - SLIDERS_W, LIST_TOP, COL_KEY);
    ui_key(KEY_CLOSE, &close, draw_list_key);
}

static void draw_row(int row, bool pressed)
{
    const int slot = stations_at(s_top + row, s_only_favourites), y = LIST_TOP + ROW_H * row, h = ROW_H - 1;
    const bool chosen = slot >= 0 && slot == s_chosen, star = stations_favourite(slot);
    const uint16_t area = pressed ? COL_TEXT : chosen ? COL_BAR
                                                      : COL_BG;
    char name[STATION_NAME_SIZE], number[12];
    if (slot < 0)
    {
        gfx_fill(0, y, UI_SIDE_X, ROW_H, COL_BG);
        return;
    }
    stations_name(slot, name, NULL);
    snprintf(number, sizeof number, "%d", slot + 1);
    const int end = star ? ROW_STAR_X - 4 : UI_SIDE_X - 6;
    gfx_fill(0, y, NUMBER_X, h, area);
    gfx_text(NUMBER_X, y, NAME_X - NUMBER_X, h, y + 24, &font_12, pressed ? COL_BG : chosen ? COL_BAR_TEXT
                                                                                            : COL_GREY,
             area, ALIGN_LEFT, number);
    gfx_text(NAME_X, y, end - NAME_X, h, y + 26, chosen ? &font_16b : &font_16, pressed ? COL_BG : chosen ? COL_BAR_TEXT
                                                                                                          : COL_KEY_TEXT,
             area, ALIGN_LEFT, name);
    if (star)
    {
        gfx_icon(ROW_STAR_X, y, ROW_STAR_W, h, &font_status, pressed ? COL_BG : chosen ? COL_BAR_TEXT
                                                                                       : COL_BAR,
                 area, ICON_STAR_SMALL);
        gfx_fill(end, y, ROW_STAR_X - end, h, area);
    }
    const int filled = star ? ROW_STAR_X + ROW_STAR_W : end;
    gfx_fill(filled, y, UI_SIDE_X - filled, h, area);
    gfx_fill(0, y + h, UI_SIDE_X, 1, chosen || row == ROWS - 1 ? COL_BG : COL_LINE);
}

static bool row_changed(int row)
{
    const int slot = stations_at(s_top + row, s_only_favourites);
    char name[STATION_NAME_SIZE] = "";
    if (slot >= 0)
        stations_name(slot, name, NULL);
    return ui_changed(row, name, "", 4 * slot + 2 * (slot == s_chosen) + stations_favourite(slot));
}

void view_message(const char *first, uint16_t color, const char *second)
{
    static const rect_t gaps[] = {
        { 0, LIST_TOP, UI_SIDE_X, MESSAGE_Y - LIST_TOP },
        { 0, MESSAGE_Y, UI_PAD, MESSAGE_END - MESSAGE_Y },
        { UI_PAD, MESSAGE_Y + MESSAGE_H, UI_SIDE_X - UI_PAD, MESSAGE_TEXT_Y - MESSAGE_Y - MESSAGE_H },
        { UI_PAD + MESSAGE_W, MESSAGE_TEXT_Y, UI_SIDE_X - UI_PAD - MESSAGE_W, MESSAGE_END - MESSAGE_TEXT_Y },
        { 0, MESSAGE_END, UI_SIDE_X, LCD_HEIGHT - MESSAGE_END },
    };
    ui_gaps(gaps, COUNT(gaps));
    gfx_text(UI_PAD, MESSAGE_Y, UI_SIDE_X - UI_PAD, MESSAGE_H, 77, &font_17b, color, COL_BG, ALIGN_LEFT, first);
    gfx_text_wrap(UI_PAD, MESSAGE_TEXT_Y, MESSAGE_W, MESSAGE_LINE_H, MESSAGE_LINES, &font_15, COL_CYAN, COL_BG, ALIGN_LEFT, second);
}

static void list_rows(void)
{
    const int n = stations_count(s_only_favourites);
    if (s_top > n - ROWS)
        s_top = n - ROWS;
    if (s_top < 0)
        s_top = 0;
    for (int row = 0; s_listed && row < ROWS; row++)
    {
        const rect_t touch = { 0, (int16_t)(LIST_TOP + ROW_H * row), UI_SIDE_X, ROW_H };
        if (row_changed(row))
            ui_key(row, s_top + row < n ? &touch : NULL, draw_row);
    }
    if (!s_listed && ui_changed(LIST_MESSAGE, "", "", s_only_favourites))
        view_message(text(s_only_favourites ? TEXT_NO_FAVOURITES : TEXT_NO_STATIONS), COL_TEXT, text(s_only_favourites ? TEXT_NO_FAVOURITES_HINT : TEXT_NO_STATIONS_HINT));
    ui_arrows(LIST_TOP, s_top > 0, s_top + ROWS < n);
}

// Moves the list so that the selected station is in the middle.
static void list_centre(void)
{
    const int i = stations_index(s_chosen, s_only_favourites);
    s_top = i < 0 ? 0 : i - ROWS / 2;
}

static void list_enter(void)
{
    s_chosen = app_station();
    list_centre();
}

// Draws what has changed. Rows and message have different keys, a change between them needs a new picture.
static void list_show(void)
{
    const bool listed = stations_count(s_only_favourites) > 0;
    if (listed != s_listed)
        ui_clear();
    s_listed = listed;
    s_chosen = app_station();
    s_generation = stations_generation();
    list_header();
    list_rows();
}

static void list_draw(void)
{
    ui_clear();
    list_show();
}

static void list_tap(int key)
{
    switch (key)
    {
    case KEY_UP:
        s_top -= ROWS;
        list_rows();
        break;
    case KEY_DOWN:
        s_top += ROWS;
        list_rows();
        break;
    case LIST_FILTER:
        s_only_favourites = !s_only_favourites;
        list_centre();
        list_show();
        break;
    case LIST_SLIDERS: ui_show(PAGE_MENU); break;
    default:
        // The list has changed while the finger was on the row, which may contain another station or none by now
        if (s_generation != stations_generation())
        {
            list_show();
            break;
        }
        app_select_station(stations_at(s_top + key, s_only_favourites));
        ui_show(PAGE_RADIO);
        break;
    }
}

static void list_tick(void)
{
    if (now_ms() < s_show_next || ui_pressing())
        return;
    s_show_next = now_ms() + SHOW_MS;
    if (s_chosen != app_station() || s_generation != stations_generation())
        list_show();
}

const ui_page_t g_view_stations = { .name = "senderliste", .parent = PAGE_RADIO, .enter = list_enter, .draw = list_draw, .tap = list_tap, .tick = list_tick };
