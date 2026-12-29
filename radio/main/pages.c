// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include <string.h>
#include "esp_timer.h"

#include "app.h"
#include "board.h"
#include "bt_audio.h"
#include "gfx.h"
#include "net.h"
#include "pages.h"
#include "sdcard.h"
#include "settings.h"
#include "text.h"
#include "touch.h"
#include "view.h"
#include "wallclock.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

#define SHOW_MS    250 ///< time between two updates of a page
#define VALUE_SIZE 80  ///< size of a text that is put together while drawing

static int64_t s_show_next; ///< time of the next update of the current page

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

// Returns true every SHOW_MS, but not while a key is being pressed.
static bool update_due(void)
{
    if (now_ms() < s_show_next || ui_pressing())
        return false;
    s_show_next = now_ms() + SHOW_MS;
    return true;
}

static void put(char *dst, text_key_t key)
{
    snprintf(dst, VALUE_SIZE, "%s", text(key));
}

// ===================================================================
// Tiles of menu and settings
// ===================================================================

#define TILES_Y    (UI_HEADER_H + 1) ///< top edge of the first row
#define TILE_X     160               ///< left edge of the second column
#define TILE_TEXT  48                ///< distance between the left edge of a tile and its texts
#define TILE_ICON  6                 ///< distance between the left edge of a tile and its icon
#define TILE_ICONS 36                ///< width of the area for the icon

/**
 * @brief A key with icon, name and present value
 */
typedef struct
{
    const char *icon;         ///< icon
    text_key_t name;          ///< name
    void (*value)(char *dst); ///< writes the present value, `dst` has VALUE_SIZE bytes
    ui_page_id_t page;        ///< page behind the key
} tile_t;

static const tile_t *s_tiles; ///< tiles of the current page
static int s_ntiles;          ///< number of these tiles

// Two columns, an odd last tile takes the full width.
static rect_t tile_rect(int i)
{
    const int rows = (s_ntiles + 1) / 2, row = i / 2, all = LCD_HEIGHT - TILES_Y + 1;
    const int y = TILES_Y + all * row / rows, h = TILES_Y + all * (row + 1) / rows - 1 - y;
    if (i == s_ntiles - 1 && s_ntiles % 2)
        return (rect_t){ 0, (int16_t)y, LCD_WIDTH, (int16_t)h };
    return (rect_t){ (int16_t)(i % 2 * TILE_X), (int16_t)y, (int16_t)(TILE_X - 1 + i % 2), (int16_t)h };
}

static void draw_tile(int key, bool pressed)
{
    const tile_t *t = &s_tiles[key];
    const rect_t r = tile_rect(key), icon = { (int16_t)(r.x + TILE_ICON), r.y, TILE_ICONS, r.h };
    const uint16_t area = pressed ? COL_TEXT : COL_KEY;
    const int x = r.x + TILE_TEXT, w = r.w - TILE_TEXT - 4, middle = r.y + r.h / 2;
    char value[VALUE_SIZE];
    t->value(value);
    gfx_fill(r.x, r.y, TILE_ICON, r.h, area);
    ui_icon(&icon, t->icon, COL_BAR, COL_KEY, pressed);
    gfx_fill(icon.x + icon.w, r.y, x - icon.x - icon.w, r.h, area);
    gfx_text(x, r.y, w, middle + 4 - r.y, middle - 1, &font_16, pressed ? COL_BG : COL_KEY_TEXT, area, ALIGN_LEFT, text(t->name));
    gfx_text(x, middle + 4, w, r.y + r.h - middle - 4, middle + 16, &font_12, pressed ? COL_BG : COL_CYAN, area, ALIGN_LEFT, value);
    gfx_fill(x + w, r.y, r.w - TILE_TEXT - w, r.h, area);
}

static bool tile_changed(int i)
{
    char value[VALUE_SIZE];
    s_tiles[i].value(value);
    return ui_changed(i, value, "", 0);
}

static void draw_tiles(text_key_t title, const tile_t *tiles, int count)
{
    ui_header(text(title), "", UI_SIDE_X);
    s_tiles = tiles;
    s_ntiles = count;
    for (int i = 0; i < count; i++)
    {
        const rect_t r = tile_rect(i);
        // One pixel separates a row from what is above it, and the tiles of a row from each other
        if (i % 2 == 0)
            gfx_fill(0, r.y - 1, LCD_WIDTH, 1, COL_BG);
        else
            gfx_fill(r.x - 1, r.y, 1, r.h, COL_BG);
        tile_changed(i);
        ui_key(i, &r, draw_tile);
    }
}

static void tiles_tick(void)
{
    if (!update_due())
        return;
    for (int i = 0; i < s_ntiles; i++)
    {
        if (tile_changed(i))
        {
            ui_key_redraw(i);
        }
    }
}

static void tiles_tap(int key)
{
    ui_show(s_tiles[key].page);
}

// ===================================================================
// Pages with a message and keys at the bottom
// ===================================================================

#define KEYS_Y      192 ///< top edge of the keys
#define KEYS_H      48  ///< height of the keys
#define KEYS_MAX    2   ///< highest number of keys
#define HINT_GAP_Y  100 ///< bottom edge of the two lines of the message
#define HINT_Y      111 ///< top edge of the explanation
#define HINT_LINE_H 17  ///< height of its lines
#define HINT_LINES  3   ///< number of its lines
#define HINT_END    (HINT_Y + HINT_LINES * HINT_LINE_H)
#define TEXT_W      (LCD_WIDTH - 2 * UI_PAD)

/**
 * @brief A key with a text at the bottom
 */
typedef struct
{
    text_key_t label; ///< label
    bool on;          ///< the key can be selected
} label_key_t;

/**
 * @brief Areas of these pages that are only drawn when their content has changed
 */
enum
{
    AREA_FIRST,
    AREA_SECOND,
    AREA_HINT,
    AREA_ADDRESS,
    AREA_LABELS ///< the first key, the others follow
};

static label_key_t s_labels[KEYS_MAX]; ///< keys of the current page
static int s_nlabels;                  ///< number of these keys

static rect_t label_rect(int i)
{
    const int w = LCD_WIDTH / s_nlabels, x = i * w;
    return (rect_t){ (int16_t)x, KEYS_Y, (int16_t)(i < s_nlabels - 1 ? w - 1 : LCD_WIDTH - x), KEYS_H };
}

static void draw_label(int key, bool pressed)
{
    const rect_t r = label_rect(key);
    const uint16_t color = pressed ? COL_BG : s_labels[key].on ? COL_KEY_TEXT
                                                               : COL_OFF;
    gfx_text(r.x, r.y, r.w, r.h, KEYS_Y + 30, &font_16, color, pressed ? COL_TEXT : COL_KEY, ALIGN_CENTER, text(s_labels[key].label));
}

// Shows the keys. Their number may only change with a new picture.
static void show_labels(const label_key_t *labels, int count)
{
    s_nlabels = count;
    memcpy(s_labels, labels, (size_t)count * sizeof *labels);
    for (int i = 0; i < count; i++)
    {
        const rect_t r = label_rect(i);
        if (ui_changed(AREA_LABELS + i, text(labels[i].label), "", labels[i].on))
            ui_key(i, labels[i].on ? &r : NULL, draw_label);
    }
}

