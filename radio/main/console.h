// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef CONSOLE_H
#define CONSOLE_H

/**
 * @brief Starts the remote control on the serial port (115200 baud)
 *
 * The command `h` lists all commands. Needs ui_start(), all commands are executed in the controller task.
 */
void console_start(void);

#endif // CONSOLE_H
