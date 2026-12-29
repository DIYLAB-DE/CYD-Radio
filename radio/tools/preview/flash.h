// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#ifndef FLASH_H
#define FLASH_H

#include <stdint.h>

#define FLASH_SIZE 0x10000 ///< bytes of the partition

// Replaces the partition of the station list. Writing only clears bits, and only whole sectors can be erased.

/**
 * @brief Content of the flash, shared with child processes
 */
extern uint8_t *g_flash;

/**
 * @brief Creates an erased flash
 */
void flash_create(void);

/**
 * @brief Interrupts the power during an access to the flash
 * @param steps Accesses still completed. A step is a written byte or an erased sector, a negative number never interrupts
 * @param off Is called at the interruption, must not return
 *
 * The byte or the sector at the interruption is left behind half done.
 */
void flash_power_off_after(long steps, void (*off)(void));

/**
 * @brief Returns the number of steps since the start of the program
 */
long flash_steps(void);

#endif // FLASH_H
