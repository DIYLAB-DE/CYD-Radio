// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef LCD_H
#define LCD_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Brings the display into operation
 *
 * Needs board_init(). Controller, pins and backlight come from the board table, the colour settings and the rotation from settings.h. Initialises the SPI bus SPI2_HOST, which the touch may share.
 */
void lcd_init(void);

/**
 * @brief Applies the stored colour settings and the stored rotation of the picture
 *
 * Colours take effect on the picture shown. After a change of the rotation, the picture must be drawn again, the display memory keeps its content.
 */
void lcd_apply_colors(void);

/**
 * @brief Sets the brightness of the backlight on all possible pins
 * @param percent Brightness from 0 to 100
 */
void lcd_backlight(int percent);

/**
 * @brief Switches off a single backlight pin or returns it to the set brightness, even if it had another purpose in the meantime
 * @param index Index in `backlight` of the board table
 * @param on false switches the pin off
 */
void lcd_backlight_pin(int index, bool on);

/**
 * @brief Reads one row of pixels back from the display memory
 * @param y Row from 0, counted from the top of the visible picture
 * @param px Destination for `LCD_WIDTH` pixels in RGB565, low byte first
 * @return false if the transfer fails
 *
 * Returns the content of the display memory. Inversion and the swapping of red and blue only take effect on the glass and are not included. Takes about 3 ms and blocks for that time. Call it only from the task that also draws, both share the bus.
 */
bool lcd_read_row(int y, uint16_t *px);

#endif // LCD_H