// Shows two lines at the place of performer and title, and an explanation below them.
static void show_message(const char *first, const char *second, text_key_t hint)
{
    if (ui_changed(AREA_FIRST, first, "", 0))
        gfx_text(UI_PAD, UI_HEADER_H, TEXT_W, 30, UI_HEADER_H + 25, &font_17b, COL_TEXT, COL_BG, ALIGN_LEFT, first);
    if (ui_changed(AREA_SECOND, second, "", 0))
        gfx_text(UI_PAD, UI_HEADER_H + 30, TEXT_W, HINT_GAP_Y - UI_HEADER_H - 30, UI_HEADER_H + 47, &font_15, COL_CYAN, COL_BG, ALIGN_LEFT, second);
    if (ui_changed(AREA_HINT, text(hint), "", 0))
        gfx_text_wrap(UI_PAD, HINT_Y, TEXT_W, HINT_LINE_H, HINT_LINES, &font_12, COL_GREY, COL_BG, ALIGN_LEFT, text(hint));
}

// Fills everything around the message and between the keys. end: bottom edge of the last text.
static void message_gaps(int end, int keys)
{
    const rect_t gaps[] = {
        { 0, UI_HEADER_H, UI_PAD, KEYS_Y - UI_HEADER_H },
        { UI_PAD + TEXT_W, UI_HEADER_H, LCD_WIDTH - UI_PAD - TEXT_W, KEYS_Y - UI_HEADER_H },
        { UI_PAD, HINT_GAP_Y, TEXT_W, HINT_Y - HINT_GAP_Y },
        { UI_PAD, (int16_t)end, TEXT_W, (int16_t)(KEYS_Y - end) },
    };
    ui_gaps(gaps, COUNT(gaps));
    for (int i = 1; i < keys; i++)
        gfx_fill(LCD_WIDTH / keys * i - 1, KEYS_Y, 1, KEYS_H, COL_BG);
}

// ===================================================================
// Rows
// ===================================================================

#define ROWS_Y      48 ///< top edge of the first row, the gap keeps a selected one apart from the header
#define ROW_H       48 ///< height of a row
#define ROWS        4  ///< rows on the display
#define ROW_X       14 ///< left edge of the texts
#define OUTPUT_H    60 ///< height of a row on the page for the output
#define OUTPUT_X    48 ///< left edge of its texts
#define OUTPUT_ICON 42 ///< right edge of its icon

/**
 * @brief Content of a row
 */
typedef struct
{
    const char *icon; ///< icon on the left, NULL for none
    const char *name; ///< name
    const char *note; ///< line below the name, NULL for none
    bool chosen;      ///< highlighted
} row_t;

static void draw_row(const rect_t *r, const row_t *row, bool pressed)
{
    const uint16_t area = pressed ? COL_TEXT : row->chosen ? COL_BAR
                                                           : COL_BG;
    const uint16_t main = pressed ? COL_BG : row->chosen ? COL_BAR_TEXT
                                                         : COL_KEY_TEXT;
    const uint16_t note = pressed ? COL_BG : row->chosen ? COL_BAR_TEXT
                                                         : COL_GREY;
    const font_t *f = row->chosen ? &font_16b : &font_16;
    const int x = row->icon ? OUTPUT_X : ROW_X, w = r->w - x - 6, h = r->h - 1, middle = r->y + r->h / 2;
    if (row->icon)
    {
        const rect_t icon = { 6, r->y, OUTPUT_ICON - 6, (int16_t)h };
        gfx_fill(0, r->y, 6, h, area);
        ui_icon(&icon, row->icon, row->chosen ? COL_BAR_TEXT : COL_BAR, row->chosen ? COL_BAR : COL_BG, pressed);
        gfx_fill(OUTPUT_ICON, r->y, x - OUTPUT_ICON, h, area);
    }
    else
    {
        gfx_fill(0, r->y, x, h, area);
    }
    if (row->note)
    {
        gfx_text(x, r->y, w, middle + 3 - r->y, middle - 2, f, main, area, ALIGN_LEFT, row->name);
        gfx_text(x, middle + 3, w, r->y + h - middle - 3, middle + 15, &font_12, note, area, ALIGN_LEFT, row->note);
    }
    else
    {
        gfx_text(x, r->y, w, h, middle + 6, f, main, area, ALIGN_LEFT, row->name);
    }
    gfx_fill(x + w, r->y, r->w - x - w, h, area);
    gfx_fill(0, r->y + h, r->w, 1, row->chosen || r->y + r->h >= LCD_HEIGHT ? COL_BG : COL_LINE);
}

static rect_t row_rect(int i, int w)
{
    return (rect_t){ 0, (int16_t)(ROWS_Y + ROW_H * i), (int16_t)w, ROW_H };
}

// Fills the gap between the header and the first row.
static void row_gap(int w)
{
    gfx_fill(0, UI_HEADER_H, w, ROWS_Y - UI_HEADER_H, COL_BG);
}

// Limits the first row of a list with n entries.
static int limit_top(int top, int n)
{
    if (top > n - ROWS)
        top = n - ROWS;
    return top < 0 ? 0 : top;
}

// ===================================================================
// Menu
// ===================================================================

static void value_output(char *dst)
{
    put(dst, app_output() == OUT_I2S ? TEXT_DAC : TEXT_BLUETOOTH);
}

static bool has_device(void)
{
    return app_bt_ready() && bt_audio_state() != BT_NO_DEVICE;
}

static void value_bluetooth(char *dst)
{
    if (has_device())
    {
        snprintf(dst, VALUE_SIZE, "%s", bt_audio_peer_name());
    }
    else
    {
        put(dst, app_output() == OUT_I2S ? TEXT_BT_OFF : app_bt_ready() ? TEXT_BT_NO_DEVICE
                                                                        : TEXT_BT_STARTING);
    }
}

static void value_wifi(char *dst)
{
    put(dst, net_state() == NET_CONNECTED ? TEXT_WIFI_CONNECTED : TEXT_WIFI_OFF);
}

static void value_settings(char *dst)
{
    put(dst, TEXT_SETTINGS_NOTE);
}

static void value_info(char *dst)
{
    snprintf(dst, VALUE_SIZE, text(TEXT_INFO_NOTE), APP_VERSION);
}

static void value_to_card(char *dst)
{
    put(dst, TEXT_CARD_NOTE);
}

static void value_to_radio(char *dst)
{
    put(dst, TEXT_RADIO_NOTE);
}

static void menu_draw(void)
{
#define TILES_FRONT                                                   \
    { ICON_OUTPUT, TEXT_OUTPUT, value_output, PAGE_OUTPUT },          \
        { ICON_BT, TEXT_BLUETOOTH, value_bluetooth, PAGE_BLUETOOTH }, \
        { ICON_WIFI, TEXT_WIFI, value_wifi, PAGE_WIFI },              \
    {                                                                 \
        ICON_SETTINGS, TEXT_SETTINGS, value_settings, PAGE_SETTINGS   \
    }
#define TILE_INFO { ICON_INFO, TEXT_INFO, value_info, PAGE_INFO }
    // The last tile but one leads to the source that is not selected
    static const tile_t radio[] = { TILES_FRONT, { ICON_CARD, TEXT_CARD, value_to_card, PAGE_CARD }, TILE_INFO };
    static const tile_t card[] = { TILES_FRONT, { ICON_RADIO, TEXT_RADIO, value_to_radio, PAGE_STATIONS }, TILE_INFO };
    draw_tiles(TEXT_MENU, app_card() ? card : radio, COUNT(radio));
}

