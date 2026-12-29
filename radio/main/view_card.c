// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include "esp_timer.h"

#include "app.h"
#include "gfx.h"
#include "player.h"
#include "text.h"
#include "view.h"

// List with the folders and titles of the SD card

#define LIST_TOP     40  ///< height of the header, the rows begin below
#define ROW_H        40  ///< height of a row
#define TITLE_W      150 ///< width of the texts in the header
#define PARENT_X     160 ///< left edge of the key that leads to the folder above
#define PARENT_W     44  ///< its width
#define SLIDERS_X    208 ///< left edge of the key that leads to the menu
#define SLIDERS_W    52  ///< its width
#define LIST_TOUCH_H 44  ///< height of the keys in the header for the finger, they reach into the first row
#define MARK_X       10  ///< left edge of the number
#define SYMBOL_X     9   ///< left edge of the symbol for a folder or a title without a number
#define SYMBOL_W     16  ///< its width
#define NAME_X       38  ///< left edge of the name
#define NAME_END     (UI_SIDE_X - 6)
#define PLAY_X       222 ///< left edge of the key that plays a folder
#define PLAY_NAME    6   ///< distance between the name of a folder and this key
#define PLAY_W       44  ///< its width
#define PLAY_GAP     2   ///< distance between this key and the column at the edge, also between a yellow row and the key
#define PATIENCE_MS  400 ///< reading takes this long before the page says so

/**
 * @brief Keys of the page, the rows come first. Each of them is also an area that is only drawn when its content has changed
 */
enum
{
    CARD_PARENT = PLAYER_ROWS,
    CARD_SLIDERS,
    CARD_TITLE,   ///< not a key: folder and position
    CARD_MESSAGE, ///< not a key: message in place of the rows
    CARD_PLAY     ///< not an area: plays the folder in the first row, those of the other rows follow
};

_Static_assert(CARD_MESSAGE < UI_AREAS, "every area has its checksum");

static player_list_t s_list;  ///< list as shown
static unsigned s_generation; ///< its state
static bool s_listed;         ///< the page as shown has rows, otherwise a message
static int64_t s_reading_ms;  ///< since then the card is being read, 0: the page says so already

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void draw_header_key(int key, bool pressed)
{
    const int x = key == CARD_PARENT ? PARENT_X : key == CARD_SLIDERS ? SLIDERS_X
                                                                      : UI_SIDE_X;
    const rect_t r = { (int16_t)x, 0, key == CARD_PARENT ? PARENT_W : key == CARD_SLIDERS ? SLIDERS_W
                                                                                          : UI_SIDE_W,
                       LIST_TOP };
    const bool on = key != CARD_PARENT || (s_list.state == LIST_READY && !s_list.root);
    ui_icon(&r, key == CARD_PARENT ? ICON_LEVEL_UP : key == CARD_SLIDERS ? ICON_SLIDERS
                                                                         : ICON_CLOSE,
            on ? COL_KEY_TEXT : COL_OFF, COL_KEY, pressed);
}

static void draw_header(void)
{
    static const rect_t parent = { PARENT_X - 2, 0, PARENT_W + 4, LIST_TOUCH_H };
    static const rect_t sliders = { SLIDERS_X - 2, 0, SLIDERS_W + 4, LIST_TOUCH_H };
    static const rect_t close = { UI_SIDE_X - 4, 0, UI_SIDE_W + 4, LIST_TOUCH_H };
    const bool ready = s_list.state == LIST_READY;
    const char *title = ready && !s_list.root ? s_list.folder : text(TEXT_CARD);
    char note[32] = "";
    if (ready && s_list.count > 0)
    {
        if (s_list.chosen >= 0)
            snprintf(note, sizeof note, text(TEXT_POSITION), s_list.chosen + 1, s_list.count);
        else
            snprintf(note, sizeof note, text(s_list.count == 1 ? TEXT_CARD_ENTRY : TEXT_CARD_ENTRIES), s_list.count);
    }
    if (ui_changed(CARD_TITLE, title, note, 0))
    {
        gfx_fill(0, 0, UI_PAD, LIST_TOP, COL_KEY);
        if (note[0])
        {
            gfx_text(UI_PAD, 0, TITLE_W, 24, 19, &font_17b, COL_BAR, COL_KEY, ALIGN_LEFT, title);
            gfx_text(UI_PAD, 24, TITLE_W, LIST_TOP - 24, 34, &font_12, COL_GREY, COL_KEY, ALIGN_LEFT, note);
        }
        else
        {
            gfx_text(UI_PAD, 0, TITLE_W, LIST_TOP, 26, &font_17b, COL_BAR, COL_KEY, ALIGN_LEFT, title);
        }
    }
    if (ui_changed(CARD_PARENT, "", "", ready && !s_list.root))
        ui_key(CARD_PARENT, ready && !s_list.root ? &parent : NULL, draw_header_key);
    if (!ui_changed(CARD_SLIDERS, "", "", 0))
        return;
    gfx_fill(PARENT_X + PARENT_W, 0, SLIDERS_X - PARENT_X - PARENT_W, LIST_TOP, COL_KEY);
    ui_key(CARD_SLIDERS, &sliders, draw_header_key);
    gfx_fill(SLIDERS_X + SLIDERS_W, 0, UI_SIDE_X - SLIDERS_X - SLIDERS_W, LIST_TOP, COL_KEY);
    ui_key(KEY_CLOSE, &close, draw_header_key);
}

