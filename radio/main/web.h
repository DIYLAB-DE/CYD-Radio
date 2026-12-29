// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef WEB_H
#define WEB_H

#include <stdbool.h>

// Web interface. While the setup of the Wi-Fi is running, the server only delivers the page for that. Otherwise it delivers the page for operating the radio.

/**
 * @brief Starts the web server on port 80, it then runs until the board is switched off
 * @return false if there is not enough memory
 *
 * Needs net_init() and stations_init().
 */
bool web_start(void);

#endif // WEB_H