// ===================================================================
// Sound
// ===================================================================

#define OUTPUT_END    (ROWS_Y + 2 * OUTPUT_H) ///< bottom edge of the rows
#define OUTPUT_HINT_Y 179                     ///< top edge of the explanation
#define OUTPUT_HINT_H (2 * HINT_LINE_H)       ///< its height

static const audio_output_t s_outputs[] = { OUT_BLUETOOTH, OUT_I2S }; ///< outputs from top to bottom

static void draw_output(int key, bool pressed)
{
    const rect_t r = { 0, (int16_t)(ROWS_Y + OUTPUT_H * key), LCD_WIDTH, OUTPUT_H };
    const bool bt = s_outputs[key] == OUT_BLUETOOTH;
    const row_t row = { bt ? ICON_BT : ICON_DAC, text(bt ? TEXT_BLUETOOTH : TEXT_DAC), text(bt ? TEXT_OUTPUT_BT_NOTE : TEXT_OUTPUT_DAC_NOTE), app_output() == s_outputs[key] };
    draw_row(&r, &row, pressed);
}

static void output_rows(void)
{
    for (int i = 0; i < COUNT(s_outputs); i++)
    {
        const rect_t r = { 0, (int16_t)(ROWS_Y + OUTPUT_H * i), LCD_WIDTH, OUTPUT_H };
        if (ui_changed(i, "", "", app_output() == s_outputs[i]))
            ui_key(i, &r, draw_output);
    }
}

static void output_draw(void)
{
    static const rect_t gaps[] = {
        { 0, OUTPUT_END, LCD_WIDTH, OUTPUT_HINT_Y - OUTPUT_END },
        { 0, OUTPUT_HINT_Y, UI_PAD, OUTPUT_HINT_H },
        { UI_PAD + TEXT_W, OUTPUT_HINT_Y, LCD_WIDTH - UI_PAD - TEXT_W, OUTPUT_HINT_H },
        { 0, OUTPUT_HINT_Y + OUTPUT_HINT_H, LCD_WIDTH, LCD_HEIGHT - OUTPUT_HINT_Y - OUTPUT_HINT_H },
    };
    ui_header(text(TEXT_OUTPUT), "", UI_SIDE_X);
    row_gap(LCD_WIDTH);
    output_rows();
    ui_gaps(gaps, COUNT(gaps));
    gfx_text_wrap(UI_PAD, OUTPUT_HINT_Y, TEXT_W, HINT_LINE_H, OUTPUT_HINT_H / HINT_LINE_H, &font_12, COL_GREY, COL_BG, ALIGN_LEFT, text(TEXT_OUTPUT_HINT));
}

static void output_tap(int key)
{
    app_set_output(s_outputs[key]);
    output_rows();
}

// ===================================================================
// Bluetooth
// ===================================================================

/**
 * @brief Keys of the Bluetooth page. With Bluetooth switched off, the first one switches it on
 */
enum
{
    DEVICE_FIND,
    DEVICE_FORGET
};

static void bluetooth_show(void)
{
    static const struct
    {
        text_key_t first;  ///< first line, unless it is the name of the device
        text_key_t second; ///< second line
        text_key_t hint;   ///< explanation
    } texts[] = {
        [DEVICE_OFF] = { TEXT_BT_OFF, TEXT_BT_OFF_NOTE, TEXT_BT_OFF_HINT },
        [DEVICE_FAILED] = { TEXT_OUTPUT_FAILED, TEXT_OUTPUT_FAILED_HINT, TEXT_BT_NO_DEVICE_HINT },
        [DEVICE_STARTING] = { TEXT_BLUETOOTH, TEXT_BT_STARTING, TEXT_BT_NO_DEVICE_HINT },
        [DEVICE_NONE] = { TEXT_BT_NO_DEVICE, TEXT_BT_NO_DEVICE_NOTE, TEXT_BT_NO_DEVICE_HINT },
        [DEVICE_CONNECTED] = { TEXT_BLUETOOTH, TEXT_BT_CONNECTED, TEXT_BT_CONNECTED_HINT },
        [DEVICE_WAITING] = { TEXT_BLUETOOTH, TEXT_BT_WAITING, TEXT_BT_UNREACHABLE_HINT },
        [DEVICE_LOST] = { TEXT_BLUETOOTH, TEXT_BT_UNREACHABLE, TEXT_BT_UNREACHABLE_HINT },
    };

    const app_device_t state = app_device();
    const label_key_t keys[] = { { TEXT_BT_FIND, state >= DEVICE_NONE }, { TEXT_BT_FORGET, state > DEVICE_NONE } };
    static const label_key_t on = { TEXT_BT_SWITCH_ON, true };
    show_message(state > DEVICE_NONE ? bt_audio_peer_name() : text(texts[state].first), text(texts[state].second), texts[state].hint);
    if (state == DEVICE_OFF)
        show_labels(&on, 1);
    else
        show_labels(keys, COUNT(keys));
}

static int bluetooth_keys(void)
{
    return app_device() == DEVICE_OFF ? 1 : 2;
}

static void bluetooth_draw(void)
{
    ui_header(text(TEXT_BLUETOOTH), "", UI_SIDE_X);
    message_gaps(HINT_END, bluetooth_keys());
    bluetooth_show();
}

static void bluetooth_tap(int key)
{
    if (app_output() != OUT_BLUETOOTH)
        app_set_output(OUT_BLUETOOTH);
    else
        ui_show(key == DEVICE_FIND ? PAGE_DEVICES : PAGE_FORGET);
}

static void bluetooth_tick(void)
{
    if (!update_due())
        return;
    if (s_nlabels != bluetooth_keys())
        ui_redraw();
    else
        bluetooth_show();
}

static void forget_draw(void)
{
    static const label_key_t keys[] = { { TEXT_BT_KEEP, true }, { TEXT_BT_FORGET, true } };
    ui_header(text(TEXT_BT_FORGET_TITLE), "", UI_SIDE_X);
    message_gaps(HINT_END, COUNT(keys));
    show_message(bt_audio_peer_name(), text(TEXT_BT_FORGET_NOTE), TEXT_BT_FORGET_HINT);
    show_labels(keys, COUNT(keys));
}

static void forget_tap(int key)
{
    if (key == DEVICE_FORGET)
        app_bt_forget();
    ui_show(PAGE_BLUETOOTH);
}

// ===================================================================
// Search for Bluetooth devices
// ===================================================================

#define SEARCH_X    (UI_SIDE_X - UI_SIDE_W)  ///< left edge of the key that starts and ends the search
#define SEARCH_KEY  ROWS                     ///< this key, the rows come first
#define NOTE_AREA   (ROWS + 1)               ///< area of the note in the header, rows and SEARCH_KEY are areas as well
#define WAIT_H      34                       ///< height of the title of the message that takes the place of the rows
#define WAIT_W      (UI_SIDE_X - 8 - UI_PAD) ///< width of its text
#define WAIT_TEXT_Y (UI_HEADER_H + WAIT_H)   ///< top edge of its text
#define WAIT_LINE_H 20                       ///< height of a line of this text
#define WAIT_LINES  5                        ///< number of its lines
#define WAIT_END    (WAIT_TEXT_Y + WAIT_LINES * WAIT_LINE_H)

