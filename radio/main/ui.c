// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "app.h"
#include "gfx.h"
#include "lcd.h"
#include "pages.h"
#include "settings.h"
#include "touch.h"
#include "ui.h"

#define POLL_MS      20   ///< time between two touch measurements
#define STABLE_POLLS 2    ///< this many identical results are needed for arrival and departure of the finger
#define SIM_POLLS    12   ///< duration of a simulated touch in measurements
#define QUEUE_LEN    8    ///< waiting requests from other tasks
#define STACK_SIZE   5120 ///< stack of the controller task
#define TASK_PRIO    5    ///< priority of the controller task
#define TASK_CORE    1    ///< the radio stacks run on core 0

#define HOLD_US     600000      ///< a key pressed for this long is held
#define KEYS_MAX    16          ///< highest number of keys in one picture
#define SLIDE_MAX   16          ///< a pressed key is released once the finger is this many pixels outside of it
#define SLIDE_POLLS 3           ///< and stays there for this many measurements. Single wrong positions occur while the finger is leaving
#define FNV_START   2166136261u ///< start value of the checksum
#define FNV_PRIME   16777619u   ///< factor of the checksum
#define TITLE_BASE  29          ///< baseline of the texts in the yellow header
#define TITLE_GAP   8           ///< distance between the title and the note behind it

/**
 * @brief A request from another task
 */
typedef struct
{
    ui_fn_t fn; ///< function to be executed
    int a;      ///< first argument
    int b;      ///< second argument
} request_t;

static const char *TAG = "ui";
static QueueHandle_t s_queue;
static ui_page_id_t s_page = PAGE_RADIO;
static touch_sample_t s_sample; ///< last measurement of the touch
static bool s_down;             ///< the finger is on the glass
static int s_x, s_y;            ///< last position in pixels

static struct
{
    bool active; ///< true until the simulated touch has been evaluated completely
    bool raw;    ///< x and y are raw values
    int polls;   ///< remaining measurements with contact
    int x;       ///< horizontal position or raw value of the X plate
    int y;       ///< vertical position or raw value of the Y plate
} s_sim;

// ===================================================================
// Keys
// ===================================================================

/**
 * @brief A key in the current picture
 */
typedef struct
{
    int id;         ///< identifier given by the page
    rect_t touch;   ///< area that reacts to the finger, without a width for a key without a function
    ui_draw_t draw; ///< draws the key
} entry_t;

static entry_t s_keys[KEYS_MAX]; ///< keys of the current picture
static int s_nkeys;
static int s_pressed = -1;         ///< index of the key being pressed, -1 for none
static int s_pressed_x;            ///< column at which the finger arrived on it, remains after the release
static int64_t s_hold_at;          ///< time from which this key counts as held, 0 once the page has been told
static int s_released = -1;        ///< index of the key that has just been released and still looks pressed, -1 for none
static uint32_t s_shown[UI_AREAS]; ///< checksum of the content of each area, 0 for none

static bool inside(const rect_t *r, int margin, int x, int y)
{
    return x >= r->x - margin && x < r->x + r->w + margin && y >= r->y - margin && y < r->y + r->h + margin;
}

static void draw_key(int index)
{
    if (index == s_released)
        s_released = -1;
    s_keys[index].draw(s_keys[index].id, index == s_pressed);
}

static int find_key(int id)
{
    int i = 0;
    while (i < s_nkeys && s_keys[i].id != id)
        i++;
    return i;
}

void ui_clear(void)
{
    s_nkeys = 0;
    s_pressed = -1;
    s_released = -1;
    memset(s_shown, 0, sizeof s_shown);
}

bool ui_changed(int area, const char *a, const char *b, int number)
{
    // FNV-1a, the terminators are included so that both texts stay apart
    uint32_t h = (FNV_START ^ (uint32_t)number) * FNV_PRIME;
    const char *const texts[] = { a, b };
    for (int i = 0; i < 2; i++)
    {
        const char *p = texts[i];
        do
        {
            h = (h ^ (uint8_t)*p) * FNV_PRIME;
        } while (*p++);
    }
    if (h == 0)
        h = 1;
    if (s_shown[area] == h)
        return false;
    s_shown[area] = h;
    return true;
}

void ui_key(int key, const rect_t *touch, ui_draw_t draw)
{
    const int i = find_key(key);
    if (i == KEYS_MAX)
    {
        ESP_LOGE(TAG, "Zu viele Tasten, %d fehlt", key);
        return;
    }
    if (i == s_nkeys)
        s_nkeys++;
    s_keys[i] = (entry_t){ .id = key, .touch = touch ? *touch : (rect_t){ 0 }, .draw = draw };
    draw_key(i);
}

void ui_key_redraw(int key)
{
    const int i = find_key(key);
    if (i < s_nkeys)
        draw_key(i);
}

bool ui_pressing(void)
{
    return s_pressed >= 0;
}

int ui_touch_x(void)
{
    return s_pressed_x;
}

