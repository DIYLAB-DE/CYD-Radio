// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef TOUCH_H
#define TOUCH_H

#include <stdbool.h>
#include <stdint.h>
#include "board.h"

// Resistive touch with the XPT2046. The connection (own lines or SPI bus of the display) comes from the board table.

#define TOUCH_CALIB_VERSION 1    ///< version of touch_calib_t in the NVS
#define TOUCH_CALIB_POINTS  4    ///< number of calibration points
#define TOUCH_RAW_MAX       4095 ///< largest raw value

/**
 * @brief A measurement of the touch
 */
typedef struct
{
    uint16_t x;        ///< raw value of the X plate, median of several measurements
    uint16_t y;        ///< raw value of the Y plate, median of several measurements
    uint16_t z1;       ///< first pressure measurement, close to 0 without contact
    uint16_t z2;       ///< second pressure measurement, close to 4095 without contact
    uint16_t pressure; ///< pressure calculated from z1 and z2, 0 without contact
    bool pressed;      ///< pressure is high enough and the position is stable
} touch_sample_t;

/**
 * @brief Conversion of raw values into pixels
 *
 * A mirrored axis has its larger raw value at pixel 0. The edges are those of the picture that is not rotated.
 */
typedef struct
{
    uint8_t version; ///< TOUCH_CALIB_VERSION
    uint8_t swap;    ///< 1 if the Y plate supplies the horizontal position
    int16_t left;    ///< raw value at the left edge of the picture
    int16_t right;   ///< raw value at the right edge
    int16_t top;     ///< raw value at the top edge
    int16_t bottom;  ///< raw value at the bottom edge
} touch_calib_t;

/**
 * @brief A calibration point: where the cross was and what was measured there
 */
typedef struct
{
    int x;     ///< horizontal position of the cross in pixels
    int y;     ///< vertical position of the cross in pixels
    int raw_x; ///< measured raw value of the X plate
    int raw_y; ///< measured raw value of the Y plate
} touch_point_t;

/**
 * @brief Queries the temperature sensor of a touch controller by operating the pins directly
 * @param p Lines to be tried. Clock, data and chip select must already be outputs, chip select high
 * @return Measured values, `ok` is set if a touch controller answers
 *
 * Works without contact. Only allowed before the SPI bus is in operation on the same pins.
 */
touch_probe_t touch_probe(const touch_pins_t *p);

/**
 * @brief Brings the touch into operation and loads the calibration
 *
 * Needs board_init(). If the touch is connected to the SPI bus of the display, lcd_init() must have run before.
 */
void touch_init(void);

/**
 * @brief Measures position and pressure
 * @param t Destination
 *
 * Takes about one millisecond and blocks for that time. Call it only from the task that also draws, both can share the bus.
 */
void touch_read(touch_sample_t *t);

/**
 * @brief Returns the level of the interrupt line
 * @return 0 while the glass is touched
 */
int touch_irq_level(void);

/**
 * @brief Returns whether a stored calibration is in use
 */
bool touch_calibrated(void);

/**
 * @brief Converts raw values into pixels of the visible picture, limited to its size
 * @param t Measurement
 * @param x Destination for the horizontal position
 * @param y Destination for the vertical position
 *
 * Without a calibration, typical values are used, the result is then only a rough estimate.
 */
void touch_map(const touch_sample_t *t, int *x, int *y);

/**
 * @brief Calculates a calibration from four points and stores it
 * @param points Points in the order top left, top right, bottom right, bottom left
 * @return false if the points do not fit together. The previous calibration then remains valid
 *
 * Swapped and mirrored axes are determined from the points. The points refer to the visible picture, the calibration is stored for the picture that is not rotated and applies to both positions.
 */
bool touch_calibrate(const touch_point_t points[TOUCH_CALIB_POINTS]);

/**
 * @brief Deletes the stored calibration
 */
void touch_calib_clear(void);

#endif // TOUCH_H
