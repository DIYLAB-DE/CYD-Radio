// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef TAGS_H
#define TAGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ff.h"

// Performer, title and album of an MP3 file, the place where its sound begins and how long it lasts. Understands ID3v2.2 to ID3v2.4 and ID3v1. Needs about 700 bytes of stack and no other memory.

#define TAGS_TITLE_SIZE     128 ///< size of a title including the terminator
#define TAGS_PERFORMER_SIZE 96  ///< size of a performer including the terminator
#define TAGS_ALBUM_SIZE     64  ///< size of an album including the terminator
#define TAGS_BUFFER_SIZE    512 ///< size of the buffer for the functions that look at the sound

/**
 * @brief What is known about a file, in UTF-8. Unknown texts are empty
 */
typedef struct
{
    char title[TAGS_TITLE_SIZE];         ///< title
    char performer[TAGS_PERFORMER_SIZE]; ///< performer
    char album[TAGS_ALBUM_SIZE];         ///< album
} tags_t;

/**
 * @brief Reads the information a file contains about itself
 * @param f Open file, its position changes
 * @param t Destination
 * @param end Receives the end of the information in front of the sound, 0 if there is none or its length is wrong
 * @return FR_OK, also for damaged information. Every other value is an error of the card
 *
 * Pictures and other long parts are skipped without being read.
 */
FRESULT tags_read(FIL *f, tags_t *t, FSIZE_t *end);

/**
 * @brief Adds what the name of the file reveals if title or performer are missing
 * @param t Result of tags_read()
 * @param name Name of the file with its ending
 *
 * Understands "Title", "03 - Title", "Performer - Title" and "Performer - 03 - Title".
 */
void tags_complete(tags_t *t, const char *name);

/**
 * @brief Returns the length of the number a name begins with, together with what separates it from the rest
 * @param name Name, for example "03 - Title"
 * @param digits Receives the number of digits, 0 without a number
 * @return Length in bytes, 0 if the name does not begin with a number or consists of nothing else
 */
size_t tags_number(const char *name, int *digits);

/**
 * @brief Looks for the first MP3 frame
 * @param f Open file, its position changes
 * @param from Position from which it is looked for
 * @param buf Buffer with `TAGS_BUFFER_SIZE` bytes, aligned to 4 bytes
 * @param sound Receives the position of the frame, unchanged without one
 * @param found Receives whether there is one that is followed by a second one
 * @return FR_OK or an error of the card
 *
 * Gives up after 1 MB.
 */
FRESULT tags_find_sound(FIL *f, FSIZE_t from, unsigned char *buf, FSIZE_t *sound, bool *found);

/**
 * @brief Determines how long the sound lasts
 * @param f Open file, its position changes
 * @param sound Position of the first MP3 frame from tags_find_sound()
 * @param buf Buffer with `TAGS_BUFFER_SIZE` bytes, aligned to 4 bytes
 * @param ms Receives the length in milliseconds, 0 if it cannot be determined
 * @return FR_OK or an error of the card
 *
 * Uses the number of frames if the first one contains it (Xing, Info or VBRI), otherwise the size of the file and the data rate of this frame.
 */
FRESULT tags_length(FIL *f, FSIZE_t sound, unsigned char *buf, uint32_t *ms);

/**
 * @brief Determines where in the file a moment of the sound lies
 * @param f Open file, its position changes
 * @param sound Position of the first MP3 frame from tags_find_sound()
 * @param buf Buffer with `TAGS_BUFFER_SIZE` bytes, aligned to 4 bytes
 * @param ms Moment in milliseconds
 * @param length Length from tags_length(), not 0
 * @param pos Receives the position, any byte of a frame. tags_find_sound() leads from there to the beginning of the next one
 * @return FR_OK or an error of the card
 *
 * With a constant data rate, the result is exact. With a varying one, it follows the table in the first frame, which divides the file into 256 parts, or without a table the average.
 */
FRESULT tags_locate(FIL *f, FSIZE_t sound, unsigned char *buf, uint32_t ms, uint32_t length, FSIZE_t *pos);

#endif // TAGS_H