static void press_key(int x, int y)
{
    for (int i = 0; i < s_nkeys; i++)
    {
        if (inside(&s_keys[i].touch, 0, x, y))
        {
            s_pressed = i;
            s_pressed_x = x;
            s_hold_at = esp_timer_get_time() + HOLD_US;
            draw_key(i);
            return;
        }
    }
}

// Ends the press, show_released() must follow. Returns false if no key is pressed.
static bool release_key(int *id)
{
    if (s_pressed < 0)
        return false;
    *id = s_keys[s_pressed].id;
    s_released = s_pressed;
    s_pressed = -1;
    return true;
}

// Shows the released key normally again, unless it or a new picture has been drawn since then.
static void show_released(void)
{
    if (s_released >= 0)
        draw_key(s_released);
}

static int s_slides;        ///< measurements in a row outside of the pressed key
static unsigned s_outliers; ///< measurements outside of it that were followed by one inside or by the departure of the finger

static void end_slide(void)
{
    s_outliers += (unsigned)s_slides;
    s_slides = 0;
}

static void check_slide(int x, int y)
{
    int id;
    if (s_pressed < 0)
        return;
    if (inside(&s_keys[s_pressed].touch, SLIDE_MAX, x, y))
    {
        end_slide();
        return;
    }
    if (++s_slides < SLIDE_POLLS)
        return;
    s_slides = 0;
    if (release_key(&id))
    {
        show_released();
        ESP_LOGI(TAG, "Taste %d verlassen, Finger bei %d, %d", id, x, y);
    }
}

// Tells the page once that the pressed key is being held.
static void check_hold(const ui_page_t *page)
{
    if (s_pressed < 0 || s_hold_at == 0 || esp_timer_get_time() < s_hold_at)
        return;
    s_hold_at = 0;
    if (page->hold)
        page->hold(s_keys[s_pressed].id);
}

unsigned ui_touch_outliers(void)
{
    return s_outliers;
}

// ===================================================================
// Building blocks
// ===================================================================

static struct
{
    int top;   ///< top edge of the column
    bool up;   ///< there is something more above
    bool down; ///< there is something more below
} s_arrows;

void ui_icon(const rect_t *r, const char *icon, uint16_t fg, uint16_t bg, bool pressed)
{
    gfx_icon(r->x, r->y, r->w, r->h, &font_icons, pressed ? COL_BG : fg, pressed ? COL_TEXT : bg, icon);
}

static void draw_close(int key, bool pressed)
{
    const rect_t r = { UI_SIDE_X, 0, UI_SIDE_W, UI_HEADER_H };
    ui_icon(&r, ICON_CLOSE, COL_BAR_TEXT, COL_BAR, pressed);
}

void ui_title(const char *title, const char *note, int right)
{
    int x = UI_PAD;
    gfx_fill(0, 0, x, UI_HEADER_H, COL_BAR);
    if (note[0])
    {
        const int w = gfx_text_width(&font_19b, title) + TITLE_GAP;
        gfx_text(x, 0, w, UI_HEADER_H, TITLE_BASE, &font_19b, COL_BAR_TEXT, COL_BAR, ALIGN_LEFT, title);
        x += w;
        title = note;
    }
    gfx_text(x, 0, right - 1 - x, UI_HEADER_H, TITLE_BASE, note[0] ? &font_12 : &font_19b, COL_BAR_TEXT, COL_BAR, ALIGN_LEFT, title);
}

void ui_header(const char *title, const char *note, int right)
{
    static const rect_t close = { UI_SIDE_X, 0, UI_SIDE_W, UI_HEADER_H };
    ui_clear();
    ui_title(title, note, right);
    gfx_fill(right - 1, 0, 1, UI_HEADER_H, COL_BG);
    ui_key(KEY_CLOSE, &close, draw_close);
}

void ui_gaps(const rect_t *gaps, int count)
{
    for (int i = 0; i < count; i++)
        gfx_fill(gaps[i].x, gaps[i].y, gaps[i].w, gaps[i].h, COL_BG);
}

static rect_t arrow_rect(int key)
{
    const int h = (LCD_HEIGHT - s_arrows.top - 2) / 2;
    return (rect_t){ UI_SIDE_X, (int16_t)(key == KEY_UP ? s_arrows.top : LCD_HEIGHT - h), UI_SIDE_W, (int16_t)h };
}

static void draw_arrow(int key, bool pressed)
{
    const rect_t r = arrow_rect(key);
    const bool more = key == KEY_UP ? s_arrows.up : s_arrows.down;
    ui_icon(&r, key == KEY_UP ? ICON_UP : ICON_DOWN, more ? COL_KEY_TEXT : COL_OFF, COL_KEY, pressed);
}

void ui_arrows(int top, bool up, bool down)
{
    const bool all = find_key(KEY_UP) == s_nkeys, up_changed = all || s_arrows.up != up, down_changed = all || s_arrows.down != down;
    s_arrows.top = top;
    s_arrows.up = up;
    s_arrows.down = down;
    const rect_t upper = arrow_rect(KEY_UP), lower = arrow_rect(KEY_DOWN);
    if (up_changed)
        ui_key(KEY_UP, up ? &upper : NULL, draw_arrow);
    if (all)
        gfx_fill(UI_SIDE_X, upper.y + upper.h, UI_SIDE_W, lower.y - upper.y - upper.h, COL_BG);
    if (down_changed)
        ui_key(KEY_DOWN, down ? &lower : NULL, draw_arrow);
}

