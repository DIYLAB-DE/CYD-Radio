// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/dac_ll.h"
#include "soc/dac_channel.h"
#include "soc/uart_pins.h"

#include "board.h"
#include "lcd.h"
#include "settings.h"
#include "touch.h"

#define LCD_CMD_SWRESET 0x01     ///< software reset
#define LCD_CMD_ID      0x04     ///< display identification, answered by the ST7789
#define LCD_CMD_ID4     0xD3     ///< controller identification, answered by the ILI9341
#define LCD_CMD_INDEX   0xD9     ///< index register of the ILI9341, selects the byte of the next answer
#define LCD_INDEX_ON    0x10     ///< switches the index register on, the lower bits contain the number of the byte
#define NO_DATA         (-1)     ///< command without data
#define ILI9341_PATTERN 0x9341   ///< part of the answer to 0xD3
#define ILI9341_BITS    16       ///< length of the pattern
#define ST7789_PATTERN  0x858552 ///< answer to 0x04
#define ST7789_BITS     24       ///< length of the pattern
#define ID_BITS         64       ///< clocks per identification query
#define LCD_RESET_MS    150      ///< waiting time after a reset, the data sheets require 120 ms before leaving sleep mode
#define HALF_CLOCK_US   1        ///< half a clock period when operating the pins directly
#define PULLUP_PIN_MAX  33       ///< the inputs above have no internal pull-up

#define CONSOLE_END_MS 100 ///< longest wait for the end of the console output before its pin is handed over

static const char *TAG = "board";
static board_info_t s_info;

// The display pins are identical on all boards, the detection relies on that
static const board_t s_boards[BOARD_COUNT] = {
    [BOARD_CYD28] = {
        .name = "ESP32-2432S028R",
        .size = "2,8 Zoll",
        .lcd_sclk = 14,
        .lcd_mosi = 13,
        .lcd_miso = 12,
        .lcd_cs = 15,
        .lcd_dc = 2,
        .backlight = { 21, PIN_NONE },
        .touch = { .sclk = 25, .mosi = 32, .miso = 39, .cs = 33, .irq = 36 },
        .touch_shared = false,
        .led = { 4, 16, 17 },
        .amplifier = 26,
        .i2s = { .bclk = 22, .lrc = 27, .din = 1 },
        .sd = { .sclk = 18, .mosi = 23, .miso = 19, .cs = 5 },
    },
    [BOARD_CYD24] = {
        .name = "ESP32-2432S024R",
        .size = "2,4 Zoll",
        .lcd_sclk = 14,
        .lcd_mosi = 13,
        .lcd_miso = 12,
        .lcd_cs = 15,
        .lcd_dc = 2,
        .backlight = { 27, 21 },
        .touch = { .sclk = 14, .mosi = 13, .miso = 12, .cs = 33, .irq = 36 },
        .touch_shared = true,
        .led = { 4, 16, 17 },
        .amplifier = 26,
        .i2s = { .bclk = 22, .lrc = 21, .din = 1 },
        .sd = { .sclk = 18, .mosi = 23, .miso = 19, .cs = 5 },
    },
};

// ===================================================================
// Detection
// ===================================================================

static void pin_output(int pin, int level)
{
    gpio_reset_pin(pin);
    gpio_set_level(pin, level);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
}

// An open line reads as 1 through the pull-up and is thus distinguishable from a display that answers with zeros.
static void pin_input(int pin)
{
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    if (pin <= PULLUP_PIN_MAX)
        gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
}

// Sends one byte. With release set, MOSI becomes an input before the last falling edge, because the display starts to answer with it.
static void lcd_byte(const board_t *b, uint8_t value, int dc, bool release)
{
    gpio_set_level(b->lcd_dc, dc);
    for (int bit = 7; bit >= 0; bit--)
    {
        gpio_set_level(b->lcd_mosi, (value >> bit) & 1);
        esp_rom_delay_us(HALF_CLOCK_US);
        gpio_set_level(b->lcd_sclk, 1);
        esp_rom_delay_us(HALF_CLOCK_US);
        if (bit == 0 && release)
        {
            gpio_set_direction(b->lcd_mosi, GPIO_MODE_INPUT);
        }
        gpio_set_level(b->lcd_sclk, 0);
    }
}

// Sends a command with one byte of data, with NO_DATA without data.
static void lcd_command(const board_t *b, uint8_t cmd, int data)
{
    gpio_set_level(b->lcd_cs, 0);
    lcd_byte(b, cmd, 0, false);
    if (data != NO_DATA)
        lcd_byte(b, (uint8_t)data, 1, false);
    gpio_set_level(b->lcd_cs, 1);
}

