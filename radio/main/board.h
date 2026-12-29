// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

// Everything that differs between the supported boards, and the detection of the boards by measurement

#define APP_NAME    "CYD-Radio" ///< name of the radio on the display, as a Bluetooth device, as its own Wi-Fi network and in the log
#define APP_VERSION "v26.12.29" ///< firmware version: v<YY>.<M>.<D>[.<R>], the release date without leading zeros, R counts further releases on the same day from 1

#define VOLUME_MAX 20 ///< highest volume step, 0 is silence

#define PIN_NONE         (-1) ///< entry in the board table without a pin
#define BACKLIGHT_PINS   2    ///< highest number of possible backlight pins of a board
#define BOARD_LEDS       3    ///< pins of the RGB LED
#define BOARD_ID_SOURCES 2    ///< lines on which the display can answer: 0 = MISO, 1 = MOSI

/**
 * @brief Supported boards, at the same time the index in the board table
 */
typedef enum
{
    BOARD_CYD28, ///< ESP32-2432S028R, 2.8 inch
    BOARD_CYD24, ///< ESP32-2432S024R, 2.4 inch
    BOARD_COUNT  ///< number of supported boards
} board_id_t;

/**
 * @brief Display controllers
 */
typedef enum
{
    PANEL_ILI9341, ///< ILI9341
    PANEL_ST7789,  ///< ST7789
    PANEL_COUNT    ///< number of supported controllers
} panel_t;

/**
 * @brief Origin of a statement about the hardware
 */
typedef enum
{
    SOURCE_MEASURED, ///< the chip has answered unambiguously
    SOURCE_ASSUMED,  ///< no unambiguous answer, the most common variant is assumed
    SOURCE_FIXED     ///< set by hand
} board_source_t;

/**
 * @brief Lines of the touch controller
 */
typedef struct
{
    int8_t sclk; ///< clock
    int8_t mosi; ///< data to the touch controller
    int8_t miso; ///< data from the touch controller
    int8_t cs;   ///< chip select, active low
    int8_t irq;  ///< low while the glass is touched
} touch_pins_t;

/**
 * @brief Lines for an external DAC
 */
typedef struct
{
    int8_t bclk; ///< bit clock
    int8_t lrc;  ///< word clock, low for the left channel
    int8_t din;  ///< data to the DAC
} i2s_pins_t;

/**
 * @brief Lines of the card slot
 */
typedef struct
{
    int8_t sclk; ///< clock
    int8_t mosi; ///< data to the card
    int8_t miso; ///< data from the card
    int8_t cs;   ///< chip select, active low
} sd_pins_t;

/**
 * @brief Description of a board
 */
typedef struct
{
    const char *name;                 ///< type designation
    const char *size;                 ///< size of the display as text
    int8_t lcd_sclk;                  ///< display clock
    int8_t lcd_mosi;                  ///< data to the display
    int8_t lcd_miso;                  ///< data from the display
    int8_t lcd_cs;                    ///< chip select of the display, active low
    int8_t lcd_dc;                    ///< low for a command, high for data
    int8_t backlight[BACKLIGHT_PINS]; ///< possible backlight pins, active high, unused entries are PIN_NONE
    touch_pins_t touch;               ///< lines of the touch controller
    bool touch_shared;                ///< true if the touch controller is connected to the SPI bus of the display
    int8_t led[BOARD_LEDS];           ///< RGB LED, active low, not used and always off
    int8_t amplifier;                 ///< input of the amplifier for the speaker plug, not used and always low
    i2s_pins_t i2s;                   ///< lines for an external DAC, some of them have a second purpose
    sd_pins_t sd;                     ///< lines of the card slot
} board_t;

/**
 * @brief Answer of the temperature sensor in the touch controller
 */
typedef struct
{
    uint16_t temp0; ///< diode voltage at low current, raw value with 12 bits
    uint16_t temp1; ///< diode voltage at high current, clearly above temp0
    bool ok;        ///< both values are plausible and stable
} touch_probe_t;

/**
 * @brief Result of the detection
 *
 * The identification words contain the first 64 bits after the command, first bit at the top. Dummy clocks shift the actual identification by an unknown number of bits.
 */
typedef struct
{
    const board_t *board;             ///< detected, assumed or fixed board
    board_source_t board_source;      ///< origin of `board`
    panel_t panel;                    ///< display controller
    board_source_t panel_source;      ///< origin of `panel`
    bool panel_answers;               ///< the display has answered with a known identification
    bool panel_on_mosi;               ///< the display answers on MOSI instead of MISO
    uint64_t id_d3[BOARD_ID_SOURCES]; ///< answer to command 0xD3, by line. Read byte by byte if the display does not answer directly
    uint64_t id_04[BOARD_ID_SOURCES]; ///< answer to command 0x04, by line
    touch_probe_t touch[BOARD_COUNT]; ///< answer of the touch controller on the lines of the respective board
} board_info_t;

/**
 * @brief Holds the input of the amplifier on the board at 0 V, so that it stays silent
 *
 * Belongs at the very beginning, needs no other module. Also ends a level that an earlier firmware has left at the pin.
 */
void board_amplifier_off(void);

/**
 * @brief Detects board and display by measurement
 *
 * Operates the pins directly and must therefore run before lcd_init() and touch_init(). Resets the display. Needs settings_init() for values set by hand. Afterwards the RGB LED is off.
 */
void board_init(void);

/**
 * @brief Returns the result of the detection
 */
const board_info_t *board_info(void);

/**
 * @brief Returns the name of a display controller
 */
const char *board_panel_name(panel_t panel);

/**
 * @brief Returns the origin of a statement as German text
 */
const char *board_source_name(board_source_t source);

/**
 * @brief Writes an identification word as eight hexadecimal bytes
 * @param id Word from board_info_t
 * @param out Destination
 * @param size Size of the destination, 24 bytes are enough
 */
void board_id_text(uint64_t id, char *out, int size);

/**
 * @brief Hands over the lines for an external DAC
 * @param use true releases the pins from their other purpose, false returns them to it
 *
 * The data line is the transmit line of the serial console at the same time. What the console outputs in the meantime is lost, it still receives commands. The word clock can be a backlight pin, which then returns to the set brightness.
 */
void board_i2s_pins(bool use);

#endif // BOARD_H