static void draw_row(int row, bool pressed)
{
    const int y = LIST_TOP + ROW_H * row, h = ROW_H - 1;
    player_row_t r;
    player_get_row(row, &r);
    if (!r.name[0])
    {
        gfx_fill(0, y, UI_SIDE_X, ROW_H, COL_BG);
        return;
    }
    const uint16_t area = pressed ? COL_TEXT : r.chosen ? COL_BAR
                                                        : COL_BG;
    const uint16_t mark = pressed ? COL_BG : r.chosen ? COL_BAR_TEXT
                                         : r.folder   ? COL_BAR
                                                      : COL_GREY;
    const int end = r.folder ? PLAY_X : UI_SIDE_X, name_end = r.folder ? PLAY_X - PLAY_NAME : NAME_END;
    if (r.number >= 0)
    {
        char number[12];
        snprintf(number, sizeof number, "%d", r.number);
        gfx_fill(0, y, MARK_X, h, area);
        gfx_text(MARK_X, y, NAME_X - MARK_X, h, y + 24, &font_12, mark, area, ALIGN_LEFT, number);
    }
    else
    {
        gfx_fill(0, y, SYMBOL_X, h, area);
        gfx_icon(SYMBOL_X, y, SYMBOL_W, h, &font_status, mark, area, r.folder ? ICON_FOLDER_SMALL : ICON_NOTE_SMALL);
        gfx_fill(SYMBOL_X + SYMBOL_W, y, NAME_X - SYMBOL_X - SYMBOL_W, h, area);
    }
    gfx_text(NAME_X, y, name_end - NAME_X, h, y + 26, r.chosen ? &font_16b : &font_16, pressed ? COL_BG : r.chosen ? COL_BAR_TEXT
                                                                                                                   : COL_KEY_TEXT,
             area, ALIGN_LEFT, r.name);
    gfx_fill(name_end, y, end - name_end, h, area);
    gfx_fill(0, y + h, UI_SIDE_X, 1, r.chosen || row == PLAYER_ROWS - 1 ? COL_BG : COL_LINE);
}

// Draws the key that plays the folder in a row. A title has none, its row covers the whole width.
static void draw_play(int key, bool pressed)
{
    const int row = key - CARD_PLAY, y = LIST_TOP + ROW_H * row, h = ROW_H - 1;
    player_row_t r;
    player_get_row(row, &r);
    if (!r.name[0] || !r.folder)
        return;
    const int gap = r.chosen ? PLAY_GAP : 0;
    const rect_t area = { (int16_t)(PLAY_X + gap), (int16_t)y, (int16_t)(PLAY_W - gap), (int16_t)h };
    gfx_fill(PLAY_X, y, gap, h, COL_BG);
    ui_icon(&area, ICON_PLAY, COL_BAR, COL_KEY, pressed);
    gfx_fill(PLAY_X + PLAY_W, y, PLAY_GAP, h, COL_BG);
}

static bool row_changed(int row, const player_row_t *r)
{
    return ui_changed(row, r->name, "", 4 * r->number + 2 * r->folder + r->chosen);
}

