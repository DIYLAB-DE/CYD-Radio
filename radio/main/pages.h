// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef PAGES_H
#define PAGES_H

#include "ui.h"

// The pages of the user interface

/**
 * @brief Returns the description of a page
 */
const ui_page_t *pages_get(ui_page_id_t page);

/**
 * @brief Returns the page after a restart
 * @return The calibration without a stored one, the setup without credentials for the Wi-Fi, otherwise the main page
 */
ui_page_id_t pages_first(void);

#endif // PAGES_H