static bt_dev_t s_devs[BT_SCAN_MAX]; ///< devices found
static int s_ndevs;                  ///< number of these devices
static int s_top;                    ///< first row of the list on this page and on the one for the time zone
static bool s_searching;             ///< the page as shown belongs to a running search
static bool s_listed;                ///< the page as shown has rows, otherwise a message

static void draw_search(int key, bool pressed)
{
    static const rect_t r = { SEARCH_X, 0, UI_SIDE_W - 1, UI_HEADER_H };
    ui_icon(&r, s_searching ? ICON_STOP : ICON_SEARCH, COL_BAR_TEXT, COL_BAR, pressed);
}

static void draw_device(int key, bool pressed)
{
    const rect_t r = row_rect(key, UI_SIDE_X);
    if (s_top + key >= s_ndevs)
    {
        gfx_fill(r.x, r.y, r.w, r.h, COL_BG);
        return;
    }
    const char *name = s_devs[s_top + key].name;
    const row_t row = { .name = name, .chosen = has_device() && strcmp(name, bt_audio_peer_name()) == 0 };
    draw_row(&r, &row, pressed);
}

static void devices_note(char *dst)
{
    dst[0] = 0;
    if (s_ndevs > 0)
        snprintf(dst, VALUE_SIZE, text(TEXT_DEVICES_FOUND), s_ndevs);
    else if (s_searching)
        put(dst, TEXT_DEVICES_SEARCHING);
}

static void devices_rows(void)
{
    s_top = limit_top(s_top, s_ndevs);
    for (int i = 0; i < ROWS; i++)
    {
        const rect_t r = row_rect(i, UI_SIDE_X);
        const bool used = s_top + i < s_ndevs;
        if (ui_changed(i, used ? s_devs[s_top + i].name : "", has_device() ? bt_audio_peer_name() : "", used))
            ui_key(i, used ? &r : NULL, draw_device);
    }
}

static void devices_message(void)
{
    if (!ui_changed(0, "", "", s_searching))
        return;
    gfx_text(UI_PAD, UI_HEADER_H, UI_SIDE_X - UI_PAD, WAIT_H, UI_HEADER_H + 25, &font_17b, s_searching ? COL_TEXT : COL_BAR, COL_BG, ALIGN_LEFT, text(s_searching ? TEXT_DEVICES_WAIT : TEXT_DEVICES_NONE));
    gfx_text_wrap(UI_PAD, WAIT_TEXT_Y, WAIT_W, WAIT_LINE_H, WAIT_LINES, &font_15, COL_CYAN, COL_BG, ALIGN_LEFT, text(s_searching ? TEXT_DEVICES_WAIT_HINT : TEXT_DEVICES_NONE_HINT));
}

static void devices_draw(void)
{
    static const rect_t search = { SEARCH_X, 0, UI_SIDE_W, UI_HEADER_H };
    static const rect_t gaps[] = {
        { 0, UI_HEADER_H, UI_PAD, WAIT_END - UI_HEADER_H },
        { UI_PAD + WAIT_W, WAIT_TEXT_Y, UI_SIDE_X - UI_PAD - WAIT_W, WAIT_END - WAIT_TEXT_Y },
        { 0, WAIT_END, UI_SIDE_X, LCD_HEIGHT - WAIT_END },
    };
    char note[VALUE_SIZE];
    devices_note(note);
    ui_header(text(TEXT_DEVICES), note, SEARCH_X);
    ui_changed(NOTE_AREA, note, "", 0);
    ui_key(SEARCH_KEY, &search, draw_search);
    ui_changed(SEARCH_KEY, "", "", s_searching);
    gfx_fill(UI_SIDE_X - 1, 0, 1, UI_HEADER_H, COL_BG);
    s_listed = s_ndevs > 0;
    if (s_listed)
    {
        row_gap(UI_SIDE_X);
        devices_rows();
    }
    else
    {
        devices_message();
        ui_gaps(gaps, COUNT(gaps));
    }
    ui_arrows(UI_HEADER_H, s_top > 0, s_top + ROWS < s_ndevs);
}

// Draws what has changed. Rows and message have different keys, a change between them needs a new picture.
static void devices_show(void)
{
    char note[VALUE_SIZE];
    if (s_listed != (s_ndevs > 0))
    {
        ui_redraw();
        return;
    }
    devices_note(note);
    if (ui_changed(NOTE_AREA, note, "", 0))
        ui_title(text(TEXT_DEVICES), note, SEARCH_X);
    if (ui_changed(SEARCH_KEY, "", "", s_searching))
        ui_key_redraw(SEARCH_KEY);
    if (s_listed)
        devices_rows();
    else
        devices_message();
    ui_arrows(UI_HEADER_H, s_top > 0, s_top + ROWS < s_ndevs);
}

static void devices_enter(void)
{
    s_ndevs = 0;
    s_top = 0;
    s_searching = app_bt_scan(true);
}

static void devices_leave(void)
{
    app_bt_scan(false);
}

static void devices_tap(int key)
{
    if (key == SEARCH_KEY)
    {
        // The key does what it shows, even if the search has ended since it was drawn
        if (!s_searching)
            s_ndevs = 0;
        app_bt_scan(!s_searching);
        s_searching = !s_searching;
    }
    else if (key == KEY_UP || key == KEY_DOWN)
    {
        s_top += key == KEY_DOWN ? ROWS : -ROWS;
    }
    else
    {
        app_bt_select(&s_devs[s_top + key]);
        ui_show(PAGE_BLUETOOTH);
        return;
    }
    devices_show();
}

static void devices_tick(void)
{
    // The list stands still while a row is pressed, otherwise the finger could reach another device
    if (!update_due())
        return;
    s_ndevs = bt_audio_scan_results(s_devs, BT_SCAN_MAX);
    s_searching = bt_audio_scanning();
    devices_show();
}

// ===================================================================
// Wi-Fi
// ===================================================================

#define ADDRESS_H 20 ///< height of the line below the explanation

static text_key_t wifi_note(void)
{
    const int rssi = net_rssi();
    if (net_state() == NET_CONNECTED)
    {
        return rssi >= RSSI_STRONG ? TEXT_WIFI_STRONG : rssi >= RSSI_GOOD ? TEXT_WIFI_GOOD
                                                                          : TEXT_WIFI_WEAK;
    }
    return net_has_credentials() ? TEXT_WIFI_OFF_TRYING : TEXT_WIFI_OFF_NEW;
}

static void mac_text(char *dst)
{
    snprintf(dst, VALUE_SIZE, text(TEXT_SETUP_MAC), net_mac());
}

