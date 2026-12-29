// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdlib.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "decoder.h"
#include "folder.h"
#include "player.h"
#include "sdcard.h"
#include "shuffle.h"
#include "utf8.h"

#define READ_SIZE   512  ///< bytes per access to the file, one sector goes directly into the buffer
#define SKIP_MS     2000 ///< time to read the message before the next title follows
#define RETRY_MS    2000 ///< delay between two attempts to find a card for the list
#define WAIT_MS     20   ///< step while waiting
#define LIST_CHUNK  8    ///< files and folders per step of the list and of the search for the next title while a title plays
#define LIST_BLOCK  64   ///< the same while nothing plays
#define TOUR_BLOCK  32   ///< files per step of the search for a title in the random order while the playback waits for it
#define ERRORS_MAX  3    ///< errors of the card in a row after which it counts as unreadable
#define NO_ROW      (-1) ///< no title has been picked
#define NO_POSITION (-1) ///< position in the folder is unknown
#define NO_TARGET   (-1) ///< the current title does not have to move

static const char *TAG = "player";

/**
 * @brief Requests for the list
 */
typedef enum
{
    OP_NONE,
    OP_OPEN,  ///< folder of the current title
    OP_ROOT,  ///< root of the card
    OP_ENTER, ///< folder in the row s_op_row
    OP_PARENT ///< folder above
} list_op_t;

/**
 * @brief Passes through the folder of the list
 */
typedef enum
{
    PASS_NONE,
    PASS_LOCATE, ///< finds the position of the anchor
    PASS_FILL    ///< fills the rows
} list_pass_t;

/**
 * @brief Search for a title in the random order
 */
typedef enum
{
    AHEAD_NOTHING,  ///< has not begun
    AHEAD_SEARCHES, ///< goes on
    AHEAD_FOUND,    ///< the tour has stopped at the title
    AHEAD_END,      ///< there is no such title
    AHEAD_FAILED    ///< error of the card
} ahead_t;

/**
 * @brief Count of the titles in the folder of the current title
 */
typedef enum
{
    TALLY_NOTHING, ///< has not begun
    TALLY_COUNTS,  ///< goes on
    TALLY_DONE     ///< the result has been published, or the card did not allow one
} tally_t;

/**
 * @brief Everything that is only needed while the card is mounted
 */
typedef struct
{
    FATFS fs; ///< file system
    FIL file; ///< file of the current title

    union
    {
        folder_walk_t walk; ///< search for the next title in the order of the names and count of the titles in a folder, only used by way of use_walk()
        folder_tour_t tour; ///< search for a title in the random order
    };

    ahead_t ahead;                      ///< state of the search in `tour`
    int steps;                          ///< distance of the title it looks for
    int goal;                           ///< number of this title, `SHUFFLE_NONE` as long as it cannot be known
    int left;                           ///< steps beyond the last or first title
    shuffle_place_t place;              ///< place of the title in the order
    folder_scan_t scan;                 ///< pass for the list
    entry_t title;                      ///< current title, `name` is empty while it is unknown
    entry_t anchor;                     ///< entry around which the list is filled
    char list[FOLDER_PATH_SIZE];        ///< path of the listed folder
    entry_t rows[PLAYER_ROWS];          ///< entries of the list
    player_row_t shown[PLAYER_ROWS];    ///< the same for the display, protected by s_lock
    char folder[PLAYER_FOLDER_SIZE];    ///< name of the listed folder, protected by s_lock
    _Alignas(4) uint8_t buf[READ_SIZE]; ///< data on the way to the decoder
} card_t;

static SemaphoreHandle_t s_lock; ///< protects everything that both tasks use
static void (*s_wake)(void);
_Static_assert(sizeof(void *) > 4 || sizeof(folder_tour_t) <= sizeof(folder_walk_t), "on the ESP32, the search in the random order needs no memory of its own");

static card_t *s_card; ///< the card is mounted, is only changed by the network task under s_lock

static RTC_SLOW_ATTR char s_path[FOLDER_PATH_SIZE]; ///< path of the current title, "" for none. Only for the network task. In RTC memory, where one access takes about 0.7 µs
static tags_t s_tags;                               ///< information about the current title
static volatile size_t s_limit;                     ///< length of the beginning of s_path that names the folder in which the playback stays, 0 for the whole card
static bool s_unlimited;                            ///< the random order has been switched on since the folder was picked, protected by s_lock

// Requests of the controller task
static volatile bool s_browse;       ///< the list is shown
static list_op_t s_op;               ///< request for the list
static int s_op_row;                 ///< row for OP_ENTER
static int s_pages;                  ///< pages by which the list still has to move
static bool s_busy;                  ///< the rows are about to change
static volatile int s_pick = NO_ROW; ///< row of the title or folder that has been picked to be played
static volatile int s_steps;         ///< titles by which the selection still has to move
static int s_target = NO_TARGET;     ///< moment in seconds to which the current title still has to move, protected by s_lock
static volatile bool s_shuffle;      ///< random order
static volatile uint32_t s_retry_ms; ///< earliest time for the next attempt to find a card for the list
static volatile int s_list_errors;   ///< errors in a row while reading the list

// State for the controller task
static volatile unsigned s_generation;
static player_list_state_t s_list_state;
static bool s_root;                ///< the root of the card is listed
static int s_first;                ///< position of the first row
static int s_count;                ///< entries in the listed folder
static int s_chosen = NO_POSITION; ///< position of the current title
static bool s_any;                 ///< there is a current title
static volatile int s_seconds;     ///< time played
static uint32_t s_length;          ///< length of the current title in milliseconds, 0 if unknown
static bool s_leaves;              ///< the next title is being loaded, everything here still belongs to the previous one
static int s_number;               ///< place of the current title among s_among, 0 if unknown
static int s_among;                ///< titles in its folder or in the random order
static bool s_place_shuffled;      ///< both belong to the random order
static player_message_t s_message; ///< latest message
static uint32_t s_message_id;      ///< request it belongs to

