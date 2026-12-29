// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <stdint.h>
#include "gfx.h"
#include "touch.h"

// User interface and controller. A single task draws, reads the touch and changes the state. All other tasks hand their requests to it with ui_post().

// Colours
#define COL_BG       RGB(0x0B, 0x0E, 0x11) ///< background
#define COL_BAR      RGB(0xF2, 0xC2, 0x30) ///< yellow header, selected row, warnings
#define COL_BAR_TEXT RGB(0x1A, 0x15, 0x00) ///< text on COL_BAR
#define COL_TEXT     RGB(0xF4, 0xF7, 0xF9) ///< main text, area of a pressed key
#define COL_KEY_TEXT RGB(0xE8, 0xEE, 0xF2) ///< text and icons on keys and in lists
#define COL_CYAN     RGB(0x6F, 0xD0, 0xDE) ///< secondary text
#define COL_GREY     RGB(0x8A, 0x98, 0xA3) ///< labels and notes
#define COL_KEY      RGB(0x17, 0x1C, 0x21) ///< area of a key
#define COL_LINE     RGB(0x1E, 0x25, 0x2B) ///< line between two rows
#define COL_TRACK    RGB(0x26, 0x2E, 0x35) ///< empty part of a bar
#define COL_UNLIT    RGB(0x20, 0x27, 0x2D) ///< segment of the level meter that is off
#define COL_OFF      RGB(0x4A, 0x55, 0x5F) ///< key or symbol without a function at the moment

#define UI_AREAS    14  ///< areas per page for ui_changed()
#define UI_PAD      10  ///< distance between text and edge
#define UI_HEADER_H 44  ///< height of the yellow header, the pages use the area below
#define UI_SIDE_X   268 ///< left edge of the column with the closing key and the arrows
#define UI_SIDE_W   52  ///< width of this column

/**
 * @brief A rectangle on the display
 */
typedef struct
{
    int16_t x; ///< left edge
    int16_t y; ///< top edge
    int16_t w; ///< width
    int16_t h; ///< height
} rect_t;

/**
 * @brief Section of a touch
 */
typedef enum
{
    PHASE_DOWN, ///< the finger has just arrived
    PHASE_MOVE, ///< the finger is still on the glass, comes with every measurement
    PHASE_UP    ///< the finger has left
} touch_phase_t;

/**
 * @brief Pages
 */
typedef enum
{
    PAGE_RADIO,      ///< main view
    PAGE_STATIONS,   ///< station list
    PAGE_MENU,       ///< menu
    PAGE_OUTPUT,     ///< selection of the output
    PAGE_BLUETOOTH,  ///< state of the Bluetooth device
    PAGE_DEVICES,    ///< search for Bluetooth devices
    PAGE_FORGET,     ///< question whether the Bluetooth device is to be forgotten
    PAGE_WIFI,       ///< state of the Wi-Fi
    PAGE_SETUP,      ///< setup of the Wi-Fi
    PAGE_SETTINGS,   ///< settings
    PAGE_LANGUAGE,   ///< selection of the language
    PAGE_ZONE,       ///< selection of the time zone
    PAGE_BRIGHTNESS, ///< brightness of the display
    PAGE_INFO,       ///< version, connections and SD card
    PAGE_CALIBRATE,  ///< calibration of the touch
    PAGE_CARD,       ///< folders and titles of the SD card
    PAGE_COUNT       ///< number of pages
} ui_page_id_t;

/**
 * @brief A page of the user interface
 *
 * All functions run in the controller task and must not block for long. Unused functions are NULL, only `draw` is required.
 */
typedef struct
{
    const char *name;                   ///< name for the console
    ui_page_id_t parent;                ///< page behind the closing key
    void (*enter)(void);                ///< called before the page is drawn for the first time
    void (*draw)(void);                 ///< draws the whole page, also after a change of language or rotation. Must begin with ui_clear() or ui_header() and transfer every pixel exactly once
    void (*leave)(void);                ///< called before another page is drawn
    void (*tap)(int key);               ///< a key has been pressed and released
    void (*hold)(int key);              ///< a key has been pressed for about 0.6 s and the finger is still on it, comes once per touch. If it shows another page, the release has no effect, otherwise `tap` follows
    void (*touch)(touch_phase_t phase); ///< every touch, for pages that evaluate the measurements themselves
    void (*tick)(void);                 ///< called about every 20 ms, draws only what has changed
} ui_page_t;

/**
 * @brief Keys that several pages use. The keys of a page itself count from 0
 */
enum
{
    KEY_CLOSE = -1, ///< leads to the parent page, the page does not learn about it
    KEY_UP = -2,    ///< arrow of ui_arrows()
    KEY_DOWN = -3   ///< arrow of ui_arrows()
};