// Explains in place of the rows why there are none. The area stays empty until reading takes long.
static void show_message(void)
{
    text_key_t first, second = TEXT_CARD_READING;
    uint16_t color = COL_BAR;
    switch (s_list.state)
    {
    case LIST_NO_CARD:
        first = TEXT_CARD_NONE;
        second = TEXT_CARD_NONE_HINT;
        break;
    case LIST_UNREADABLE:
        first = TEXT_CARD_BAD;
        second = TEXT_CARD_FORMAT_HINT;
        break;
    case LIST_NO_MEMORY:
        first = TEXT_CARD_BAD;
        second = TEXT_OUTPUT_FAILED_HINT;
        break;
    case LIST_READY:
        first = TEXT_CARD_EMPTY;
        second = s_list.root ? TEXT_CARD_EMPTY_HINT : TEXT_CARD_FOLDER_HINT;
        color = COL_TEXT;
        break;
    default:
        first = TEXT_CARD_READING;
        color = COL_TEXT;
        break;
    }
    const char *title = first == TEXT_CARD_READING && s_reading_ms ? "" : text(first), *hint = second == TEXT_CARD_READING ? "" : text(second);
    if (ui_changed(CARD_MESSAGE, title, hint, color))
        view_message(title, color, hint);
}

static int rows_left(void)
{
    return s_list.state == LIST_READY ? s_list.count - s_list.first : 0;
}

static void draw_rows(void)
{
    const int rows = rows_left();
    for (int row = 0; rows > 0 && row < PLAYER_ROWS; row++)
    {
        player_row_t r;
        player_get_row(row, &r);
        const bool folder = r.name[0] && r.folder;
        const int16_t y = (int16_t)(LIST_TOP + ROW_H * row), w = folder ? PLAY_X : UI_SIDE_X;
        const rect_t touch = { 0, y, w, ROW_H }, play = { w, y, (int16_t)(UI_SIDE_X - w), ROW_H };
        if (!row_changed(row, &r))
            continue;
        ui_key(row, row < rows ? &touch : NULL, draw_row);
        ui_key(CARD_PLAY + row, folder ? &play : NULL, draw_play);
    }
    if (rows == 0)
        show_message();
    ui_arrows(LIST_TOP, rows > 0 && s_list.first > 0, rows > PLAYER_ROWS);
}

// Draws what has changed. Rows and message have different keys, a change between them needs a new picture.
static void card_show(void)
{
    s_generation = player_generation();
    player_get_list(&s_list);
    if (s_listed != (rows_left() > 0))
        ui_clear();
    s_listed = rows_left() > 0;
    draw_header();
    draw_rows();
}

static void card_draw(void)
{
    ui_clear();
    card_show();
}

static void card_enter(void)
{
    s_reading_ms = now_ms();
    app_browse(true);
}

static void card_leave(void)
{
    app_browse(false);
}

static void play_folder(int row)
{
    if (app_play_folder(row))
        ui_show(PAGE_RADIO);
}

static void card_hold(int key)
{
    if (key >= 0 && key < PLAYER_ROWS)
        play_folder(key);
}

static void card_tap(int key)
{
    if (key >= CARD_PLAY)
    {
        play_folder(key - CARD_PLAY);
        return;
    }
    switch (key)
    {
    case KEY_UP: player_turn(-1); break;
    case KEY_DOWN: player_turn(1); break;
    case CARD_PARENT: player_leave_folder(); break;
    case CARD_SLIDERS: ui_show(PAGE_MENU); break;
    default:
        if (app_pick(key))
            ui_show(PAGE_RADIO);
        break;
    }
}

static void card_tick(void)
{
    // A station has been selected elsewhere
    if (!app_browsing())
    {
        ui_show(PAGE_RADIO);
        return;
    }
    if (ui_pressing())
        return;
    const bool slow = s_reading_ms && s_list.state == LIST_READING && now_ms() - s_reading_ms >= PATIENCE_MS;
    if (slow)
        s_reading_ms = 0;
    if (slow || s_generation != player_generation())
        card_show();
}

const ui_page_t g_view_card = { .name = "sd-karte", .parent = PAGE_RADIO, .enter = card_enter, .draw = card_draw, .leave = card_leave, .tap = card_tap, .hold = card_hold, .tick = card_tick };