// State of the network task
static list_pass_t s_pass;
static int s_next_first;  ///< position of the first row after the pass
static bool s_open;       ///< the file of the current title is open
static bool s_loaded;     ///< the values below belong to it
static bool s_playable;   ///< it contains sound
static bool s_damaged;    ///< the latest error occurred while reading it
static bool s_shuffled;   ///< the latest title was selected with this value of s_shuffle
static bool s_over;       ///< the folder in which the playback stays is over
static bool s_empty;      ///< the folder picked last contains no title, this has not been reported yet
static tally_t s_tally;   ///< count of the titles in the folder of the current title
static uint32_t s_mark;   ///< card to which the random order belongs
static int s_dir = 1;     ///< direction of the latest selection, after a title that cannot be played it continues that way
static FSIZE_t s_size;    ///< size of the file
static FSIZE_t s_start;   ///< beginning of the sound
static FSIZE_t s_pos;     ///< position from which the title continues
static uint32_t s_base;   ///< stereo pairs played before the latest start
static uint32_t s_played; ///< value of played() at the latest start

static void lock(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(s_lock);
}

// Publishes which title of how many the current one is, 0 as long as it is unknown.
static void set_place(int number, int among)
{
    lock();
    s_number = number;
    s_among = among;
    s_place_shuffled = s_shuffled;
    unlock();
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

// Returns whether the card can be read, but does not contain what was looked for.
static bool missing(FRESULT r)
{
    return r == FR_NO_FILE || r == FR_NO_PATH || r == FR_INVALID_NAME;
}

// ===================================================================
// Mounting the card
// ===================================================================

// Hands a request for the list over to the network task, or removes it with OP_NONE. s_lock must be taken.
static void request_list(list_op_t op, player_list_state_t state)
{
    s_op = op;
    s_pages = 0;
    s_busy = op != OP_NONE;
    if (s_list_state != state)
        s_generation++;
    s_list_state = state;
}

static void close_file(void)
{
    if (s_open)
        f_close(&s_card->file);
    s_open = false;
}

static void close_card(void)
{
    card_t *c = s_card;
    if (!c)
        return;
    close_file();
    sdcard_close();
    lock();
    s_card = NULL;
    request_list(OP_NONE, LIST_READING);
    unlock();
    s_pass = PASS_NONE;
    if (s_tally == TALLY_COUNTS)
        s_tally = TALLY_NOTHING;
    free(c);
}

static player_message_t open_card(void)
{
    if (s_card)
        return PLAYER_OK;
    // The SPI driver would otherwise need a buffer of its own for every sector
    card_t *c = heap_caps_calloc(1, sizeof *c, MALLOC_CAP_DMA);
    if (!c)
    {
        ESP_LOGE(TAG, "kein Speicher für die Karte");
        return PLAYER_NO_MEMORY;
    }
    const sd_state_t state = sdcard_open(&c->fs);
    if (state != SD_READABLE)
    {
        free(c);
        return state == SD_UNREADABLE ? PLAYER_UNREADABLE : PLAYER_NO_CARD;
    }
    lock();
    s_card = c;
    if (s_list_errors >= ERRORS_MAX)
        request_list(OP_NONE, LIST_UNREADABLE);
    else
        request_list(s_list_errors ? OP_ROOT : OP_OPEN, LIST_READING);
    unlock();
    if (sdcard_mark() != s_mark)
    {
        s_mark = sdcard_mark();
        shuffle_begin(esp_random(), sdcard_titles(), s_path[0]);
        s_tally = TALLY_NOTHING;
        set_place(0, 0);
    }
    return PLAYER_OK;
}

// ===================================================================
// List of a folder
// ===================================================================

// Returns whether an entry of the listed folder is the current title or contains it.
static bool is_current(const entry_t *e)
{
    const size_t len = strlen(s_card->list);
    const char *part = e->id[0] ? e->id : e->name;
    const size_t n = strlen(part);
    if (!s_path[0] || n == 0 || strncmp(s_path, s_card->list, len) != 0 || s_path[len] != '/' || strncmp(s_path + len + 1, part, n) != 0)
        return false;
    const char end = s_path[len + 1 + n];
    return end == 0 || end == '/';
}

// Reads the entry of the listed folder that is the current title or contains it. Its name is empty if there is none.
static FRESULT current_entry(entry_t *e)
{
    const size_t len = strlen(s_card->list);
    e->name[0] = 0;
    if (!s_path[0] || strncmp(s_path, s_card->list, len) != 0 || s_path[len] != '/')
        return FR_OK;
    char *end = strchr(s_path + len + 1, '/');
    if (end)
        *end = 0;
    const FRESULT r = folder_entry(&s_card->scan, s_path, e);
    if (end)
        *end = '/';
    return missing(r) ? FR_OK : r;
}

static void show_row(player_row_t *row, entry_t *e)
{
    int digits = 0;
    memset(row, 0, sizeof *row);
    row->number = -1;
    if (!e->name[0])
        return;
    row->folder = e->folder;
    row->chosen = is_current(e);
    size_t skip = 0;
    char *ending = e->folder ? NULL : strrchr(e->name, '.');
    if (ending)
    {
        *ending = 0;
        skip = tags_number(e->name, &digits);
        if (digits > 0)
            row->number = atoi(e->name);
    }
    utf8_copy(row->name, sizeof row->name, e->name + skip);
    if (ending)
        *ending = '.';
}

// Hands the rows over to the controller task. keep: the position of the current title is still known if it is not among them.
static void publish(bool keep)
{
    card_t *c = s_card;
    lock();
    if (!keep)
        s_chosen = NO_POSITION;
    for (int i = 0; i < PLAYER_ROWS; i++)
    {
        show_row(&c->shown[i], &c->rows[i]);
        if (c->shown[i].chosen)
            s_chosen = s_first + i;
    }
    s_root = !s_card->list[0];
    s_list_state = LIST_READY;
    s_busy = s_op != OP_NONE || s_pages != 0;
    s_generation++;
    unlock();
}

// Marks the current title in the list after it has changed.
static void mark_current(void)
{
    if (s_pass == PASS_NONE && s_list_state == LIST_READY)
        publish(false);
}

static FRESULT begin_pass(list_pass_t pass, const entry_t *anchor, int before, entry_t *after, int n_after)
{
    folder_scan_t *s = &s_card->scan;
    s->filter = FOLDER_ALL;
    s->anchor = anchor;
    s->before = s_card->rows;
    s->n_before = before;
    s->after = after;
    s->n_after = n_after;
    s_pass = pass;
    return folder_open(s, s_card->list);
}

static int clamp_first(int first, int count)
{
    if (first > count - PLAYER_ROWS)
        first = count - PLAYER_ROWS;
    return first < 0 ? 0 : first;
}

// Fills the rows around the anchor, whose position is known.
static FRESULT fill_around(int position, int count)
{
    card_t *c = s_card;
    s_next_first = clamp_first(position - PLAYER_ROWS / 2, count);
    const int before = position - s_next_first;
    const int rows = count - s_next_first < PLAYER_ROWS ? count - s_next_first : PLAYER_ROWS;
    memset(c->rows, 0, sizeof c->rows);
    c->rows[before] = c->anchor;
    return begin_pass(PASS_FILL, &c->anchor, before, c->rows + before + 1, rows - before - 1);
}

static FRESULT fill_from_top(void)
{
    s_next_first = 0;
    return begin_pass(PASS_FILL, NULL, 0, s_card->rows, PLAYER_ROWS);
}

static FRESULT turn_page(int dir)
{
    card_t *c = s_card;
    s_next_first = clamp_first(s_first + dir * PLAYER_ROWS, s_count);
    const int moved = abs(s_next_first - s_first), kept = PLAYER_ROWS - moved;
    if (moved == 0)
        return FR_OK;
    // The rows that remain on the display move, the pass only reads the new ones
    if (dir > 0)
    {
        c->anchor = c->rows[PLAYER_ROWS - 1];
        memmove(c->rows, c->rows + moved, sizeof *c->rows * (size_t)kept);
        return begin_pass(PASS_FILL, &c->anchor, 0, c->rows + kept, moved);
    }
    c->anchor = c->rows[0];
    memmove(c->rows + moved, c->rows, sizeof *c->rows * (size_t)kept);
    return begin_pass(PASS_FILL, &c->anchor, moved, NULL, 0);
}

// Changes to another folder and begins to read it.
static FRESULT change_folder(list_op_t op, int row)
{
    card_t *c = s_card;
    entry_t *anchor = &c->anchor;
    FRESULT r = FR_OK;
    anchor->name[0] = 0;
    if (op == OP_ENTER && !folder_join(s_card->list, &c->rows[row]))
        return FR_OK;
    if (op == OP_ROOT)
        s_card->list[0] = 0;
    if (op == OP_OPEN && s_path[0])
    {
        strcpy(s_card->list, s_path);
        folder_parent(s_card->list);
    }
    if (op == OP_PARENT && s_card->list[0])
    {
        r = folder_entry(&c->scan, s_card->list, anchor);
        folder_parent(s_card->list);
    }
    else
    {
        r = current_entry(anchor);
    }
    entry_t *folder = &c->rows[0]; // the rows are filled anew anyway
    folder->name[0] = 0;
    if (r == FR_OK && s_card->list[0])
        r = folder_entry(&c->scan, s_card->list, folder);
    if (r != FR_OK)
        return r;
    lock();
    utf8_copy(c->folder, sizeof c->folder, folder->name);
    s_chosen = NO_POSITION;
    unlock();
    return anchor->name[0] ? begin_pass(PASS_LOCATE, anchor, 0, NULL, 0) : fill_from_top();
}

// Takes the next request for the list and begins it. more receives whether there was one.
static FRESULT begin_request(bool *more)
{
    lock();
    const list_op_t op = s_op;
    const int row = s_op_row, dir = (s_pages > 0) - (s_pages < 0);
    s_op = OP_NONE;
    if (op != OP_NONE)
        s_pages = 0;
    else
        s_pages -= dir;
    unlock();
    *more = op != OP_NONE || dir != 0;
    const FRESULT r = op != OP_NONE ? change_folder(op, row) : dir != 0 ? turn_page(dir)
                                                                        : FR_OK;
    // The list already was where it should go
    if (r == FR_OK && s_pass == PASS_NONE && *more)
        publish(true);
    return r;
}

static FRESULT continue_pass(int entries)
{
    folder_scan_t *s = &s_card->scan;
    bool done;
    FRESULT r = folder_read(s, entries, &done);
    if (r != FR_OK || !done)
        return r;
    if (s_pass == PASS_LOCATE)
        return s->found ? fill_around(s->smaller, s->count) : fill_from_top();
    s_pass = PASS_NONE;
    lock();
    s_first = s_next_first;
    s_count = s->count;
    unlock();
    s_list_errors = 0;
    publish(true);
    return FR_OK;
}

// Works on the list for a moment. more receives whether something is left to do.
static FRESULT work_on_list(int entries, bool *more)
{
    *more = s_browse;
    if (!s_browse)
        return FR_OK;
    return s_pass == PASS_NONE ? begin_request(more) : continue_pass(entries);
}

// Decides how the list continues after an error: with the root of the card, in the end not at all.
static void list_failed(FRESULT r)
{
    ESP_LOGW(TAG, "Ordner nicht lesbar: %d", r);
    s_pass = PASS_NONE;
    lock();
    s_list_errors = s_list_errors + 1;
    if (s_list_errors < ERRORS_MAX)
        request_list(OP_ROOT, LIST_READING);
    else
        request_list(OP_NONE, LIST_UNREADABLE);
    unlock();
}

// ===================================================================
// Current title
// ===================================================================

static void forget_title(void)
{
    s_path[0] = 0;
    s_limit = 0;
    s_over = false;
    shuffle_begin(esp_random(), shuffle_titles(), false);
    set_place(0, 0);
    lock();
    s_any = false;
    unlock();
}

// Returns the search in the order of the names. The one in the random order and the count use the same memory and are lost.
static folder_walk_t *use_walk(void)
{
    s_card->ahead = AHEAD_NOTHING;
    if (s_tally == TALLY_COUNTS)
        s_tally = TALLY_NOTHING;
    return &s_card->walk;
}

// Publishes the place of the current title in the random order.
static void show_shuffled_place(void)
{
    int number = 0, among = 0;
    if (!shuffle_position(&number, &among))
        number = among = 0;
    if (number != s_number || among != s_among || !s_place_shuffled)
        set_place(number, among);
}

// Publishes everything about the current title at once. tags: NULL if it could not be read, the texts then remain.
static void show_title(const tags_t *tags, uint32_t length)
{
    lock();
    if (tags)
    {
        s_tags = *tags;
        s_any = true;
    }
    s_seconds = 0;
    s_length = length;
    s_number = s_among = 0;
    s_leaves = false;
    unlock();
    if (s_shuffled)
        show_shuffled_place();
}

// Makes another title the current one.
static void set_title(const char *path, const entry_t *e)
{
    strcpy(s_path, path);
    s_card->title = *e;
}

// Opens the file of the current title and reads what it says about itself.
static FRESULT load_title(void)
{
    card_t *c = s_card;
    folder_walk_t *w = use_walk();
    tags_t tags;
    FSIZE_t end;
    uint32_t length = 0;
    lock();
    s_target = NO_TARGET;
    s_leaves = true;
    unlock();
    close_file();
    s_loaded = s_playable = s_over = s_empty = false;
    s_tally = TALLY_NOTHING;
    s_size = s_start = s_pos = 0;
    s_base = 0;
    FRESULT r = c->title.name[0] ? FR_OK : folder_entry(&w->scan, s_path, &c->title);
    if (r == FR_OK)
        r = f_open(&c->file, s_path, FA_READ);
    s_damaged = r != FR_OK;
    if (r != FR_OK)
    {
        show_title(NULL, 0);
        return r;
    }
    s_open = true;
    s_size = f_size(&c->file);
    r = tags_read(&c->file, &tags, &end);
    if (r == FR_OK)
        r = tags_find_sound(&c->file, end, c->buf, &s_start, &s_playable);
    // The length of the information was wrong
    if (r == FR_OK && !s_playable && end > 0)
        r = tags_find_sound(&c->file, 0, c->buf, &s_start, &s_playable);
    if (r == FR_OK && s_playable)
        r = tags_length(&c->file, s_start, c->buf, &length);
    tags_complete(&tags, c->title.name);
    if (!tags.album[0])
    {
        char *slash = strrchr(s_path, '/');
        *slash = 0;
        if (folder_entry(&w->scan, s_path, &w->at) == FR_OK)
            utf8_copy(tags.album, sizeof tags.album, w->at.name);
        *slash = '/';
    }
    s_pos = s_start;
    s_loaded = r == FR_OK;
    s_damaged = !s_loaded;
    show_title(&tags, length);
    mark_current();
    return r;
}

// Opens the file of the current title at the place where it was stopped.
static FRESULT resume_title(void)
{
    card_t *c = s_card;
    if (s_open)
        return FR_OK;
    if (!s_path[0])
        return FR_NO_FILE;
    if (!s_loaded)
        return load_title();
    if (!s_playable)
        return FR_OK;
    FRESULT r = f_open(&c->file, s_path, FA_READ);
    if (r != FR_OK)
        return r;
    s_open = true;
    if (f_size(&c->file) != s_size)
        return load_title(); // another card with a file of the same name
    bool found;
    r = tags_find_sound(&c->file, s_pos, c->buf, &s_pos, &found);
    if (r == FR_OK && !found)
        s_pos = s_size;
    return r;
}

// Has the current title begin again next time.
static void rewind_title(void)
{
    close_file();
    s_pos = s_start;
    s_base = 0;
    lock();
    s_target = NO_TARGET;
    s_seconds = 0;
    unlock();
}

// Moves the current title, whose file is open, to the moment that player_seek() has asked for.
static FRESULT move_title(void)
{
    card_t *c = s_card;
    lock();
    const int target = s_target;
    s_target = NO_TARGET;
    unlock();
    if (target == NO_TARGET)
        return FR_OK;
    bool found = true;
    FRESULT r = tags_locate(&c->file, s_start, c->buf, (uint32_t)target * 1000, s_length, &s_pos);
    if (r == FR_OK)
        r = tags_find_sound(&c->file, s_pos, c->buf, &s_pos, &found);
    if (!found)
        s_pos = s_size;
    s_base = (uint32_t)target * DEC_OUT_RATE;
    s_damaged = r != FR_OK;
    return r;
}

static void drop_selection(void)
{
    lock();
    s_pick = NO_ROW;
    s_steps = 0;
    unlock();
}

// Makes the next title of a search the current one. ok receives false if there is none or if there is a new request, the selection then stays where it is.
static FRESULT take_next(folder_walk_t *w, int dir, const player_cb_t *cb, bool *ok)
{
    for (;;)
    {
        const FRESULT r = folder_step(w, dir, cb->stop, cb->ctx, ok);
        if (r != FR_OK || !*ok)
            return r;
        if (folder_join(w->path, &w->found))
        {
            set_title(w->path, &w->found);
            return load_title();
        }
        w->at = w->found; // the path of this title is too long
    }
}

// Moves the selection to the neighbouring title in the order of the names.
static FRESULT step_by_name(int dir, const player_cb_t *cb, bool *ok)
{
    folder_walk_t *w = use_walk();
    *ok = false;
    if (!s_path[0])
        return FR_NO_FILE;
    FRESULT r = FR_OK;
    w->at = s_card->title;
    if (!w->at.name[0])
        r = folder_entry(&w->scan, s_path, &w->at);
    if (r != FR_OK)
        return r;
    strcpy(w->path, s_path);
    folder_parent(w->path);
    w->root = s_limit;
    return take_next(w, dir, cb, ok);
}

// Selects the first title of the folder at w->path, in which the playback then stays. s_empty receives whether there is none.
static FRESULT begin_folder(folder_walk_t *w, const player_cb_t *cb, bool *ok)
{
    const size_t root = strlen(w->path);
    w->root = root;
    w->at.name[0] = 0;
    s_shuffled = false;
    const FRESULT r = take_next(w, 1, cb, ok);
    s_empty = r == FR_OK && !*ok && !cb->stop(cb->ctx);
    if (*ok)
    {
        s_dir = 1;
        lock();
        s_limit = s_unlimited ? 0 : root;
        unlock();
    }
    return r;
}

// Returns whether the order is random. A new pass begins with the current title after it has been switched on. After a change, the place of the title is determined anew.
static bool shuffled(void)
{
    const bool on = s_shuffle;
    if (on == s_shuffled)
        return on;
    s_shuffled = on;
    s_card->ahead = AHEAD_NOTHING;
    s_tally = TALLY_NOTHING;
    if (on)
        shuffle_begin(esp_random(), shuffle_titles(), s_path[0]);
    set_place(0, 0);
    return on;
}

// Finds out which title the search is for as soon as the number of titles and the number of the current one are known.
static FRESULT set_goal(void)
{
    card_t *c = s_card;
    if (shuffle_titles() == 0 || shuffle_current() == SHUFFLE_UNKNOWN)
        return FR_OK;
    c->goal = shuffle_look(c->steps, &c->place, &c->left);
    if (c->goal == SHUFFLE_NONE)
    {
        c->ahead = AHEAD_END;
        return FR_OK;
    }
    // The tour starts again if it has already passed the title
    return c->goal < c->tour.titles - 1 ? folder_tour_open(&c->tour) : FR_OK;
}

// Evaluates a title that the search has come across.
static FRESULT pass_title(void)
{
    card_t *c = s_card;
    const int number = c->tour.titles - 1;
    FRESULT r = FR_OK;
    if (c->goal == SHUFFLE_NONE)
    {
        if (shuffle_current() == SHUFFLE_UNKNOWN && strcmp(c->tour.path, s_path) == 0)
            shuffle_set_number(number);
        r = set_goal();
    }
    if (c->goal == number)
        c->ahead = AHEAD_FOUND;
    return r;
}

// Evaluates that the search has seen all titles of the card without coming to an end.
static FRESULT pass_end(void)
{
    card_t *c = s_card;
    const int titles = c->tour.titles;
    if (c->goal != SHUFFLE_NONE)
    {
        // There are fewer titles than expected
        c->goal = SHUFFLE_NONE;
        shuffle_begin(esp_random(), titles, s_path[0]);
    }
    else
    {
        if (shuffle_current() == SHUFFLE_UNKNOWN)
            shuffle_set_number(SHUFFLE_LOST);
        shuffle_set_titles(titles);
    }
    if (titles == 0)
        c->ahead = AHEAD_END;
    const FRESULT r = folder_tour_open(&c->tour);
    return r == FR_OK ? set_goal() : r;
}

// Looks for the title that is `steps` away in the random order. Goes on with a search for it that has already begun, c->ahead then tells how far it is.
static FRESULT look_ahead(int steps, int entries)
{
    card_t *c = s_card;
    FRESULT r = FR_OK;
    if (c->ahead == AHEAD_NOTHING || c->ahead == AHEAD_FAILED || c->steps != steps)
    {
        c->ahead = AHEAD_SEARCHES;
        c->steps = steps;
        c->goal = SHUFFLE_NONE;
        r = folder_tour_open(&c->tour);
        if (r == FR_OK)
            r = set_goal();
    }
    while (r == FR_OK && c->ahead == AHEAD_SEARCHES && entries > 0)
    {
        tour_event_t event;
        r = folder_tour_read(&c->tour, &entries, &event);
        if (r == FR_OK && event == TOUR_TITLE)
            r = pass_title();
        if (r == FR_OK && (event == TOUR_END || c->tour.titles == SHUFFLE_TITLES_MAX) && c->ahead == AHEAD_SEARCHES)
            r = pass_end();
    }
    if (r != FR_OK)
        c->ahead = AHEAD_FAILED;
    return r;
}

// Does the same in the random order, but takes all steps at once. Receives those that would lead beyond the last or first title.
static FRESULT step_shuffled(int *steps, const player_cb_t *cb, bool *ok)
{
    card_t *c = s_card;
    FRESULT r = FR_OK;
    *ok = false;
    if (!s_path[0])
        return FR_NO_FILE;
    if (shuffle_over() && *steps > 0)
    {
        c->ahead = AHEAD_NOTHING;
        shuffle_restart(esp_random());
    }
    shuffle_set_over(false);
    do
    {
        r = look_ahead(*steps, TOUR_BLOCK);
    } while (r == FR_OK && c->ahead == AHEAD_SEARCHES && !cb->stop(cb->ctx));
    if (r != FR_OK || c->ahead != AHEAD_FOUND)
        return r;
    *ok = true;
    *steps = c->left;
    shuffle_go(c->place);
    folder_tour_entry(&c->tour, &c->title);
    strcpy(s_path, c->tour.path);
    return load_title();
}

// Moves the selection towards the title that is `steps` away and receives how many steps are left. ok receives false if there is no title in this direction or if there is a new request, the selection then stays where it is.
static FRESULT step_title(int *steps, const player_cb_t *cb, bool *ok)
{
    if (shuffled())
        return step_shuffled(steps, cb, ok);
    const int dir = *steps > 0 ? 1 : -1;
    *steps -= dir;
    return step_by_name(dir, cb, ok);
}

// Enters a title picked in the list into the random order.
static void note_pick(bool same)
{
    if (!shuffled())
        return;
    if (shuffle_over())
        shuffle_begin(esp_random(), shuffle_titles(), true);
    else if (!same || shuffle_current() == SHUFFLE_NONE)
        shuffle_pick();
}

// Carries out the request to play what is in a row of the list.
static FRESULT take_pick(int row, const player_cb_t *cb)
{
    const entry_t *e = &s_card->rows[row];
    folder_walk_t *w = use_walk();
    strcpy(w->path, s_card->list);
    if (!e->name[0] || !folder_join(w->path, e))
        return FR_OK;
    if (!e->folder)
    {
        note_pick(strcmp(w->path, s_path) == 0);
        set_title(w->path, e);
        s_limit = 0;
        s_dir = 1;
        return load_title();
    }
    bool ok;
    const FRESULT r = begin_folder(w, cb, &ok);
    if (r == FR_OK && !ok && !s_empty)
    {
        // The next request continues, unless something else has been picked
        lock();
        if (s_pick == NO_ROW)
            s_pick = row;
        unlock();
    }
    return r;
}

// Carries out the selections of the controller task. end receives true if there is no title behind the last one.
static FRESULT select_title(const player_cb_t *cb, bool *end)
{
    FRESULT r = FR_OK;
    *end = false;
    lock();
    const int row = s_pick;
    const size_t limit = row == NO_ROW && s_steps == 0 && s_over ? s_limit : 0;
    s_pick = NO_ROW;
    unlock();
    if (row != NO_ROW)
    {
        r = take_pick(row, cb);
        if (s_empty || cb->stop(cb->ctx))
            return r;
    }
    if (limit > 0)
    {
        // Behind its end, the folder begins again
        folder_walk_t *w = use_walk();
        bool ok;
        memcpy(w->path, s_path, limit);
        w->path[limit] = 0;
        return begin_folder(w, cb, &ok);
    }
    while (r == FR_OK && !*end)
    {
        bool ok;
        lock();
        const int wanted = s_steps;
        unlock();
        if (wanted == 0)
            break;
        int left = wanted;
        const int dir = wanted > 0 ? 1 : -1;
        r = step_title(&left, cb, &ok);
        if (r == FR_OK && !ok && cb->stop(cb->ctx))
            break; // the next request continues
        s_dir = dir;
        *end = r == FR_OK && !ok && dir > 0;
        if (r == FR_OK && !ok)
            rewind_title();
        lock();
        s_steps = ok ? s_steps - (wanted - left) : 0;
        unlock();
    }
    return r;
}

// ===================================================================
// Playback
// ===================================================================

static void set_message(const player_cb_t *cb, player_message_t message)
{
    lock();
    s_message = message;
    s_message_id = cb->id;
    unlock();
}

static void show_time(const player_cb_t *cb)
{
    const int seconds = (int)((s_base + (cb->played(cb->ctx) - s_played)) / DEC_OUT_RATE), length = (int)(s_length / 1000);
    lock();
    if (s_target == NO_TARGET)
        s_seconds = length > 0 && seconds > length ? length : seconds;
    unlock();
}

// Remembers where the title continues. unsent are the bytes read last that did not reach the buffer. After a new request, the content of the buffer is discarded as well, otherwise it is still played.
static void remember_position(const player_cb_t *cb, size_t unsent)
{
    const FSIZE_t behind = unsent + (cb->stop(cb->ctx) ? cb->waiting(cb->ctx) : 0), here = f_tell(&s_card->file);
    s_pos = here > s_start + behind ? here - behind : s_start;
    s_base += cb->played(cb->ctx) - s_played;
}

static FRESULT begin_count(void)
{
    card_t *c = s_card;
    folder_walk_t *w = use_walk();
    FRESULT r = FR_OK;
    if (!c->title.name[0])
        r = folder_entry(&w->scan, s_path, &c->title);
    if (r != FR_OK)
        return r;
    strcpy(w->path, s_path);
    folder_parent(w->path);
    w->scan.filter = FOLDER_TITLES;
    w->scan.anchor = &c->title;
    w->scan.n_before = w->scan.n_after = 0;
    s_tally = TALLY_COUNTS;
    return folder_open(&w->scan, w->path);
}

// Counts the titles in the folder of the current title for a moment. Returns whether something is left to do.
static bool count_titles(void)
{
    folder_scan_t *s = &s_card->walk.scan;
    bool done = false;
    if (s_tally == TALLY_DONE)
        return false;
    const FRESULT r = s_tally == TALLY_NOTHING ? begin_count() : folder_read(s, LIST_CHUNK, &done);
    if (r != FR_OK)
        ESP_LOGW(TAG, "Titel nicht gezählt: %d", r);
    if (r == FR_OK && !done)
        return true;
    s_tally = TALLY_DONE;
    if (r == FR_OK && s->found)
        set_place(s->smaller + 1, s->count);
    return false;
}

// Uses a moment in which the buffer is full: continues the search for the title that is `steps` away in the random order, or counts the titles of the folder. Returns whether something is left to do.
static bool look_around(int steps)
{
    if (!shuffled())
        return count_titles();
    if (s_card->ahead > AHEAD_SEARCHES)
        return false;
    const FRESULT r = look_ahead(steps, LIST_CHUNK);
    if (r != FR_OK)
        ESP_LOGW(TAG, "Vorabsuche gescheitert: %d", r); // is repeated when the title is needed
    show_shuffled_place();
    return s_card->ahead == AHEAD_SEARCHES;
}

// Works on the list, looks for the next title and counts as long as the buffer lasts.
static FRESULT use_spare_time(const player_cb_t *cb)
{
    // Entering a folder that lies in one with hundreds of titles takes about 0.1 s, the search therefore only goes on with an almost full buffer
    const size_t full = 2 * cb->enough - 2 * READ_SIZE;
    bool more = true;
    while (more && cb->waiting(cb->ctx) >= cb->enough && !cb->stop(cb->ctx))
    {
        const FRESULT r = work_on_list(LIST_CHUNK, &more);
        if (r != FR_OK)
        {
            list_failed(r);
            return missing(r) ? FR_OK : r;
        }
        if (!more && cb->waiting(cb->ctx) >= full)
            more = look_around(1);
    }
    return FR_OK;
}

// Plays the current title. Returns FR_OK at its end and after a new request. progress receives true if part of it has reached the buffer.
static FRESULT play_title(const player_cb_t *cb, bool *progress)
{
    card_t *c = s_card;
    size_t unsent = 0;
    FRESULT r = resume_title();
    if (r != FR_OK || !s_playable)
        return r;
    // After a new request, the buffer still contains the old sound. The next one moves the title
    if (!cb->stop(cb->ctx))
        r = move_title();
    if (r != FR_OK)
        return r;
    r = f_lseek(&c->file, s_pos);
    s_played = cb->played(cb->ctx);
    while (r == FR_OK && !cb->stop(cb->ctx))
    {
        UINT n = 0;
        r = use_spare_time(cb);
        if (r != FR_OK)
            break;
        r = f_read(&c->file, c->buf, READ_SIZE - f_tell(&c->file) % READ_SIZE, &n);
        s_damaged = r != FR_OK;
        if (r != FR_OK || n == 0)
            break;
        unsent = n - cb->send(cb->ctx, c->buf, n);
        *progress = true;
        show_time(cb);
    }
    remember_position(cb, unsent);
    return r;
}

// Shows for a moment that the current title is left out.
static void show_skip(const player_cb_t *cb)
{
    const uint32_t start = now_ms();
    set_message(cb, PLAYER_SKIPS);
    while (now_ms() - start < SKIP_MS && !cb->stop(cb->ctx))
    {
        bool more;
        const FRESULT r = work_on_list(LIST_CHUNK, &more);
        if (r != FR_OK)
            list_failed(r);
        if (!more)
            more = look_around(s_dir);
        if (!more)
            vTaskDelay(pdMS_TO_TICKS(WAIT_MS));
    }
}

// Continues with the title behind the current one, or after a title that cannot be played with the one in the direction of the latest selection. end receives true if there is none.
static FRESULT next_title(const player_cb_t *cb, bool *progress, bool *end)
{
    const int dir = s_playable ? 1 : s_dir;
    int left = dir;
    bool ok;
    if (!s_playable)
        show_skip(cb);
    if (cb->stop(cb->ctx))
        return FR_OK;
    const FRESULT r = step_title(&left, cb, &ok);
    if (r != FR_OK || cb->stop(cb->ctx))
        return r;
    if (!s_playable && !ok && dir < 0)
        s_dir = 1; // no title in front of this one can be played either
    *progress |= ok;
    *end = !ok && dir > 0;
    return r;
}

// Continues after an error of the card. Returns the message with which the playback ends, PLAYER_OK if it goes on.
static player_message_t recover(FRESULT r, int errors)
{
    ESP_LOGW(TAG, "Fehler der Karte: %d", r);
    if (missing(r))
    {
        forget_title();
        return PLAYER_NO_TITLE;
    }
    if (r == FR_NOT_ENOUGH_CORE)
        return PLAYER_NO_MEMORY;
    if (errors >= ERRORS_MAX)
        return PLAYER_UNREADABLE;
    // A card that is still there answers again, then only this place is damaged
    close_card();
    return open_card();
}

// Returns whether the current title still has to move to another moment.
static bool moves(void)
{
    lock();
    const bool on = s_target != NO_TARGET;
    unlock();
    return on;
}

bool player_run(const player_cb_t *cb)
{
    int errors = 0; // in a row without anything in between that worked
    set_message(cb, PLAYER_OK);
    player_message_t message = open_card();
    // Behind the end of the random order, a new pass begins with another title
    const bool restart = message == PLAYER_OK && shuffled() && shuffle_over();
    lock();
    if (restart && s_pick == NO_ROW && s_steps == 0)
        s_steps = 1;
    unlock();
    while (message == PLAYER_OK)
    {
        bool end = false, progress = false;
        s_damaged = false;
        FRESULT r = select_title(cb, &end);
        if (r == FR_OK && s_empty && !cb->stop(cb->ctx))
        {
            s_empty = false;
            message = PLAYER_NO_MUSIC;
            break;
        }
        if (r == FR_OK && !end)
            r = play_title(cb, &progress);
        if (r == FR_OK && !end && !cb->stop(cb->ctx))
            r = next_title(cb, &progress, &end);
        if (cb->stop(cb->ctx))
        {
            close_file();
            return false;
        }
        if (progress)
            errors = 0;
        if (end)
        {
            cb->drain(cb->ctx);
            // The last title still goes on if it has been moved while its end was playing
            if (moves())
                continue;
            rewind_title();
            shuffle_set_over(shuffled());
            s_over = s_limit > 0;
            message = s_over ? PLAYER_FOLDER_END : PLAYER_END;
            // The count covers the whole folder unless the titles of folders in it have been played as well
            if (s_over)
                set_place(0, strchr(s_path + s_limit + 1, '/') ? 0 : s_among);
        }
        else if (r != FR_OK)
        {
            const bool damaged = s_damaged;
            message = recover(r, ++errors);
            // If the card still answers, the title is left out. Otherwise it continues once the card is back
            if (damaged && message == PLAYER_OK)
            {
                s_playable = false;
                s_loaded = true;
            }
        }
        if (message == PLAYER_OK)
            set_message(cb, PLAYER_OK);
    }
    if (s_card)
        close_file();
    drop_selection();
    set_message(cb, message);
    return true;
}

bool player_fail(const player_cb_t *cb)
{
    drop_selection();
    set_message(cb, PLAYER_NO_MEMORY);
    return true;
}

static bool wanted(void)
{
    return s_browse || s_pick != NO_ROW || s_steps != 0;
}

bool player_busy(void)
{
    return s_card || wanted();
}

bool player_service(const player_cb_t *cb)
{
    const bool select = s_pick != NO_ROW || s_steps != 0;
    bool more = false, end;
    if (!wanted())
    {
        close_card();
        return false;
    }
    if (!s_card)
    {
        if (!select && (int32_t)(now_ms() - s_retry_ms) < 0)
            return false;
        const player_message_t message = open_card();
        if (message != PLAYER_OK)
        {
            drop_selection();
            s_retry_ms = now_ms() + RETRY_MS;
            lock();
            s_list_errors = 0;
            request_list(OP_NONE, message == PLAYER_UNREADABLE ? LIST_UNREADABLE : message == PLAYER_NO_MEMORY ? LIST_NO_MEMORY
                                                                                                               : LIST_NO_CARD);
            unlock();
            return false;
        }
    }
    const FRESULT r = select ? select_title(cb, &end) : work_on_list(LIST_BLOCK, &more);
    if (r == FR_OK)
        return more || select;
    if (select)
    {
        drop_selection();
        if (missing(r))
            forget_title();
    }
    else
    {
        list_failed(r);
    }
    if (!missing(r))
        close_card();
    return true;
}

// ===================================================================
// Interface for the controller task
// ===================================================================

void player_init(void (*wake)(void))
{
    s_lock = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(s_lock ? ESP_OK : ESP_ERR_NO_MEM);
    s_wake = wake;
}

void player_browse(bool on)
{
    lock();
    s_browse = on;
    s_retry_ms = now_ms();
    s_list_errors = 0;
    if (on)
        request_list(OP_OPEN, LIST_READING);
    unlock();
    s_wake();
}

void player_turn(int dir)
{
    lock();
    if (s_list_state == LIST_READY)
    {
        s_pages += dir;
        s_busy = true;
    }
    unlock();
    s_wake();
}

void player_leave_folder(void)
{
    lock();
    if (s_list_state == LIST_READY)
        request_list(OP_PARENT, LIST_READY);
    unlock();
    s_wake();
}

bool player_pick(int row)
{
    bool title = false;
    lock();
    const player_row_t *r = s_card ? &s_card->shown[row] : NULL;
    if (r && r->name[0] && s_list_state == LIST_READY && !s_busy)
    {
        title = !r->folder;
        if (title)
        {
            s_steps = 0;
            s_pick = row;
        }
        else
        {
            request_list(OP_ENTER, LIST_READY);
            s_op_row = row;
        }
    }
    unlock();
    s_wake();
    return title;
}

bool player_pick_folder(int row)
{
    lock();
    const player_row_t *r = s_card ? &s_card->shown[row] : NULL;
    const bool ok = r && r->name[0] && r->folder && s_list_state == LIST_READY && !s_busy;
    if (ok)
    {
        s_steps = 0;
        s_pick = row;
        s_unlimited = false;
    }
    unlock();
    s_wake();
    return ok;
}

void player_step(int dir)
{
    lock();
    s_steps = s_steps + dir;
    unlock();
    s_wake();
}

bool player_seek(int seconds)
{
    lock();
    const bool ok = s_length >= 1000 && !s_leaves && s_pick == NO_ROW && s_steps == 0;
    if (ok)
        s_target = s_seconds = seconds;
    unlock();
    return ok;
}

void player_shuffle(bool on)
{
    lock();
    s_shuffle = on;
    if (on)
    {
        s_limit = 0;
        s_unlimited = true;
    }
    unlock();
}

unsigned player_generation(void)
{
    return s_generation;
}

void player_get_list(player_list_t *list)
{
    memset(list, 0, sizeof *list);
    lock();
    list->state = s_list_state;
    if (s_card && s_list_state == LIST_READY)
    {
        list->root = s_root;
        list->first = s_first;
        list->count = s_count;
        list->chosen = s_chosen;
        strcpy(list->folder, s_card->folder);
    }
    unlock();
}

void player_get_row(int row, player_row_t *r)
{
    memset(r, 0, sizeof *r);
    lock();
    if (s_card && s_list_state == LIST_READY)
        *r = s_card->shown[row];
    unlock();
}

void player_line(char *dst, size_t size)
{
    size_t used = 0;
    lock();
    const char *const parts[] = { s_tags.performer, s_tags.performer[0] ? " - " : "", s_tags.title };
    dst[0] = 0;
    for (size_t i = 0; s_any && i < sizeof parts / sizeof *parts; i++)
    {
        utf8_copy(dst + used, size - used, parts[i]);
        const size_t n = strlen(dst + used);
        used += n;
        // Nothing may follow a part that has been cut off
        if (parts[i][n])
            break;
    }
    unlock();
}

void player_get_status(player_status_t *st, uint32_t id)
{
    lock();
    st->message = s_message_id == id ? s_message : PLAYER_OK;
    st->chosen = s_any;
    st->seconds = s_seconds;
    st->length = (int)(s_length / 1000);
    // After the order has been switched, the place is not known before the title goes on
    const bool valid = s_place_shuffled == s_shuffle;
    st->number = valid ? s_number : 0;
    st->titles = valid ? s_among : 0;
    st->tags = s_tags;
    unlock();
}