// Sends a command and records what the display puts on MISO and MOSI afterwards.
static void lcd_query(const board_t *b, uint8_t cmd, uint64_t id[BOARD_ID_SOURCES])
{
    id[0] = id[1] = 0;
    gpio_set_level(b->lcd_cs, 0);
    lcd_byte(b, cmd, 0, true);
    gpio_set_level(b->lcd_dc, 1);
    for (int i = 0; i < ID_BITS; i++)
    {
        esp_rom_delay_us(HALF_CLOCK_US);
        id[0] = (id[0] << 1) | (uint64_t)gpio_get_level(b->lcd_miso);
        id[1] = (id[1] << 1) | (uint64_t)gpio_get_level(b->lcd_mosi);
        gpio_set_level(b->lcd_sclk, 1);
        esp_rom_delay_us(HALF_CLOCK_US);
        gpio_set_level(b->lcd_sclk, 0);
    }
    gpio_set_level(b->lcd_cs, 1);
    gpio_set_direction(b->lcd_mosi, GPIO_MODE_OUTPUT);
}

// Reads an answer byte by byte through the index register of the ILI9341 and joins the bytes. In 4-wire mode the controller only outputs its extended registers this way.
static void lcd_query_indexed(const board_t *b, uint8_t cmd, uint64_t id[BOARD_ID_SOURCES])
{
    uint64_t part[BOARD_ID_SOURCES];
    id[0] = id[1] = 0;
    for (int i = 0; i < ID_BITS / 8; i++)
    {
        lcd_command(b, LCD_CMD_INDEX, LCD_INDEX_ON + i);
        lcd_query(b, cmd, part);
        id[0] = (id[0] << 8) | (part[0] >> (ID_BITS - 8));
        id[1] = (id[1] << 8) | (part[1] >> (ID_BITS - 8));
    }
    lcd_command(b, LCD_CMD_INDEX, 0);
}

// Searches for a bit pattern at any offset.
static bool find_bits(uint64_t word, uint32_t pattern, int bits)
{
    const uint64_t mask = (1ULL << bits) - 1;
    for (int shift = 0; shift <= ID_BITS - bits; shift++)
    {
        if (((word >> shift) & mask) == pattern)
        {
            return true;
        }
    }
    return false;
}

static void log_id(const char *name, const uint64_t id[BOARD_ID_SOURCES])
{
    char miso[24], mosi[24];
    board_id_text(id[0], miso, sizeof miso);
    board_id_text(id[1], mosi, sizeof mosi);
    ESP_LOGI(TAG, "Display %s: MISO %s | MOSI %s", name, miso, mosi);
}

// Evaluates both identification words. Returns false if neither line contains a known identification.
static bool evaluate_panel(void)
{
    for (int line = 0; line < BOARD_ID_SOURCES; line++)
    {
        bool ili = find_bits(s_info.id_d3[line], ILI9341_PATTERN, ILI9341_BITS);
        bool st = find_bits(s_info.id_04[line], ST7789_PATTERN, ST7789_BITS);
        if (ili != st)
        {
            s_info.panel = ili ? PANEL_ILI9341 : PANEL_ST7789;
            s_info.panel_source = SOURCE_MEASURED;
            s_info.panel_answers = true;
            s_info.panel_on_mosi = line == 1;
            return true;
        }
    }
    return false;
}

static void detect_panel(void)
{
    const board_t *b = &s_boards[BOARD_CYD28];
    pin_output(b->lcd_cs, 1);
    pin_output(b->touch.cs, 1);
    pin_output(b->lcd_sclk, 0);
    pin_output(b->lcd_dc, 1);
    pin_input(b->lcd_miso);
    pin_input(b->lcd_mosi);
    gpio_set_direction(b->lcd_mosi, GPIO_MODE_OUTPUT);
    lcd_command(b, LCD_CMD_SWRESET, NO_DATA);
    vTaskDelay(pdMS_TO_TICKS(LCD_RESET_MS));

    s_info.panel = PANEL_ILI9341;
    s_info.panel_source = SOURCE_ASSUMED;
    lcd_query(b, LCD_CMD_ID, s_info.id_04);
    log_id("0x04", s_info.id_04);
    lcd_query(b, LCD_CMD_ID4, s_info.id_d3);
    log_id("0xD3", s_info.id_d3);
    if (!evaluate_panel())
    {
        lcd_query_indexed(b, LCD_CMD_ID4, s_info.id_d3);
        log_id("0xD3 byteweise", s_info.id_d3);
        evaluate_panel();
    }
}

