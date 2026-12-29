// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#ifndef CARD_H
#define CARD_H

#include "player.h"

/**
 * @brief SD player as the user interface sees it, and what it has been asked for
 */
typedef struct
{
    player_list_t list;             ///< listed folder
    player_row_t rows[PLAYER_ROWS]; ///< its rows
    player_status_t status;         ///< playback
    unsigned generation;            ///< state of the list
    bool browsing;                  ///< the list is shown
    bool plays;                     ///< a title is wanted
    int starts;                     ///< how often the playback has begun
    int turned;                     ///< pages by which the list was moved
    int left;                       ///< how often the folder above was wanted
    int picked;                     ///< last row that was touched, -1 for none
    int folder;                     ///< last row whose folder was to be played, -1 for none
    int stepped;                    ///< titles by which the selection was moved
    bool shuffled;                  ///< random order
    int sought;                     ///< last moment to which the title was to move, -1 for none
    int seeks;                      ///< how often it was to move
} card_t;

extern card_t g_card;

/**
 * @brief Lets the user interface notice a change of the list
 */
void card_changed(void);

#endif // CARD_H
