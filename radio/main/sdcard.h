// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef SDCARD_H
#define SDCARD_H

#include "ff.h"

// Card slot of the board. The card is only read, never written to and never formatted.

/**
 * @brief Result of the last check
 */
typedef enum
{
    SD_CHECKING,   ///< the check has not finished yet
    SD_NONE,       ///< no card answers
    SD_UNREADABLE, ///< a card answers, but its file system cannot be read
    SD_READABLE    ///< the card can be read
} sd_state_t;

/**
 * @brief Brings the SPI bus of the card into operation
 *
 * Needs board_init(). Must run before other tasks use the display, it interrupts running transfers on the other SPI bus.
 */
void sdcard_init(void);

/**
 * @brief Mounts the card
 * @param fs File system, in memory that the DMA unit reaches. Must stay valid until sdcard_close()
 * @return SD_READABLE if the card can be used now, otherwise SD_NONE or SD_UNREADABLE
 *
 * Paths have no prefix, the root is "". Takes about 1 KB of the heap. If the card is in use, waits until it is released.
 */
sd_state_t sdcard_open(FATFS *fs);

/**
 * @brief Releases the card. All files must be closed
 */
void sdcard_close(void);

/**
 * @brief Mounts the card, counts its MP3 files and releases it again
 *
 * Blocks for up to several seconds, depending on the number of files. Needs sdcard_init().
 */
void sdcard_check(void);

/**
 * @brief Returns the result of the last check
 */
sd_state_t sdcard_state(void);

/**
 * @brief Returns the number of MP3 files found by the last check
 */
int sdcard_mp3_files(void);

/**
 * @brief Returns a number that stands for the mounted card and its content. It changes with another card and after a computer has written to this one
 */
uint32_t sdcard_mark(void);

/**
 * @brief Returns the number of MP3 files on the mounted card, 0 if the last check has not counted all of them or was for another card
 */
int sdcard_titles(void);

#endif // SDCARD_H