static void wifi_show(void)
{
    const text_key_t note = wifi_note();
    const bool online = net_state() == NET_CONNECTED;
    const label_key_t key = { net_has_credentials() ? TEXT_WIFI_AGAIN : TEXT_WIFI_SETUP, true };
    char address[VALUE_SIZE];
    show_message(text(online ? TEXT_WIFI_CONNECTED : TEXT_WIFI_OFF), text(note), online ? TEXT_WIFI_CHANGE_HINT : TEXT_WIFI_OFF_HINT);
    if (online)
        snprintf(address, sizeof address, text(TEXT_WIFI_ADDRESS), net_address());
    else
        mac_text(address);
    if (ui_changed(AREA_ADDRESS, address, "", online))
        gfx_text(UI_PAD, HINT_END, TEXT_W, ADDRESS_H, 178, online ? &font_15 : &font_12, online ? COL_CYAN : COL_GREY, COL_BG, ALIGN_LEFT, address);
    show_labels(&key, 1);
}

static void wifi_draw(void)
{
    ui_header(text(TEXT_WIFI), "", UI_SIDE_X);
    message_gaps(HINT_END + ADDRESS_H, 1);
    wifi_show();
}

static void wifi_tap(int key)
{
    ui_show(PAGE_SETUP);
}

static void wifi_tick(void)
{
    if (update_due())
        wifi_show();
}

// ===================================================================
// Setup of the Wi-Fi
// ===================================================================

#define STEP_H         60                         ///< height of the first two steps
#define STEP_NUMBER_X  14                         ///< left edge of the number of a step
#define STEP_TEXT_X    42                         ///< left edge of its text
#define STEP_LAST_Y    (UI_HEADER_H + 2 * STEP_H) ///< top edge of the third step
#define SETUP_STATE_Y  202                        ///< top edge of the strip with the state
#define SETUP_LEAVE_MS 5000                       ///< time for reading the result before the radio leaves the setup

static int64_t s_leave_at; ///< end of the setup after success, 0 for none

static void setup_state(void)
{
    static const struct
    {
        text_key_t text;                                                                                                                             ///< text
        uint16_t color;                                                                                                                              ///< its colour
    } states[] = { { TEXT_SETUP_WAITING, COL_GREY }, { TEXT_SETUP_TRYING, COL_CYAN }, { TEXT_SETUP_OK, COL_CYAN }, { TEXT_SETUP_FAILED, COL_BAR } }; // the order corresponds to net_try_t

    const net_try_t state = net_try_state();
    if (!ui_changed(0, "", "", state))
        return;
    gfx_text(UI_PAD, SETUP_STATE_Y, TEXT_W, 22, 219, &font_15, states[state].color, COL_KEY, ALIGN_LEFT, text(states[state].text));
    s_leave_at = state == NET_TRY_OK ? now_ms() + SETUP_LEAVE_MS : 0;
}

static void setup_draw(void)
{
    static const text_key_t steps[] = { TEXT_SETUP_JOIN, TEXT_SETUP_OPEN };
    static const char *const values[] = { APP_NAME, NET_AP_ADDRESS };
    const int w = LCD_WIDTH - UI_PAD - STEP_TEXT_X;
    char mac[VALUE_SIZE];
    ui_header(text(TEXT_WIFI_SETUP), "", UI_SIDE_X);
    for (int i = 0; i < COUNT(steps); i++)
    {
        const int y = UI_HEADER_H + STEP_H * i;
        const char number[] = { (char)('1' + i), 0 };
        gfx_fill(0, y, STEP_NUMBER_X, STEP_H - 1, COL_BG);
        gfx_text(STEP_NUMBER_X, y, STEP_TEXT_X - STEP_NUMBER_X, STEP_H - 1, y + 39, &font_19b, COL_BAR, COL_BG, ALIGN_LEFT, number);
        gfx_text(STEP_TEXT_X, y, w, 29, y + 23, &font_15, COL_TEXT, COL_BG, ALIGN_LEFT, text(steps[i]));
        gfx_text(STEP_TEXT_X, y + 29, w, STEP_H - 30, y + 46, &font_17b, COL_CYAN, COL_BG, ALIGN_LEFT, values[i]);
        gfx_fill(STEP_TEXT_X + w, y, UI_PAD, STEP_H - 1, COL_BG);
        gfx_fill(0, y + STEP_H - 1, LCD_WIDTH, 1, COL_LINE);
    }
    gfx_fill(0, STEP_LAST_Y, STEP_NUMBER_X, SETUP_STATE_Y - STEP_LAST_Y, COL_BG);
    gfx_text(STEP_NUMBER_X, STEP_LAST_Y, STEP_TEXT_X - STEP_NUMBER_X, SETUP_STATE_Y - STEP_LAST_Y, 188, &font_19b, COL_BAR, COL_BG, ALIGN_LEFT, "3");
    gfx_text(STEP_TEXT_X, STEP_LAST_Y, w, SETUP_STATE_Y - STEP_LAST_Y, 187, &font_15, COL_TEXT, COL_BG, ALIGN_LEFT, text(TEXT_SETUP_ENTER));
    gfx_fill(STEP_TEXT_X + w, STEP_LAST_Y, UI_PAD, SETUP_STATE_Y - STEP_LAST_Y, COL_BG);
    gfx_fill(0, SETUP_STATE_Y, UI_PAD, LCD_HEIGHT - SETUP_STATE_Y, COL_KEY);
    gfx_fill(UI_PAD + TEXT_W, SETUP_STATE_Y, UI_PAD, LCD_HEIGHT - SETUP_STATE_Y, COL_KEY);
    mac_text(mac);
    gfx_text(UI_PAD, SETUP_STATE_Y + 22, TEXT_W, LCD_HEIGHT - SETUP_STATE_Y - 22, 234, &font_12, COL_GREY, COL_KEY, ALIGN_LEFT, mac);
    setup_state();
}

static void setup_enter(void)
{
    app_setup(true);
}

static void setup_leave(void)
{
    app_setup(false);
}

static void setup_tick(void)
{
    if (!update_due())
        return;
    setup_state();
    if (s_leave_at && now_ms() >= s_leave_at)
        ui_show(PAGE_RADIO);
}

// ===================================================================
// Settings
// ===================================================================

#define SETTING_ROTATE 3 ///< position of the tile that rotates the picture

static void value_language(char *dst)
{
    put(dst, TEXT_LANGUAGE_NAME);
}

static void value_zone(char *dst)
{
    put(dst, wallclock_zone_name(wallclock_zone()));
}

static void value_brightness(char *dst)
{
    snprintf(dst, VALUE_SIZE, text(TEXT_PERCENT), settings_brightness());
}

static void value_rotate(char *dst)
{
    put(dst, TEXT_ROTATE_NOTE);
}

static void value_touch(char *dst)
{
    put(dst, TEXT_TOUCH_NOTE);
}

static void settings_draw(void)
{
    static const tile_t tiles[] = {
        { ICON_LANGUAGE, TEXT_LANGUAGE, value_language, PAGE_LANGUAGE },
        { ICON_ZONE, TEXT_ZONE, value_zone, PAGE_ZONE },
        { ICON_BRIGHTNESS, TEXT_BRIGHTNESS, value_brightness, PAGE_BRIGHTNESS },
        [SETTING_ROTATE] = { ICON_ROTATE, TEXT_ROTATE, value_rotate, PAGE_SETTINGS },
        { ICON_TOUCH, TEXT_TOUCH, value_touch, PAGE_CALIBRATE },
    };
    draw_tiles(TEXT_SETTINGS, tiles, COUNT(tiles));
}

