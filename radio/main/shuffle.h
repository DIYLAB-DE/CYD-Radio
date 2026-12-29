// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef SHUFFLE_H
#define SHUFFLE_H

#include <stdbool.h>
#include <stdint.h>

// Random order of all titles of the card. A title is a number from 0, the order is calculated from a start value, so neither the titles nor those already played are stored. A title picked by hand is inserted behind the current one and left out where it would have come later. Only for the network task, does not access the card.

#define SHUFFLE_TITLES_MAX 65533  ///< titles that can be numbered
#define SHUFFLE_LOST       0xFFFE ///< number of a picked title that a search of the whole card does not find
#define SHUFFLE_UNKNOWN    0xFFFF ///< number of a picked title that has not been looked for yet
#define SHUFFLE_NONE       (-1)   ///< no title

/**
 * @brief A place in the order
 */
typedef struct
{
    uint16_t drawn; ///< titles of the random order up to here
    uint8_t picks;  ///< picked titles up to here
} shuffle_place_t;

/**
 * @brief Begins a new pass
 * @param seed Start value, each one gives another order
 * @param titles Number of titles, 0 if unknown
 * @param picked true: the current title is the first one of the pass, its number is unknown. false: no title is current
 */
void shuffle_begin(uint32_t seed, int titles, bool picked);

/**
 * @brief Begins the pass behind a finished one, no title is current. It does not start with the last title of the finished one
 */
void shuffle_restart(uint32_t seed);

/**
 * @brief Remembers whether the pass is finished, a new one has not begun yet
 */
void shuffle_set_over(bool over);

/**
 * @brief Returns whether the pass is finished
 */
bool shuffle_over(void);

/**
 * @brief Sets the number of titles while it is unknown
 */
void shuffle_set_titles(int titles);

/**
 * @brief Returns the number of titles, 0 if unknown
 */
int shuffle_titles(void);

/**
 * @brief Makes a picked title the current one, its number is unknown
 *
 * Takes the place of the current title if the number of that one is still unknown. The oldest of more than 16 picked titles is forgotten, it may be drawn once more.
 */
void shuffle_pick(void);

/**
 * @brief Sets the number of the current title, which must be `SHUFFLE_UNKNOWN` so far
 * @param title Number or `SHUFFLE_LOST`
 */
void shuffle_set_number(int title);

/**
 * @brief Returns the number of the current title, `SHUFFLE_UNKNOWN`, `SHUFFLE_LOST` or `SHUFFLE_NONE`
 */
int shuffle_current(void);

/**
 * @brief Returns which title of the pass the current one is
 * @param number Receives the place, the first title has 1
 * @param titles Receives the number of titles in the pass, one that is picked after it has already been played counts again
 * @return false as long as this is not known
 */
bool shuffle_position(int *number, int *titles);

/**
 * @brief Finds another title in the order without changing the current one. Their numbers must be known
 * @param steps Titles to move by, negative for backwards
 * @param to Receives the place of the title
 * @param left Receives the steps that would lead beyond the end or the beginning
 * @return Number of the title, `SHUFFLE_NONE` if there is none in this direction
 */
int shuffle_look(int steps, shuffle_place_t *to, int *left);

/**
 * @brief Makes the title at a place found by shuffle_look() the current one
 */
void shuffle_go(shuffle_place_t to);

#endif // SHUFFLE_H
