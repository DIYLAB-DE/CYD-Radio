// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef UTF8_H
#define UTF8_H

#include <stddef.h>
#include <stdint.h>

// Texts in UTF-8: reading and writing characters, adopting texts from stations and files, order of names. Needs no memory of its own.

#define UTF8_CHAR_MAX 4 ///< longest character in bytes

/**
 * @brief Reads the next character
 * @param s Position in the text, is moved behind the character. Must not be at the terminator
 * @return Code point. A byte that is not part of a valid character counts as Latin-1
 */
uint32_t utf8_next(const char **s);

/**
 * @brief Appends a character
 * @param dst End of the text so far
 * @param room Free bytes from `dst`, one of them stays reserved for the terminator
 * @param cp Code point
 * @return Bytes written without the terminator, 0 if the character does not fit or does not exist
 *
 * Does not write a terminator.
 */
size_t utf8_put(char *dst, size_t room, uint32_t cp);

/**
 * @brief Adopts a text in UTF-8 or Latin-1
 * @param dst Destination, always terminated
 * @param size Size of the destination in bytes
 * @param src Text. If it is not valid UTF-8 as a whole, it is read as Latin-1
 *
 * A text that is too long is cut off in front of a character. If the text itself was cut off within its last character, this character is left out.
 */
void utf8_copy(char *dst, size_t size, const char *src);

/**
 * @brief Compares two names the way people sort them
 * @param a First name
 * @param na Its length in bytes
 * @param b Second name
 * @param nb Its length in bytes
 * @return Negative if `a` comes first, positive if `b` comes first, 0 only for identical names
 *
 * Upper and lower case and accents do not count, "ä" is sorted like "a" and "ß" like "ss". Numbers are sorted by their value, "2" comes before "10". Names that only differ in these details keep a fixed order.
 */
int utf8_compare(const char *a, size_t na, const char *b, size_t nb);

#endif // UTF8_H
