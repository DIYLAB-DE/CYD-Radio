// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef PLAYER_H
#define PLAYER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "tags.h"

// Music from the SD card: current title, order of the titles and list of a folder. Everything that reads the card runs in the network task, which has nothing else to do as long as no station plays. It delivers the MP3 data to the same buffer as a station. The card is only mounted while a title plays or the list is shown, it then takes about 6 KB of the heap.

#define PLAYER_ROWS        5  ///< rows of the list that are read at a time
#define PLAYER_NAME_SIZE   96 ///< size of a name in the list including the terminator
#define PLAYER_FOLDER_SIZE 64 ///< size of the name of a folder including the terminator

/**
 * @brief What the user should know about the playback
 */
typedef enum
{
    PLAYER_OK,         ///< nothing
    PLAYER_SKIPS,      ///< the title contains nothing that can be played, another one follows in a moment
    PLAYER_END,        ///< the last title of the card or of the random order is over. This and all following ones end the playback
    PLAYER_FOLDER_END, ///< the last title of the folder from player_pick_folder() is over, the next request begins the folder again
    PLAYER_NO_MUSIC,   ///< the folder from player_pick_folder() contains no title, the previous title remains the current one
    PLAYER_NO_CARD,    ///< no card answers
    PLAYER_UNREADABLE, ///< the card answers, but cannot be read
    PLAYER_NO_TITLE,   ///< the title is not on this card
    PLAYER_NO_MEMORY   ///< there is not enough memory
} player_message_t;

/**
 * @brief State of the playback
 */
typedef struct
{
    player_message_t message; ///< message of the current request
    bool chosen;              ///< there is a current title, the texts belong to it
    int seconds;              ///< time played
    int length;               ///< length of the title in seconds, 0 if unknown. `seconds` never goes beyond it
    int number;               ///< place of the title in its folder or, in the random order, in the pass over the whole card. 0 as long as it is unknown and with PLAYER_FOLDER_END
    int titles;               ///< titles there. With PLAYER_FOLDER_END the titles of the folder, 0 if unknown
    tags_t tags;              ///< title, performer and album. If the file does not name an album, the folder, "" for the root of the card
} player_status_t;

/**
 * @brief State of the list
 */
typedef enum
{
    LIST_READING,    ///< the card or the folder is being read for the first time
    LIST_READY,      ///< the rows are valid
    LIST_NO_CARD,    ///< no card answers, it is looked for again and again
    LIST_UNREADABLE, ///< the card answers, but cannot be read
    LIST_NO_MEMORY   ///< there is not enough memory
} player_list_state_t;

/**
 * @brief Folder shown in the list
 */
typedef struct
{
    player_list_state_t state;       ///< everything below is only valid with LIST_READY
    bool root;                       ///< it is the root of the card
    int first;                       ///< position of the first row in the folder
    int count;                       ///< folders and titles in the folder
    int chosen;                      ///< position of the current title or of the folder that contains it, -1 if unknown
    char folder[PLAYER_FOLDER_SIZE]; ///< name of the folder, "" for the root
} player_list_t;

/**
 * @brief A row of the list
 */
typedef struct
{
    bool folder;                 ///< a folder, not a title
    bool chosen;                 ///< the current title or the folder that contains it
    int number;                  ///< number at the beginning of the file name, -1 for none
    char name[PLAYER_NAME_SIZE]; ///< name without this number and without the ending, "" for an empty row
} player_row_t;

/**
 * @brief What the network task provides for a request
 */
typedef struct
{
    uint32_t id;                                                ///< number of the request
    size_t (*send)(void *ctx, const uint8_t *data, size_t len); ///< accepts MP3 data, waits while the buffer is full. Returns less than `len` if the request is outdated
    bool (*stop)(void *ctx);                                    ///< returns whether the request is outdated
    size_t (*waiting)(void *ctx);                               ///< returns the bytes that are waiting in the buffer
    void (*drain)(void *ctx);                                   ///< waits until the rest of the buffer has been played
    uint32_t (*played)(void *ctx);                              ///< returns the stereo pairs with `DEC_OUT_RATE` decoded since the start, overflows
    size_t enough;                                              ///< half the size of the buffer. As long as at least this many bytes are waiting, there is time for the list
    void *ctx;                                                  ///< passed on to the functions
} player_cb_t;

