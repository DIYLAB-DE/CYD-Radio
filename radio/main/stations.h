// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef STATIONS_H
#define STATIONS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The station list: 70 fixed slots in the partition `stations`. Every entry is read from flash when it is needed, only one bit per slot for "occupied" and "favourite" is kept in memory. All functions except stations_init() may be called from any task.

#define STATIONS_SLOTS     70  ///< number of slots
#define STATION_SHORT_SIZE 24  ///< size of the short name including the terminator
#define STATION_NAME_SIZE  64  ///< size of the name including the terminator
#define STATION_URL_SIZE   256 ///< size of the address including the terminator

/**
 * @brief An entry of the list, the fields correspond to those of the exchange file
 *
 * An empty slot has three empty texts and is not a favourite.
 */
typedef struct
{
    char short_name[STATION_SHORT_SIZE]; ///< short name in UTF-8
    char name[STATION_NAME_SIZE];        ///< name in UTF-8
    char url[STATION_URL_SIZE];          ///< address, begins with http:// or https://
    bool preset;                         ///< favourite
} station_t;

/**
 * @brief Finds the stored list, stores the built-in one if there is none
 *
 * Must run before all other functions. Storing takes about a second.
 */
void stations_init(void);

/**
 * @brief Reads an entry
 * @param slot Slot from 0 to `STATIONS_SLOTS` - 1
 * @param s Destination, an empty slot if the function fails
 * @return false if the slot does not exist or the flash cannot be read
 */
bool stations_read(int slot, station_t *s);

/**
 * @brief Reads the name of a station, the short name if there is no other
 * @param slot Slot from 0 to `STATIONS_SLOTS` - 1
 * @param name Destination with `STATION_NAME_SIZE` bytes, "" for an empty slot
 * @param short_name Destination with `STATION_SHORT_SIZE` bytes, NULL is allowed
 */
void stations_name(int slot, char *name, char *short_name);

/**
 * @brief Returns whether a slot is occupied
 */
bool stations_used(int slot);

/**
 * @brief Returns whether a slot is a favourite
 */
bool stations_favourite(int slot);

/**
 * @brief Stores whether a slot is a favourite
 * @return false if the slot is empty or cannot be stored at the moment
 *
 * Adds 16 bytes without erasing. After 254 changes, the whole list is written again, which takes about a second.
 */
bool stations_set_favourite(int slot, bool on);

/**
 * @brief Returns the number of occupied slots
 * @param favourites true counts only the favourites
 */
int stations_count(bool favourites);

/**
 * @brief Returns the slot of the entry at a position of the list without its empty slots
 * @param index Position from 0
 * @param favourites true only considers the favourites
 * @return Slot, -1 if there are not that many entries
 */
int stations_at(int index, bool favourites);

/**
 * @brief Returns the position of a slot in the list without its empty slots
 * @param slot Slot
 * @param favourites true only considers the favourites
 * @return Position from 0, -1 if the list does not contain the slot
 */
int stations_index(int slot, bool favourites);

/**
 * @brief Returns the neighbour of a station
 * @param slot Slot from 0
 * @param dir 1 for the next one, -1 for the previous one
 * @return Occupied slot, the list starts again at its ends. The same slot if there is no other
 */
int stations_step(int slot, int dir);

/**
 * @brief Returns a number that changes with every change of the list
 */
unsigned stations_generation(void);

/**
 * @brief Result of the check of an entry
 */
typedef enum
{
    STATION_OK,          ///< complete or empty
    STATION_SHORT_CHARS, ///< the short name contains control characters or is not valid UTF-8
    STATION_NAME_CHARS,  ///< the same for the name
    STATION_URL_CHARS,   ///< the same for the address
    STATION_ADDRESS,     ///< the address does not begin with http:// or https://, or nothing follows
    STATION_NAMELESS,    ///< there is an address but no name
    STATION_NO_ADDRESS   ///< there is no address, but a name or the mark as a favourite
} station_check_t;

/**
 * @brief Checks an entry against the limits of the exchange file
 */
station_check_t stations_check(const station_t *s);

/**
 * @brief Replaces one entry and stores that
 * @param slot Slot from 0 to `STATIONS_SLOTS` - 1
 * @param s New content, an empty entry clears the slot
 * @return false if the entry is not valid or cannot be stored, the previous list then remains valid
 *
 * Writes the whole list again, which takes about a second.
 */
bool stations_write(int slot, const station_t *s);

/**
 * @brief Changes the order of the list and stores that
 * @param order For every slot the present slot of its new entry, contains every slot exactly once
 * @return false if a slot is missing or the list cannot be stored, the previous list then remains valid
 *
 * Writes the whole list again, which takes about a second.
 */
bool stations_reorder(const uint8_t order[STATIONS_SLOTS]);

/**
 * @brief Begins to replace the whole list
 * @return false if a replacement is still being stored or the flash cannot be erased
 *
 * The present list stays valid and readable until stations_replace_commit(). A replacement that has all its entries and only lacks this call is given up as soon as something else changes the whole list. Erases 32 KB, which takes about half a second and stops programs in flash meanwhile.
 */
bool stations_replace_begin(void);

/**
 * @brief Stores an entry of the new list
 * @param slot Slot, every slot must be stored exactly once, in any order
 * @param s Entry, also an empty one
 * @return false if the entry is not valid or cannot be stored
 */
bool stations_replace_put(int slot, const station_t *s);

/**
 * @brief Switches to the new list
 * @return false if the replacement has been given up, slots are missing or the stored data is damaged. The previous list then remains valid
 *
 * Ends the replacement in both cases. Favourites changed since stations_replace_begin() are lost.
 */
bool stations_replace_commit(void);

/**
 * @brief Ends a replacement without a result, the previous list remains valid
 */
void stations_replace_cancel(void);

#endif // STATIONS_H
