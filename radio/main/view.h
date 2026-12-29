// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef VIEW_H
#define VIEW_H

#include "ui.h"

// The pages for listening: main view, station list and list of the SD card

extern const ui_page_t g_view_radio;    ///< main view: station, piece, level, clock, volume and the keys for the playback
extern const ui_page_t g_view_stations; ///< station list, all stations or only the favourites
extern const ui_page_t g_view_card;     ///< folders and titles of the SD card

/**
 * @brief Fills the area of the rows of a list with a message
 * @param first Title, "" for none
 * @param color Colour of the title
 * @param second Text below it, "" for none
 */
void view_message(const char *first, uint16_t color, const char *second);

#endif // VIEW_H