static void settings_tap(int key)
{
    if (key == SETTING_ROTATE)
        ui_rotate();
    else
        tiles_tap(key);
}

// ===================================================================
// Language
// ===================================================================

static const char *const s_languages[LANG_COUNT] = { [LANG_DE] = "Deutsch", [LANG_EN] = "English" }; ///< every language in its own words

static void draw_language(int key, bool pressed)
{
    const rect_t r = row_rect(key, LCD_WIDTH);
    const row_t row = { .name = s_languages[key], .chosen = key == (int)text_language() };
    draw_row(&r, &row, pressed);
}

static void language_draw(void)
{
    const rect_t end = row_rect(LANG_COUNT, LCD_WIDTH);
    ui_header(text(TEXT_LANGUAGE_TITLE), "", UI_SIDE_X);
    row_gap(LCD_WIDTH);
    for (int i = 0; i < LANG_COUNT; i++)
    {
        const rect_t r = row_rect(i, LCD_WIDTH);
        ui_key(i, &r, draw_language);
    }
    gfx_fill(0, end.y, LCD_WIDTH, LCD_HEIGHT - end.y, COL_BG);
}

static void language_tap(int key)
{
    app_set_language((text_lang_t)key);
}

// ===================================================================
// Time zone
// ===================================================================

static void draw_zone(int key, bool pressed)
{
    const rect_t r = row_rect(key, UI_SIDE_X);
    const int i = s_top + key;
    const row_t row = { .name = text(wallclock_zone_name(i)), .note = text(wallclock_zone_cities(i)), .chosen = i == wallclock_zone() };
    draw_row(&r, &row, pressed);
}

static void zone_rows(void)
{
    s_top = limit_top(s_top, wallclock_zones());
    for (int i = 0; i < ROWS; i++)
    {
        const rect_t r = row_rect(i, UI_SIDE_X);
        if (ui_changed(i, "", "", 2 * (s_top + i) + (s_top + i == wallclock_zone())))
            ui_key(i, &r, draw_zone);
    }
    ui_arrows(UI_HEADER_H, s_top > 0, s_top + ROWS < wallclock_zones());
}

static void zone_enter(void)
{
    s_top = wallclock_zone() - ROWS / 2;
}

static void zone_draw(void)
{
    ui_header(text(TEXT_ZONE), "", UI_SIDE_X);
    row_gap(UI_SIDE_X);
    zone_rows();
}

static void zone_tap(int key)
{
    if (key == KEY_UP || key == KEY_DOWN)
        s_top += key == KEY_DOWN ? ROWS : -ROWS;
    else
        wallclock_set_zone(s_top + key);
    zone_rows();
}

// ===================================================================
// Brightness
// ===================================================================

#define BRIGHTNESS_STEP 10  ///< change per press in percent
#define BRIGHTNESS_ICON 4   ///< left edge of the icon
#define BRIGHTNESS_X    48  ///< left edge of the bar
#define BRIGHTNESS_Y    115 ///< top edge of the bar
#define BRIGHTNESS_W    206 ///< width of the bar
#define BRIGHTNESS_H    6   ///< height of the bar
#define BRIGHTNESS_TEXT 258 ///< left edge of the value
#define BRIGHTNESS_TOP  100 ///< top edge of icon and value
#define BRIGHTNESS_SIZE 36  ///< width of the icon, height of icon and value
#define BRIGHTNESS_END  (BRIGHTNESS_TOP + BRIGHTNESS_SIZE)

static void draw_brightness_key(int key, bool pressed)
{
    const rect_t r = { (int16_t)(key * TILE_X), KEYS_Y, (int16_t)(TILE_X - 1 + key), KEYS_H };
    ui_icon(&r, key == 0 ? ICON_MINUS : ICON_PLUS, COL_KEY_TEXT, COL_KEY, pressed);
}

static void brightness_value(void)
{
    char value[VALUE_SIZE];
    value_brightness(value);
    if (!ui_changed(0, value, "", 0))
        return;
    gfx_bar(BRIGHTNESS_X, BRIGHTNESS_Y, BRIGHTNESS_W, BRIGHTNESS_H, BRIGHTNESS_W * settings_brightness() / SETTINGS_BRIGHTNESS_MAX, COL_BAR, COL_TRACK, COL_BG);
    gfx_text(BRIGHTNESS_TEXT, BRIGHTNESS_TOP, LCD_WIDTH - UI_PAD - BRIGHTNESS_TEXT, BRIGHTNESS_SIZE, 124, &font_17b, COL_TEXT, COL_BG, ALIGN_RIGHT, value);
}

static void brightness_draw(void)
{
    static const rect_t icon = { BRIGHTNESS_ICON, BRIGHTNESS_TOP, BRIGHTNESS_SIZE, BRIGHTNESS_SIZE };
    static const rect_t gaps[] = {
        { 0, UI_HEADER_H, LCD_WIDTH, BRIGHTNESS_TOP - UI_HEADER_H },
        { 0, BRIGHTNESS_TOP, BRIGHTNESS_ICON, BRIGHTNESS_SIZE },
        { BRIGHTNESS_ICON + BRIGHTNESS_SIZE, BRIGHTNESS_TOP, BRIGHTNESS_X - BRIGHTNESS_ICON - BRIGHTNESS_SIZE, BRIGHTNESS_SIZE },
        { BRIGHTNESS_X, BRIGHTNESS_TOP, BRIGHTNESS_W, BRIGHTNESS_Y - BRIGHTNESS_TOP },
        { BRIGHTNESS_X, BRIGHTNESS_Y + BRIGHTNESS_H, BRIGHTNESS_W, BRIGHTNESS_END - BRIGHTNESS_Y - BRIGHTNESS_H },
        { BRIGHTNESS_X + BRIGHTNESS_W, BRIGHTNESS_TOP, BRIGHTNESS_TEXT - BRIGHTNESS_X - BRIGHTNESS_W, BRIGHTNESS_SIZE },
        { LCD_WIDTH - UI_PAD, BRIGHTNESS_TOP, UI_PAD, BRIGHTNESS_SIZE },
        { 0, BRIGHTNESS_END, LCD_WIDTH, KEYS_Y - BRIGHTNESS_END },
        { TILE_X - 1, KEYS_Y, 1, KEYS_H },
    };
    ui_header(text(TEXT_BRIGHTNESS), "", UI_SIDE_X);
    ui_gaps(gaps, COUNT(gaps));
    ui_icon(&icon, ICON_BRIGHTNESS, COL_BAR, COL_BG, false);
    brightness_value();
    for (int i = 0; i < 2; i++)
    {
        const rect_t r = { (int16_t)(i * TILE_X), KEYS_Y, TILE_X, KEYS_H };
        ui_key(i, &r, draw_brightness_key);
    }
}

static void brightness_tap(int key)
{
    app_set_brightness(settings_brightness() + (key == 0 ? -BRIGHTNESS_STEP : BRIGHTNESS_STEP));
    brightness_value();
}

// ===================================================================
// Info
// ===================================================================

#define INFO_LINE_H  39  ///< height of a line
#define INFO_VALUE_X 112 ///< left edge of the values