/**
 * @brief Prepares the player, does not access the card
 * @param wake Wakes the network task, is called after every request from the controller task
 */
void player_init(void (*wake)(void));

// Functions for the controller task, none of them waits for the card

/**
 * @brief Begins or ends the display of the list
 *
 * Mounts the card and shows the folder of the current title. No station may play meanwhile.
 */
void player_browse(bool on);

/**
 * @brief Moves the list by one page
 * @param dir 1 for downwards, -1 for upwards
 */
void player_turn(int dir);

/**
 * @brief Shows the folder above, with the previous one in the middle
 */
void player_leave_folder(void);

/**
 * @brief Opens the folder in a row or makes the title in it the current one
 * @param row Row from 0 to `PLAYER_ROWS` - 1
 * @return true for a title, it is played by the next request
 *
 * Does nothing while the list is changing.
 */
bool player_pick(int row);

/**
 * @brief Selects the first title of the folder in a row, the next request plays it
 * @param row Row from 0 to `PLAYER_ROWS` - 1
 * @return false if there is no folder in the row or the list is changing, nothing happens then
 *
 * The playback stays in this folder and those below it and ends behind their last title. A title from player_pick() or the random order ends that. The random order must be switched off afterwards, before the next request.
 */
bool player_pick_folder(int row);

/**
 * @brief Selects a neighbouring title, also in other folders. The next request plays it
 * @param dir 1 for the next one, -1 for the previous one. Before the first title, that one starts again
 */
void player_step(int dir);

/**
 * @brief Moves the current title to another moment, from which the next request plays it
 * @param seconds Moment, at most the length of the title
 * @return false if its length is unknown or another title is about to follow, nothing happens then
 *
 * The time played shows the moment at once.
 */
bool player_seek(int seconds);

/**
 * @brief Switches between the random order of all titles of the card and the order of the names
 *
 * Does not interrupt the current title. The random order plays every title once, player_step() follows it as well. A new pass begins when it is switched on, behind its end and with another card.
 */
void player_shuffle(bool on);

/**
 * @brief Returns a number that changes with everything player_get_list() and player_get_row() return
 */
unsigned player_generation(void);

/**
 * @brief Copies the state of the list
 */
void player_get_list(player_list_t *list);

/**
 * @brief Copies a row of the list, an empty one if there is none
 * @param row Row from 0 to `PLAYER_ROWS` - 1
 */
void player_get_row(int row, player_row_t *r);

/**
 * @brief Writes performer and title into one line, like a station sends them
 * @param dst Destination, "" without a current title
 * @param size Size of the destination in bytes, a line that is too long is cut off in front of a character
 */
void player_line(char *dst, size_t size);

/**
 * @brief Copies the state of the playback
 * @param id Number of the latest request, messages of earlier ones do not count
 */
void player_get_status(player_status_t *st, uint32_t id);

// Functions for the network task

/**
 * @brief Plays from the current title to the end of the card or of the picked folder
 * @return true if the playback has ended by itself, player_get_status() then returns the reason. false if the request is outdated, the title continues at the same place next time
 *
 * Needs an open decoder and an empty buffer.
 */
bool player_run(const player_cb_t *cb);

/**
 * @brief Reports that the decoder has not found enough memory
 * @return true like player_run() at the end of the playback
 */
bool player_fail(const player_cb_t *cb);

/**
 * @brief Works on the list and on the selection while no title plays, and releases the card as soon as it is not needed
 * @return true if there is more to do right away
 *
 * Must run before a station starts. The card is released then unless player_browse() needs it.
 */
bool player_service(const player_cb_t *cb);

/**
 * @brief Returns whether the card is mounted or needed, a station must wait then
 */
bool player_busy(void);

#endif // PLAYER_H
