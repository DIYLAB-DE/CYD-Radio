// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef EXCHANGE_H
#define EXCHANGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "stations.h"

// Exchange file of the station list: JSON with the fields `format`, `version` and `stations`. Both directions work piece by piece, the file is never in memory as a whole. Needs stations_init(). The functions may be called from any task, but only one export and one import at a time.

#define EXCHANGE_MAX     65536 ///< longest file in bytes
#define EXPORT_ENTRY_MAX 800   ///< an entry in the file is shorter than this

/**
 * @brief State of an export
 */
typedef struct
{
    int slot;            ///< next slot, -1 before the head of the file
    unsigned generation; ///< list that is exported
} export_t;

/**
 * @brief Begins an export
 */
void export_begin(export_t *ex);

/**
 * @brief Writes the next piece of the file
 * @param out Destination
 * @param size Its size, more than `EXPORT_ENTRY_MAX`
 * @return Number of bytes, 0 at the end, -1 if the list has changed meanwhile or cannot be read. The file is then unusable
 */
int export_read(export_t *ex, char *out, size_t size);

/**
 * @brief Reasons for refusing a file
 */
typedef enum
{
    IMPORT_OK,         ///< no error so far
    IMPORT_LARGE,      ///< longer than `EXCHANGE_MAX`
    IMPORT_NO_LIST,    ///< not a station list
    IMPORT_DAMAGED,    ///< not valid JSON
    IMPORT_INCOMPLETE, ///< ends too early
    IMPORT_VERSION,    ///< written for another version of the format
    IMPORT_EXTRA,      ///< a field that is not part of the format, or one that appears twice
    IMPORT_MISSING,    ///< a field is missing
    IMPORT_VALUE,      ///< a field has a wrong value
    IMPORT_LONG,       ///< a text is too long
    IMPORT_CHARS,      ///< a text contains control characters or is not valid UTF-8
    IMPORT_TWICE,      ///< the slot appears twice
    IMPORT_COUNT,      ///< fewer or more entries than slots
    IMPORT_ADDRESS,    ///< the address does not begin with http:// or https://, or nothing follows
    IMPORT_NAMELESS,   ///< there is an address but no name
    IMPORT_NO_ADDRESS, ///< there is no address, but a name or the mark as a favourite
    IMPORT_STORAGE     ///< the new list cannot be stored
} import_error_t;

/**
 * @brief Result of an import
 */
typedef struct
{
    import_error_t error;                    ///< reason for the refusal
    const char *field;                       ///< name of the field it is about, NULL for none
    int slot;                                ///< slot it is about, counted from 1. 0 if it is unknown
    int entry;                               ///< entry it is about, counted from 1. 0 outside of the entries
    int used;                                ///< number of stations
    int favourites;                          ///< number of favourites
    uint8_t changed[STATIONS_SLOTS / 8 + 1]; ///< one bit for each slot that differs from the present list, slot 0 is the lowest bit of the first byte
} import_result_t;

/**
 * @brief State of an import, the caller only uses the result
 */
typedef struct
{
    import_result_t result; ///< complete after import_end(), the error also after import_feed()

    size_t total;                          ///< bytes read
    uint8_t token;                         ///< part of the text being read
    uint8_t expect;                        ///< what may follow
    bool in_key;                           ///< the string being read is the name of a field
    bool in_entry;                         ///< the current object is an entry
    bool started;                          ///< the storage for the new list is in use
    uint8_t key;                           ///< current field
    uint8_t seen_file;                     ///< one bit for each field of the file that has been read
    uint8_t seen_entry;                    ///< one bit for each field of the entry that has been read
    uint8_t digits;                        ///< digits of the escape sequence read
    uint16_t code;                         ///< its value
    uint16_t high;                         ///< first half of a surrogate pair, 0 for none
    int count;                             ///< complete entries
    uint8_t slots[STATIONS_SLOTS / 8 + 1]; ///< one bit for each slot that has been read
    size_t len;                            ///< length of the text being read
    char word[28];                         ///< name of a field, number or identifier of the format
    station_t station;                     ///< entry being read
} import_t;

/**
 * @brief Begins an import
 */
void import_begin(import_t *im);

/**
 * @brief Checks the next piece of the file and stores the entries it completes
 * @param data Piece of any length
 * @param len Its length
 * @return false after an error, the import has then ended
 *
 * The first entry takes about half a second, because the storage for the new list is erased.
 */
bool import_feed(import_t *im, const char *data, size_t len);

/**
 * @brief Ends the import after the last piece
 * @return false if the file is not complete or an error has occurred before
 *
 * After success, the new list is complete, but only stations_replace_commit() puts it into effect.
 */
bool import_end(import_t *im);

/**
 * @brief Gives up an import whose file does not arrive completely
 */
void import_cancel(import_t *im);

/**
 * @brief Returns a short name of an error for the web interface
 */
const char *import_error_name(import_error_t error);

/**
 * @brief Translates the result of stations_check()
 * @param field Receives the name of the field it is about, NULL for none
 */
import_error_t import_check_error(station_check_t check, const char **field);

#endif // EXCHANGE_H