static void value_version(char *dst)
{
    snprintf(dst, VALUE_SIZE, "%s %s", APP_NAME, APP_VERSION);
}

static void value_card(char *dst)
{
    switch (sdcard_state())
    {
    case SD_CHECKING: put(dst, TEXT_INFO_CARD_CHECKING); break;
    case SD_NONE: put(dst, TEXT_INFO_CARD_NONE); break;
    case SD_UNREADABLE: put(dst, TEXT_INFO_CARD_BAD); break;
    case SD_READABLE: snprintf(dst, VALUE_SIZE, text(TEXT_INFO_CARD_FILES), sdcard_mp3_files()); break;
    }
}

static void value_mac(char *dst)
{
    snprintf(dst, VALUE_SIZE, "%s", net_mac());
}

static const struct
{
    text_key_t name;          ///< label
    void (*value)(char *dst); ///< writes the value, `dst` has VALUE_SIZE bytes
} s_info[] = {
    { TEXT_INFO_VERSION, value_version },
    { TEXT_WIFI, value_wifi },
    { TEXT_BLUETOOTH, value_bluetooth },
    { TEXT_INFO_CARD, value_card },
    { TEXT_INFO_MAC, value_mac },
};

static void info_values(void)
{
    char value[VALUE_SIZE];
    for (int i = 0; i < COUNT(s_info); i++)
    {
        const int y = UI_HEADER_H + INFO_LINE_H * i;
        s_info[i].value(value);
        if (ui_changed(i, value, "", 0))
            gfx_text(INFO_VALUE_X, y, LCD_WIDTH - UI_PAD - INFO_VALUE_X, INFO_LINE_H - 1, y + 25, &font_15, COL_TEXT, COL_BG, ALIGN_LEFT, value);
    }
}

static void info_draw(void)
{
    ui_header(text(TEXT_INFO), "", UI_SIDE_X);
    for (int i = 0; i < COUNT(s_info); i++)
    {
        const int y = UI_HEADER_H + INFO_LINE_H * i;
        gfx_fill(0, y, UI_PAD, INFO_LINE_H - 1, COL_BG);
        gfx_text(UI_PAD, y, INFO_VALUE_X - UI_PAD, INFO_LINE_H - 1, y + 24, &font_12, COL_GREY, COL_BG, ALIGN_LEFT, text(s_info[i].name));
        gfx_fill(LCD_WIDTH - UI_PAD, y, UI_PAD, INFO_LINE_H - 1, COL_BG);
        if (i < COUNT(s_info) - 1)
            gfx_fill(0, y + INFO_LINE_H - 1, LCD_WIDTH, 1, COL_LINE);
        else
            gfx_fill(0, y + INFO_LINE_H - 1, LCD_WIDTH, LCD_HEIGHT - y - INFO_LINE_H + 1, COL_BG);
    }
    info_values();
}

static void info_tick(void)
{
    if (update_due())
        info_values();
}

// ===================================================================
// Calibration
// ===================================================================

#define CROSS_MARGIN   24 ///< distance of the crosses from the edges of the picture
#define CROSS_ARM      12 ///< length of an arm
#define CROSS_WIDTH    2  ///< thickness of an arm
#define CROSS_SIZE     (2 * CROSS_ARM)
#define CROSS_FIRST    (CROSS_MARGIN - CROSS_ARM) ///< left and top edge of the first cross
#define CROSS_END      (CROSS_FIRST + CROSS_SIZE) ///< its right and bottom edge
#define CALIB_POLLS    6                          ///< measurements per cross that are averaged
#define CALIB_X        48                         ///< left edge of the instructions
#define CALIB_W        224                        ///< their width
#define CALIB_Y        82                         ///< top edge of the number of the cross
#define CALIB_TEXT_Y   108                        ///< top edge of the explanation
#define CALIB_LINE_H   20                         ///< height of its lines
#define CALIB_LINES    4                          ///< lines of the explanation
#define CALIB_END      (CALIB_TEXT_Y + CALIB_LINES * CALIB_LINE_H)
#define CALIB_NOTE_X   40    ///< distance of the title and of the note at the bottom from both sides
#define CALIB_NOTE_Y   206   ///< top edge of the note
#define CALIB_NOTE_H   20    ///< its height
#define CALIB_LEAVE_MS 30000 ///< a calibrated radio leaves the page after this time without a touch

static struct
{
    int step;                                ///< current cross
    int polls;                               ///< measurements collected at the current cross
    int sum_x;                               ///< sum of the raw values of the X plate
    int sum_y;                               ///< sum of the raw values of the Y plate
    int64_t leave_at;                        ///< time at which the page is left without a touch, 0 for never
    touch_point_t point[TOUCH_CALIB_POINTS]; ///< crosses with their measured raw values
} s_cal;

// Fills the square around the current cross and draws the cross in it.
static void calib_cross(bool visible)
{
    const touch_point_t *p = &s_cal.point[s_cal.step];
    const bool header = p->y < UI_HEADER_H;
    const uint16_t bg = header ? COL_BAR : COL_BG, color = visible ? (header ? COL_BAR_TEXT : COL_BAR) : bg;
    const int x = p->x - CROSS_ARM, y = p->y - CROSS_ARM, side = CROSS_ARM - CROSS_WIDTH / 2;
    for (int i = 0; i < 2; i++)
    {
        // The parts above and below the horizontal arm
        const int top = y + i * (side + CROSS_WIDTH);
        gfx_fill(x, top, side, side, bg);
        gfx_fill(x + side, top, CROSS_WIDTH, side, color);
        gfx_fill(x + side + CROSS_WIDTH, top, side, side, bg);
    }
    gfx_fill(x, y + side, CROSS_SIZE, CROSS_WIDTH, color);
}

static void calib_text(text_key_t key, bool warn)
{
    char t[VALUE_SIZE];
    snprintf(t, sizeof t, text(TEXT_CALIB_COUNT), s_cal.step + 1, TOUCH_CALIB_POINTS);
    if (ui_changed(0, t, "", warn))
        gfx_text(CALIB_X, CALIB_Y, CALIB_W, CALIB_TEXT_Y - CALIB_Y, 100, &font_17b, warn ? COL_BAR : COL_TEXT, COL_BG, ALIGN_LEFT, t);
    if (ui_changed(1, text(key), "", 0))
        gfx_text_wrap(CALIB_X, CALIB_TEXT_Y, CALIB_W, CALIB_LINE_H, CALIB_LINES, &font_15, COL_CYAN, COL_BG, ALIGN_LEFT, text(key));
}

static void calib_begin(void)
{
    const int right = LCD_WIDTH - CROSS_MARGIN, bottom = LCD_HEIGHT - CROSS_MARGIN;
    s_cal.step = 0;
    s_cal.polls = 0;
    s_cal.point[0] = (touch_point_t){ .x = CROSS_MARGIN, .y = CROSS_MARGIN };
    s_cal.point[1] = (touch_point_t){ .x = right, .y = CROSS_MARGIN };
    s_cal.point[2] = (touch_point_t){ .x = right, .y = bottom };
    s_cal.point[3] = (touch_point_t){ .x = CROSS_MARGIN, .y = bottom };
    calib_cross(true);
}

static void calib_enter(void)
{
    s_cal.leave_at = touch_calibrated() ? now_ms() + CALIB_LEAVE_MS : 0;
}

