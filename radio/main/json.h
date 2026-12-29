// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef JSON_H
#define JSON_H

#include <stdbool.h>
#include <stddef.h>

// Writes JSON into a buffer of fixed size, allocates nothing.

/**
 * @brief Text under construction
 */
typedef struct
{
    char *buf;   ///< destination, always ends with a terminator
    size_t size; ///< its size
    size_t len;  ///< bytes written so far, without the terminator
    bool full;   ///< something did not fit, the text is then incomplete
} json_t;

/**
 * @brief Begins a new text
 * @param buf Destination
 * @param size Its size, at least 1
 */
void json_begin(json_t *j, char *buf, size_t size);

/**
 * @brief Appends a formatted text, or nothing if it does not fit
 */
void json_add(json_t *j, const char *format, ...) __attribute__((format(printf, 2, 3)));

/**
 * @brief Appends a string in quotation marks, or nothing if it does not fit
 *
 * Control characters become spaces, so that a string takes at most twice its length.
 */
void json_string(json_t *j, const char *s);

#endif // JSON_H