/**
 * @brief Draws a key
 * @param key Identifier passed to ui_key()
 * @param pressed true while the finger is on it, it is then shown dark on COL_TEXT
 */
typedef void (*ui_draw_t)(int key, bool pressed);

/**
 * @brief Function that is executed in the controller task
 */
typedef void (*ui_fn_t)(int a, int b);

/**
 * @brief Starts the controller task and shows the first page
 *
 * Needs lcd_init(), touch_init() and app_init().
 */
void ui_start(void);

/**
 * @brief Has a function executed in the controller task
 * @param fn Function
 * @param a First argument
 * @param b Second argument
 * @return false if the queue is full, the function is then not executed
 *
 * Returns immediately and may be called from any task.
 */
bool ui_post(ui_fn_t fn, int a, int b);

// The following functions may only be called from the controller task

/**
 * @brief Switches to a page
 */
void ui_show(ui_page_id_t page);

/**
 * @brief Draws the current page again
 */
void ui_redraw(void);

/**
 * @brief Returns the page shown at the moment
 */
ui_page_id_t ui_current(void);

/**
 * @brief Rotates the picture by 180 degrees, stores the new position and draws the current page again
 */
void ui_rotate(void);

/**
 * @brief Returns the last measurement of the touch
 */
const touch_sample_t *ui_touch_sample(void);

/**
 * @brief Returns how many single measurements far away from the pressed key have been ignored
 */
unsigned ui_touch_outliers(void);

/**
 * @brief Simulates a short touch at a position of the picture
 *
 * Passes through the same evaluation as a real touch. Further functions from ui_post() wait until it has ended.
 */
void ui_simulate_tap(int x, int y);

/**
 * @brief Simulates a short touch with raw values of the touch controller
 */
void ui_simulate_raw(int raw_x, int raw_y);

/**
 * @brief Begins a new picture: forgets all keys and the content of all areas, draws nothing
 */
void ui_clear(void);

/**
 * @brief Returns whether an area of the page has to be drawn, and remembers its content as drawn
 * @param area Number of the area from 0 to `UI_AREAS` - 1, given by the page
 * @param a First text of the content, "" for none
 * @param b Second text of the content, "" for none
 * @param number Everything else the picture of the area depends on
 * @return false if the area already shows this content
 */
bool ui_changed(int area, const char *a, const char *b, int number);

/**
 * @brief Begins a new picture with a yellow header and the closing key. The page fills the whole area below
 * @param title Title
 * @param note Small text behind the title, "" for none
 * @param right Left edge of the keys in the header: UI_SIDE_X, or less if the page draws keys of its own between the title and the closing key
 */
void ui_header(const char *title, const char *note, int right);

/**
 * @brief Draws only the texts of the header again, with the arguments of ui_header()
 */
void ui_title(const char *title, const char *note, int right);

/**
 * @brief Fills the areas of a page that no text and no key covers with the background
 * @param gaps Areas
 * @param count Number of areas
 */
void ui_gaps(const rect_t *gaps, int count);

/**
 * @brief Adds a key to the picture and draws it. A key with the same identifier is replaced
 * @param key Identifier
 * @param touch Area that reacts to the finger, at least 44x44 pixels, may be larger than what is drawn. Where several overlap, the key added first applies. NULL for a key without a function at the moment
 * @param draw Draws the key, also when it is pressed and released
 *
 * The page receives the key with `tap` once the finger has left. The key looks pressed until then, afterwards it is drawn again unless the page has already done so. If the finger slides off the key, nothing happens.
 */
void ui_key(int key, const rect_t *touch, ui_draw_t draw);

/**
 * @brief Draws a key again after its content has changed
 */
void ui_key_redraw(int key);

/**
 * @brief Returns the column of the picture at which the finger arrived on the key that was pressed last
 */
int ui_touch_x(void);

/**
 * @brief Draws an icon in the centre of an area, dark on COL_TEXT while it is pressed
 */
void ui_icon(const rect_t *r, const char *icon, uint16_t fg, uint16_t bg, bool pressed);

/**
 * @brief Adds the column with the arrows KEY_UP and KEY_DOWN at the right edge, or draws the arrows in it that have changed
 * @param top Top edge of the column
 * @param up true if there is something more above
 * @param down true if there is something more below
 */
void ui_arrows(int top, bool up, bool down);

/**
 * @brief Returns whether a key is being pressed
 *
 * A page must not move its keys or their content during that time, the finger would otherwise reach something else.
 */
bool ui_pressing(void);

#endif // UI_H
