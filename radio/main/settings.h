// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "touch.h"

// Values stored in the NVS. Every change is written immediately. The Bluetooth device is read from the NVS, all other values come from memory.

#define SETTINGS_AUTO      (-1) ///< board or display controller is determined by measurement
#define SETTINGS_DAC_START 7    ///< highest volume step of the DAC after a restart, 4.3 % of full scale

#define SETTINGS_ZONE_DEFAULT   0   ///< time zone before the first change: Central Europe
#define SETTINGS_BRIGHTNESS_MIN 10  ///< lowest brightness in percent, the picture stays readable
#define SETTINGS_BRIGHTNESS_MAX 100 ///< highest brightness in percent

/**
 * @brief Opens the NVS and loads all values
 *
 * Must run before all other modules. An unreadable NVS is erased and created again.
 */
void settings_init(void);

/**
 * @brief Returns whether the picture is shown inverted
 */
bool settings_invert(void);

/**
 * @brief Stores the inversion of the picture
 */
void settings_set_invert(bool on);

/**
 * @brief Returns whether red and blue are swapped
 */
bool settings_swap_rb(void);

/**
 * @brief Stores the swapping of red and blue
 */
void settings_set_swap_rb(bool on);

/**
 * @brief Returns whether the picture is rotated by 180 degrees
 */
bool settings_rotated(void);

/**
 * @brief Stores the rotation of the picture by 180 degrees
 */
void settings_set_rotated(bool on);

/**
 * @brief Returns whether the SD card is played in random order
 */
bool settings_shuffle(void);

/**
 * @brief Stores whether the SD card is played in random order
 */
void settings_set_shuffle(bool on);

/**
 * @brief Returns the board set by hand
 * @return Value from board_id_t or SETTINGS_AUTO
 */
int settings_board(void);

/**
 * @brief Stores the board set by hand, effective after a restart
 * @param board Value from board_id_t or SETTINGS_AUTO
 */
void settings_set_board(int board);

/**
 * @brief Returns the display controller set by hand
 * @return Value from panel_t or SETTINGS_AUTO
 */
int settings_panel(void);

/**
 * @brief Stores the display controller set by hand, effective after a restart
 * @param panel Value from panel_t or SETTINGS_AUTO
 */
void settings_set_panel(int panel);

/**
 * @brief Loads the calibration of the touch
 * @param c Destination, unchanged if nothing is stored
 * @return false if nothing is stored
 */
bool settings_calib(touch_calib_t *c);

/**
 * @brief Stores or deletes the calibration of the touch
 * @param c Calibration, NULL deletes the stored one
 */
void settings_set_calib(const touch_calib_t *c);

/**
 * @brief Returns the language of the display and the web interface
 * @return Value from text_lang_t, English before the first change
 */
int settings_language(void);

/**
 * @brief Stores the language of the display and the web interface
 * @param language Value from text_lang_t
 */
void settings_set_language(int language);

/**
 * @brief Returns the brightness of the display
 * @return Percentage from `SETTINGS_BRIGHTNESS_MIN` to `SETTINGS_BRIGHTNESS_MAX`, 80 before the first change
 */
int settings_brightness(void);

/**
 * @brief Stores the brightness of the display
 */
void settings_set_brightness(int percent);

/**
 * @brief Returns the time zone
 * @return Identifier as stored, `SETTINGS_ZONE_DEFAULT` before the first change
 */
int settings_zone(void);

/**
 * @brief Stores the time zone
 * @param id Identifier from 0 to 127
 */
void settings_set_zone(int id);

/**
 * @brief Returns the output for the sound
 * @return Value from audio_output_t, Bluetooth before the first change
 */
int settings_output(void);

/**
 * @brief Stores the output for the sound
 * @param output Value from audio_output_t, not OUT_NONE
 */
void settings_set_output(int output);

/**
 * @brief Returns the slot of the station selected last
 * @return Slot from 0 as stored, the caller checks it
 */
int settings_station(void);

/**
 * @brief Stores the slot of the selected station
 */
void settings_set_station(int slot);

/**
 * @brief Returns the volume of an output after a restart
 * @param output Value from audio_output_t, not OUT_NONE
 * @return Step from 0 to `VOLUME_MAX`, before the first change 8 for Bluetooth and `SETTINGS_DAC_START` for the DAC
 */
int settings_volume(int output);

/**
 * @brief Stores the volume of an output after a restart, an unchanged step is not written
 */
void settings_set_volume(int output, int step);

/**
 * @brief Loads the selected Bluetooth device
 * @param bda Receives the device address
 * @param name Receives the name, "" if none is stored
 * @param size Size of `name`
 * @return false if no device is stored
 */
bool settings_bt_peer(uint8_t bda[6], char *name, size_t size);

/**
 * @brief Stores the selected Bluetooth device
 */
void settings_set_bt_peer(const uint8_t bda[6], const char *name);

/**
 * @brief Deletes the stored Bluetooth device
 */
void settings_clear_bt_peer(void);

#endif // SETTINGS_H
