// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef GFX_H
#define GFX_H

#include <stdint.h>
#include "fonts.h"

// Small drawing layer: filled areas, rounded areas and anti-aliased text. Draws in strips through a fixed buffer of 2.5 KB, a frame buffer is not needed.

#define LCD_WIDTH  320 ///< width of the picture in landscape format
#define LCD_HEIGHT 240 ///< height of the picture in landscape format

#define TO_BITS(v, max) (((v) * (max) + 127) / 255)                                               ///< rounds a colour value from 0 to 255 to the range from 0 to max
#define RGB(r, g, b)    ((uint16_t)(TO_BITS(r, 31) << 11 | TO_BITS(g, 63) << 5 | TO_BITS(b, 31))) ///< colour in RGB565

/**
 * @brief Alignment of a text in its field
 */
enum
{
    ALIGN_LEFT,
    ALIGN_CENTER,
    ALIGN_RIGHT
};

/**
 * @brief Transfers a rectangle to the display
 * @param x Left edge
 * @param y Top edge
 * @param w Width
 * @param h Height
 * @param px Pixels in RGB565, high byte first
 *
 * Provided by the display driver. Must complete synchronously, the buffer is reused right afterwards. A rectangle that continues the previous one downwards with the same left edge and width costs the least.
 */
void lcd_blit(int x, int y, int w, int h, const uint16_t *px);

/**
 * @brief Fills a rectangle with one colour
 */
void gfx_fill(int x, int y, int w, int h, uint16_t color);

/**
 * @brief Fills a rectangle with rounded corners
 * @param x Left edge
 * @param y Top edge
 * @param w Width
 * @param h Height
 * @param r Radius of the corners, at most half of the shorter side
 * @param fg Colour of the area
 * @param bg Background colour behind the corners
 */
void gfx_round(int x, int y, int w, int h, int r, uint16_t fg, uint16_t bg);

/**
 * @brief Draws a row of equal areas with rounded corners, including the gaps between them and behind the last one
 * @param x Left edge
 * @param y Top edge
 * @param w Width of an area
 * @param h Height
 * @param r Radius of the corners, at most half of the shorter side
 * @param pitch Distance between the left edges of two areas
 * @param count Number of areas
 * @param colors Colour of every area
 * @param bg Background colour
 */
void gfx_round_row(int x, int y, int w, int h, int r, int pitch, int count, const uint16_t *colors, uint16_t bg);

/**
 * @brief Draws a horizontal bar with round ends
 * @param x Left edge
 * @param y Top edge
 * @param w Width
 * @param h Height
 * @param filled Width of the filled part from the left, 0 for none
 * @param fg Colour of the filled part
 * @param track Colour of the remaining part
 * @param bg Background colour behind the ends
 */
void gfx_bar(int x, int y, int w, int h, int filled, uint16_t fg, uint16_t track, uint16_t bg);

/**
 * @brief Draws only the part of a bar from gfx_bar() that looks different after a change
 * @param before Width of the filled part so far, 0 or at least `h` like `filled`
 */
void gfx_bar_change(int x, int y, int w, int h, int before, int filled, uint16_t fg, uint16_t track, uint16_t bg);

/**
 * @brief Returns the width of a text in pixels
 * @param f Font
 * @param s Text in UTF-8
 */
int gfx_text_width(const font_t *f, const char *s);

/**
 * @brief Returns the baseline for which capital letters stand in the vertical centre of a field
 * @param f Font
 * @param y Top edge of the field
 * @param h Height of the field
 */
int gfx_middle(const font_t *f, int y, int h);

/**
 * @brief Draws a line of text into a field
 * @param x Left edge of the field
 * @param y Top edge of the field
 * @param w Width of the field
 * @param h Height of the field
 * @param base Baseline of the text, counted from the top of the picture
 * @param f Font
 * @param fg Text colour
 * @param bg Background colour
 * @param align ALIGN_LEFT, ALIGN_CENTER or ALIGN_RIGHT
 * @param s Text in UTF-8
 *
 * The rest of the field is filled with `bg`. Text that is too long ends with "...".
 */
void gfx_text(int x, int y, int w, int h, int base, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s);

/**
 * @brief Draws an icon in the centre of a field
 * @param x Left edge of the field
 * @param y Top edge of the field
 * @param w Width of the field
 * @param h Height of the field
 * @param f font_icons or font_status, whichever contains the icon
 * @param fg Colour of the icon
 * @param bg Background colour
 * @param icon Icon (ICON_...), an empty text only fills the field
 *
 * What is centred is the canvas of the icon. If one pixel is left over, it is on the right and at the bottom.
 */
void gfx_icon(int x, int y, int w, int h, const font_t *f, uint16_t fg, uint16_t bg, const char *icon);

/**
 * @brief Draws text with word wrapping
 * @param x Left edge of the field
 * @param y Top edge of the field
 * @param w Width of the field
 * @param line_h Height of a line
 * @param max_lines Highest number of lines
 * @param f Font
 * @param fg Text colour
 * @param bg Background colour
 * @param align ALIGN_LEFT, ALIGN_CENTER or ALIGN_RIGHT
 * @param s Text in UTF-8
 *
 * Always fills all `max_lines` lines, including empty ones. If the text does not fit, the last line ends with "...".
 */
void gfx_text_wrap(int x, int y, int w, int line_h, int max_lines, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s);

#endif // GFX_H