static void calib_draw(void)
{
    static const rect_t gaps[] = {
        { 0, UI_HEADER_H, LCD_WIDTH, CALIB_Y - UI_HEADER_H },
        { 0, CALIB_Y, CALIB_X, CALIB_END - CALIB_Y },
        { CALIB_X + CALIB_W, CALIB_Y, LCD_WIDTH - CALIB_X - CALIB_W, CALIB_END - CALIB_Y },
        { 0, CALIB_END, LCD_WIDTH, CALIB_NOTE_Y - CALIB_END },
        { 0, CALIB_NOTE_Y, CALIB_NOTE_X, CALIB_NOTE_H },
        { LCD_WIDTH - CALIB_NOTE_X, CALIB_NOTE_Y, CALIB_NOTE_X, CALIB_NOTE_H },
        { 0, CALIB_NOTE_Y + CALIB_NOTE_H, LCD_WIDTH, LCD_HEIGHT - CALIB_NOTE_Y - CALIB_NOTE_H },
    };
    char t[VALUE_SIZE] = "";
    ui_clear();
    // The first cross is in the header, to the left of the title
    gfx_fill(0, 0, CALIB_NOTE_X, CROSS_FIRST, COL_BAR);
    gfx_fill(0, CROSS_FIRST, CROSS_FIRST, CROSS_SIZE, COL_BAR);
    calib_begin();
    gfx_fill(CROSS_END, CROSS_FIRST, CALIB_NOTE_X - CROSS_END, CROSS_SIZE, COL_BAR);
    gfx_fill(0, CROSS_END, CALIB_NOTE_X, UI_HEADER_H - CROSS_END, COL_BAR);
    gfx_text(CALIB_NOTE_X, 0, LCD_WIDTH - 2 * CALIB_NOTE_X, UI_HEADER_H, 29, &font_19b, COL_BAR_TEXT, COL_BAR, ALIGN_CENTER, text(TEXT_TOUCH));
    gfx_fill(LCD_WIDTH - CALIB_NOTE_X, 0, CALIB_NOTE_X, UI_HEADER_H, COL_BAR);
    ui_gaps(gaps, COUNT(gaps));
    calib_text(TEXT_CALIB_FIRST, false);
    if (s_cal.leave_at)
        snprintf(t, sizeof t, text(TEXT_CALIB_LEAVE), CALIB_LEAVE_MS / 1000);
    gfx_text(CALIB_NOTE_X, CALIB_NOTE_Y, LCD_WIDTH - 2 * CALIB_NOTE_X, CALIB_NOTE_H, 220, &font_12, COL_GREY, COL_BG, ALIGN_CENTER, t);
}

// Averages the raw values while the finger is on the cross. It disappears when there are enough of them, the next one appears after the finger has left.
static void calib_touch(touch_phase_t phase)
{
    if (s_cal.leave_at)
        s_cal.leave_at = now_ms() + CALIB_LEAVE_MS;
    if (phase == PHASE_DOWN)
        s_cal.polls = s_cal.sum_x = s_cal.sum_y = 0;
    if (phase != PHASE_UP)
    {
        if (s_cal.polls < CALIB_POLLS)
        {
            s_cal.sum_x += ui_touch_sample()->x;
            s_cal.sum_y += ui_touch_sample()->y;
            if (++s_cal.polls == CALIB_POLLS)
            {
                calib_cross(false);
            }
        }
        return;
    }
    if (s_cal.polls < CALIB_POLLS)
    {
        calib_text(TEXT_CALIB_SHORT, true);
        return;
    }
    s_cal.point[s_cal.step].raw_x = s_cal.sum_x / CALIB_POLLS;
    s_cal.point[s_cal.step].raw_y = s_cal.sum_y / CALIB_POLLS;
    if (++s_cal.step < TOUCH_CALIB_POINTS)
    {
        s_cal.polls = 0;
        calib_cross(true);
        calib_text(TEXT_CALIB_NEXT, false);
        return;
    }
    if (touch_calibrate(s_cal.point))
    {
        ui_show(s_cal.leave_at ? PAGE_SETTINGS : pages_first());
        return;
    }
    calib_begin();
    calib_text(TEXT_CALIB_WRONG, true);
}

static void calib_tick(void)
{
    if (s_cal.leave_at && now_ms() >= s_cal.leave_at)
        ui_show(PAGE_SETTINGS);
}

// ===================================================================
// Page table
// ===================================================================

static const ui_page_t s_pages[PAGE_COUNT] = {
    [PAGE_MENU] = { .name = "menü", .parent = PAGE_RADIO, .draw = menu_draw, .tap = tiles_tap, .tick = tiles_tick },
    [PAGE_OUTPUT] = { .name = "ton", .parent = PAGE_MENU, .draw = output_draw, .tap = output_tap },
    [PAGE_BLUETOOTH] = { .name = "bluetooth", .parent = PAGE_MENU, .draw = bluetooth_draw, .tap = bluetooth_tap, .tick = bluetooth_tick },
    [PAGE_DEVICES] = { .name = "geräte", .parent = PAGE_BLUETOOTH, .enter = devices_enter, .draw = devices_draw, .leave = devices_leave, .tap = devices_tap, .tick = devices_tick },
    [PAGE_FORGET] = { .name = "vergessen", .parent = PAGE_BLUETOOTH, .draw = forget_draw, .tap = forget_tap },
    [PAGE_WIFI] = { .name = "wlan", .parent = PAGE_MENU, .draw = wifi_draw, .tap = wifi_tap, .tick = wifi_tick },
    [PAGE_SETUP] = { .name = "einrichtung", .parent = PAGE_RADIO, .enter = setup_enter, .draw = setup_draw, .leave = setup_leave, .tick = setup_tick },
    [PAGE_SETTINGS] = { .name = "einstellungen", .parent = PAGE_MENU, .draw = settings_draw, .tap = settings_tap, .tick = tiles_tick },
    [PAGE_LANGUAGE] = { .name = "sprache", .parent = PAGE_SETTINGS, .draw = language_draw, .tap = language_tap },
    [PAGE_ZONE] = { .name = "zeitzone", .parent = PAGE_SETTINGS, .enter = zone_enter, .draw = zone_draw, .tap = zone_tap },
    [PAGE_BRIGHTNESS] = { .name = "helligkeit", .parent = PAGE_SETTINGS, .draw = brightness_draw, .tap = brightness_tap },
    [PAGE_INFO] = { .name = "info", .parent = PAGE_MENU, .draw = info_draw, .tick = info_tick },
    [PAGE_CALIBRATE] = { .name = "kalibrierung", .enter = calib_enter, .draw = calib_draw, .touch = calib_touch, .tick = calib_tick },
};

const ui_page_t *pages_get(ui_page_id_t page)
{
    return page == PAGE_RADIO ? &g_view_radio : page == PAGE_STATIONS ? &g_view_stations
                                            : page == PAGE_CARD       ? &g_view_card
                                                                      : &s_pages[page];
}

ui_page_id_t pages_first(void)
{
    if (!touch_calibrated())
        return PAGE_CALIBRATE;
    return net_has_credentials() ? PAGE_RADIO : PAGE_SETUP;
}