// ===================================================================
// Change of pages
// ===================================================================

ui_page_id_t ui_current(void)
{
    return s_page;
}

void ui_redraw(void)
{
    pages_get(s_page)->draw();
}

void ui_show(ui_page_id_t page)
{
    if (pages_get(s_page)->leave)
        pages_get(s_page)->leave();
    s_page = page;
    if (pages_get(page)->enter)
        pages_get(page)->enter();
    ui_redraw();
    ESP_LOGI(TAG, "Seite %s", pages_get(page)->name);
}

void ui_rotate(void)
{
    settings_set_rotated(!settings_rotated());
    lcd_apply_colors();
    ui_redraw();
}

// ===================================================================
// Controller task
// ===================================================================

static void simulate(bool raw, int x, int y)
{
    s_sim.active = true;
    s_sim.raw = raw;
    s_sim.polls = SIM_POLLS;
    s_sim.x = x;
    s_sim.y = y;
}

void ui_simulate_tap(int x, int y)
{
    simulate(false, x, y);
}

void ui_simulate_raw(int raw_x, int raw_y)
{
    simulate(true, raw_x, raw_y);
}

// Supplies the next measurement, from the simulation if one is running. Returns true if the glass is touched.
static bool next_sample(int *x, int *y)
{
    if (s_sim.polls > 0)
    {
        s_sim.polls--;
        s_sample = (touch_sample_t){ .z1 = TOUCH_RAW_MAX / 2, .z2 = TOUCH_RAW_MAX / 2, .pressure = TOUCH_RAW_MAX, .pressed = true };
        if (!s_sim.raw)
        {
            *x = s_sim.x;
            *y = s_sim.y;
            return true;
        }
        s_sample.x = (uint16_t)s_sim.x;
        s_sample.y = (uint16_t)s_sim.y;
    }
    else
    {
        touch_read(&s_sample);
    }
    if (s_sample.pressed)
        touch_map(&s_sample, x, y);
    return s_sample.pressed;
}

const touch_sample_t *ui_touch_sample(void)
{
    return &s_sample;
}

static void dispatch(touch_phase_t phase)
{
    const ui_page_t *page = pages_get(s_page);
    int key;
    if (phase == PHASE_DOWN)
        press_key(s_x, s_y);
    else if (phase == PHASE_MOVE)
        check_slide(s_x, s_y);
    if (phase != PHASE_MOVE)
        end_slide();
    const bool tapped = phase == PHASE_UP && release_key(&key);
    if (page->touch)
        page->touch(phase);
    if (phase == PHASE_MOVE)
        check_hold(page);
    if (!tapped)
        return;
    if (key == KEY_CLOSE)
        ui_show(page->parent);
    else if (page->tap)
        page->tap(key);
    show_released();
}

static void poll_touch(void)
{
    static int count; // identical results that contradict the current state
    static ui_page_id_t page_at_down;
    int x = s_x, y = s_y;
    bool pressed = next_sample(&x, &y);
    count = pressed == s_down ? 0 : count + 1;
    if (count >= STABLE_POLLS)
    {
        count = 0;
        s_down = pressed;
        if (pressed)
        {
            s_x = x;
            s_y = y;
            page_at_down = s_page;
            dispatch(PHASE_DOWN);
        }
        else
        {
            s_sim.active = false;
            if (s_page == page_at_down)
            {
                dispatch(PHASE_UP);
            }
        }
    }
    else if (s_down && pressed)
    {
        s_x = x;
        s_y = y;
        // The finger is still on the glass from the previous page, it must leave before the new one reacts
        if (s_page == page_at_down)
        {
            dispatch(PHASE_MOVE);
        }
    }
}

static void ui_task(void *arg)
{
    ui_show(pages_first());
    for (;;)
    {
        request_t r;
        if (s_sim.active)
            vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        else if (xQueueReceive(s_queue, &r, pdMS_TO_TICKS(POLL_MS)) == pdTRUE)
            r.fn(r.a, r.b);
        poll_touch();
        app_tick();
        if (pages_get(s_page)->tick)
            pages_get(s_page)->tick();
    }
}

bool ui_post(ui_fn_t fn, int a, int b)
{
    const request_t r = { .fn = fn, .a = a, .b = b };
    return s_queue && xQueueSend(s_queue, &r, 0) == pdTRUE;
}

void ui_start(void)
{
    s_queue = xQueueCreate(QUEUE_LEN, sizeof(request_t));
    if (!s_queue || xTaskCreatePinnedToCore(ui_task, "ui", STACK_SIZE, NULL, TASK_PRIO, NULL, TASK_CORE) != pdPASS)
        ESP_LOGE(TAG, "Steuerung nicht gestartet, zu wenig Speicher");
}
