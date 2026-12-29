// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef FOLDER_H
#define FOLDER_H

#include <stdbool.h>
#include <stddef.h>
#include "ff.h"

// Folders and titles of the card in the order in which people expect them: folders first, then titles, each sorted by name. The names of a folder are never in memory all at once: every pass through a folder picks out the few entries that are needed. Allocates nothing itself, FatFs needs 512 bytes for a moment during every call.

#define FOLDER_PATH_SIZE 256 ///< longest path including the terminator. The root of the card is ""
#define FOLDER_DEPTH     10  ///< levels of folders below the root that a tour of the card enters

/**
 * @brief A folder or a title
 */
typedef struct
{
    bool folder;               ///< true for a folder, false for a title
    char id[FF_SFN_BUF + 1];   ///< short name on the card for the path, "" if only the long one can be used
    char name[FF_LFN_BUF + 1]; ///< name in UTF-8, with the ending. "" for no entry
} entry_t;

/**
 * @brief Which entries a pass takes into account
 */
typedef enum
{
    FOLDER_ALL,    ///< folders and titles
    FOLDER_TITLES, ///< only titles
    FOLDER_FOLDERS ///< only folders
} folder_filter_t;

/**
 * @brief A pass through a folder. The upper part is filled in before folder_open(), the lower part is the result
 */
typedef struct
{
    folder_filter_t filter; ///< entries that count
    const entry_t *anchor;  ///< entry whose neighbours are wanted, NULL: `before` receives the last and `after` the first entries of the folder
    entry_t *before;        ///< receives the entries directly in front of the anchor in ascending order, the closest one is the last element
    int n_before;           ///< their number
    entry_t *after;         ///< receives the entries directly behind the anchor in ascending order
    int n_after;            ///< their number

    int got_before; ///< entries in `before`, they are at its end
    int got_after;  ///< entries in `after`
    int smaller;    ///< all entries in front of the anchor
    int count;      ///< all entries
    bool found;     ///< the anchor itself is in the folder

    FF_DIR dir;   ///< used internally
    FILINFO info; ///< used internally
} folder_scan_t;

/**
 * @brief Search for the next title. Is about 1.2 KB in size
 */
typedef struct
{
    char path[FOLDER_PATH_SIZE]; ///< folder of the title, is changed by the search
    size_t root;                 ///< length of the beginning of `path` that names the folder the search does not leave, 0 for the whole card
    entry_t at;                  ///< title from which the search starts, is changed by the search. If `name` is empty, it starts in front of the first or behind the last title of the folder
    entry_t found;               ///< receives the title
    folder_scan_t scan;          ///< used internally
} folder_walk_t;

/**
 * @brief A tour of the whole card that numbers its titles. The order is the one in which the card stores them, it stays the same as long as nothing is written to the card
 */
typedef struct
{
    char path[FOLDER_PATH_SIZE]; ///< path of the title found last
    int titles;                  ///< titles found so far, the latest one has the number `titles` - 1

    int depth;                    ///< used internally
    bool at_title;                ///< used internally
    FF_DIR dir[FOLDER_DEPTH + 1]; ///< used internally
    FILINFO info;                 ///< used internally
} folder_tour_t;

/**
 * @brief What a tour has reached
 */
typedef enum
{
    TOUR_PAUSE, ///< the tour goes on with the next call
    TOUR_TITLE, ///< a title, the next call goes on behind it
    TOUR_END    ///< the end of the card, the tour is over
} tour_event_t;

/**
 * @brief Begins a tour. It can be given up at any time
 */
FRESULT folder_tour_open(folder_tour_t *t);

/**
 * @brief Continues a tour up to the next title
 * @param entries Files and folders that may still be looked at, each takes about 0.1 ms. Is reduced by those that were, a folder that is entered uses up all of them
 * @param event Receives what has been reached, TOUR_PAUSE once `entries` is used up
 * @return FR_OK or an error of the card, the tour is over then
 *
 * Titles in folders more than `FOLDER_DEPTH` levels below the root are left out, and so are those whose path would be too long.
 */
FRESULT folder_tour_read(folder_tour_t *t, int *entries, tour_event_t *event);

/**
 * @brief Copies the entry of the title found last
 */
void folder_tour_entry(const folder_tour_t *t, entry_t *e);

/**
 * @brief Decides during a search whether it is to be given up
 */
typedef bool (*folder_stop_t)(void *ctx);

/**
 * @brief Appends an entry to a path
 * @param path Path with `FOLDER_PATH_SIZE` bytes
 * @return false if the path would become too long, it then stays unchanged
 */
bool folder_join(char *path, const entry_t *e);

/**
 * @brief Removes the last part of a path
 * @return false if it is the root of the card
 */
bool folder_parent(char *path);

/**
 * @brief Looks up the entry a path leads to
 * @param s Working memory, a pass in it is lost
 * @param path Path, not the root of the card. Is changed for a moment
 * @param e Destination, its name is empty if there is no such entry
 * @return FR_OK, FR_NO_FILE or FR_NO_PATH if it does not exist, otherwise an error of the card
 *
 * Goes through the folder above up to this entry, a path of short names does not reveal the long ones.
 */
FRESULT folder_entry(folder_scan_t *s, char *path, entry_t *e);

/**
 * @brief Compares two entries of a folder
 * @return Negative if `a` comes first, positive if `b` comes first, 0 if it is the same one
 */
int folder_compare(const entry_t *a, const entry_t *b);

/**
 * @brief Begins a pass through a folder
 */
FRESULT folder_open(folder_scan_t *s, const char *path);

/**
 * @brief Continues a pass
 * @param entries Files and folders that are looked at during this call, each takes about 0.1 ms
 * @param done Receives true once the pass is complete, the result is only valid then
 * @return FR_OK or an error of the card, the pass has ended then
 */
FRESULT folder_read(folder_scan_t *s, int entries, bool *done);

/**
 * @brief Looks for the next or previous title, also in other folders
 * @param w Starting point and result
 * @param dir 1: the titles of a folder are followed by those of its subfolders, then by those of the folders next to it. -1: the same way back
 * @param stop Called about every 5 ms, true ends the search
 * @param ctx Pointer that is passed on to `stop`
 * @param ok Receives true if there is a title. false: end or beginning of the card or of the folder given by `root`, or the search was ended
 * @return FR_OK or an error of the card
 */
FRESULT folder_step(folder_walk_t *w, int dir, folder_stop_t stop, void *ctx, bool *ok);

#endif // FOLDER_H