static void detect_board(void)
{
    int answers = 0;
    s_info.board = &s_boards[BOARD_CYD28];
    s_info.board_source = SOURCE_ASSUMED;
    for (int i = 0; i < BOARD_COUNT; i++)
    {
        const touch_pins_t *p = &s_boards[i].touch;
        pin_output(s_boards[i].lcd_cs, 1);
        pin_output(p->cs, 1);
        pin_output(p->sclk, 0);
        pin_output(p->mosi, 0);
        pin_input(p->miso);
        s_info.touch[i] = touch_probe(p);
        ESP_LOGI(TAG, "Touch an CLK %d, MOSI %d, MISO %d: TEMP0 %u, TEMP1 %u -> %s", p->sclk, p->mosi, p->miso,
                 s_info.touch[i].temp0, s_info.touch[i].temp1, s_info.touch[i].ok ? "antwortet" : "keine Antwort");
        if (s_info.touch[i].ok)
        {
            answers++;
            s_info.board = &s_boards[i];
        }
        // The lines may have another purpose on the board that is actually connected
        gpio_reset_pin(p->sclk);
        gpio_reset_pin(p->mosi);
    }
    if (answers == 1)
        s_info.board_source = SOURCE_MEASURED;
    else
        s_info.board = &s_boards[BOARD_CYD28];
}

// Values set by hand take precedence over the measurement.
static void apply_settings(void)
{
    int board = settings_board();
    if (board >= 0 && board < BOARD_COUNT)
    {
        s_info.board = &s_boards[board];
        s_info.board_source = SOURCE_FIXED;
    }
    int panel = settings_panel();
    if (panel >= 0 && panel < PANEL_COUNT)
    {
        s_info.panel = (panel_t)panel;
        s_info.panel_source = SOURCE_FIXED;
    }
}

void board_amplifier_off(void)
{
    // Runs before the detection and therefore covers the pins of all boards
    for (int i = 0; i < BOARD_COUNT; i++)
    {
        const gpio_config_t cfg = { .pin_bit_mask = 1ULL << s_boards[i].amplifier, .mode = GPIO_MODE_OUTPUT };
        // The internal DAC keeps its level across a restart of the processor and would work against the output
        if (s_boards[i].amplifier == DAC_CHAN0_GPIO_NUM)
            dac_ll_power_down(DAC_CHAN_0);
        else if (s_boards[i].amplifier == DAC_CHAN1_GPIO_NUM)
            dac_ll_power_down(DAC_CHAN_1);
        gpio_set_level(s_boards[i].amplifier, 0);
        gpio_config(&cfg);
    }
}

void board_init(void)
{
    detect_panel();
    detect_board();
    apply_settings();
    ESP_LOGI(TAG, "Board %s (%s), Display %s (%s)", s_info.board->name, board_source_name(s_info.board_source),
             board_panel_name(s_info.panel), board_source_name(s_info.panel_source));
    if (s_info.board_source == SOURCE_ASSUMED)
        ESP_LOGW(TAG, "Board nicht eindeutig erkannt, mit \"board 28\" oder \"board 24\" festlegen");
    if (s_info.panel_source == SOURCE_ASSUMED)
        ESP_LOGW(TAG, "Display nicht eindeutig erkannt, mit \"display ili\" oder \"display st\" festlegen");

    for (int i = 0; i < BOARD_LEDS; i++)
        pin_output(s_info.board->led[i], 1);
}

// ===================================================================
// Queries and lines with two purposes
// ===================================================================

const board_info_t *board_info(void)
{
    return &s_info;
}

const char *board_panel_name(panel_t panel)
{
    return panel == PANEL_ST7789 ? "ST7789" : "ILI9341";
}

const char *board_source_name(board_source_t source)
{
    switch (source)
    {
    case SOURCE_MEASURED: return "gemessen";
    case SOURCE_FIXED: return "von Hand festgelegt";
    default: return "angenommen";
    }
}

void board_id_text(uint64_t id, char *out, int size)
{
    int n = 0;
    for (int shift = ID_BITS - 8; shift >= 0 && n < size; shift -= 8)
        n += snprintf(out + n, (size_t)(size - n), n ? " %02X" : "%02X", (unsigned)(id >> shift) & 0xFF);
}

void board_i2s_pins(bool use)
{
    const board_t *b = s_info.board;
    const int8_t pins[] = { b->i2s.bclk, b->i2s.lrc, b->i2s.din };
    if (use && b->i2s.din == U0TXD_GPIO_NUM)
    {
        ESP_LOGI(TAG, "GPIO%d geht an den DAC, bis zu dessen Ende ist die Konsole stumm", b->i2s.din);
        fflush(stdout);
        uart_wait_tx_done(UART_NUM_0, pdMS_TO_TICKS(CONSOLE_END_MS));
    }
    for (size_t i = 0; i < sizeof pins; i++)
        gpio_reset_pin(pins[i]);
    if (use)
        return;
    if (b->i2s.din == U0TXD_GPIO_NUM)
    {
        uart_set_pin(UART_NUM_0, b->i2s.din, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        printf("\n"); // ends the unreadable line that the audio data has left on the receiving side
    }
    for (int i = 0; i < BACKLIGHT_PINS; i++)
    {
        if (b->backlight[i] == b->i2s.lrc)
        {
            lcd_backlight_pin(i, true);
        }
    }
}
