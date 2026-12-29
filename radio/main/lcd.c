// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <string.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board.h"
#include "gfx.h"
#include "lcd.h"
#include "settings.h"

#define WRITE_HZ      (40 * 1000 * 1000) ///< write clock
#define READ_HZ       (2500 * 1000)      ///< read clock, the controllers permit 6 MHz at most
#define READ_PX       64                 ///< pixels per read, divides LCD_WIDTH without remainder
#define READ_PX_BYTES 3                  ///< when reading, both controllers return three bytes per pixel
#define BLIT_ROWS_MAX 8                  ///< highest number of full rows per transfer
#define BLIT_WAIT_MS  500                ///< longest wait for a transfer

// Commands common to both controllers
#define CMD_NONE    -1   ///< no command, the pixels continue the previous transfer
#define CMD_SWRESET 0x01 ///< software reset
#define CMD_SLPOUT  0x11 ///< leave sleep mode
#define CMD_INVOFF  0x20 ///< normal colours
#define CMD_INVON   0x21 ///< inverted colours
#define CMD_DISPON  0x29 ///< picture on
#define CMD_CASET   0x2A ///< select the column range
#define CMD_RASET   0x2B ///< select the row range
#define CMD_RAMWR   0x2C ///< write the display memory
#define CMD_RAMRD   0x2E ///< read the display memory
#define CMD_MADCTL  0x36 ///< memory access: mirroring, axis swap, colour order
#define CMD_COLMOD  0x3A ///< pixel format

#define MADCTL_MY  0x80 ///< mirror rows
#define MADCTL_MX  0x40 ///< mirror columns
#define MADCTL_MV  0x20 ///< swap rows and columns
#define MADCTL_BGR 0x08 ///< order blue, green, red

#define RESET_MS     150 ///< waiting time after a reset
#define SLEEP_OUT_MS 120 ///< waiting time after leaving sleep mode

#define BL_TIMER    LEDC_TIMER_0        ///< timer of the backlight
#define BL_MODE     LEDC_LOW_SPEED_MODE ///< speed mode of the backlight
#define BL_HZ       5000                ///< frequency of the brightness control
#define BL_DUTY_MAX 255                 ///< duty cycle at full brightness

/**
 * @brief A command of the initialisation with its data
 */
typedef struct
{
    uint8_t cmd;      ///< command
    uint8_t len;      ///< number of data bytes
    uint8_t data[15]; ///< data
} lcd_cmd_t;

static const char *TAG = "lcd";
static const board_t *s_board;
static esp_lcd_panel_io_handle_t s_io; ///< write access
static spi_device_handle_t s_read;     ///< second access to the same display with a lower clock
static SemaphoreHandle_t s_done;
static int s_percent;

static struct
{
    int x;              ///< left edge
    int w;              ///< width
    int y;              ///< row in which the display continues, -1 if a range has to be selected
} s_next = { .y = -1 }; ///< range that further pixels fill without a new selection

// Supply voltages, frame rate and gamma curves of the ILI9341
static const lcd_cmd_t s_init_ili9341[] = {
    { 0xCF, 3, { 0x00, 0xC1, 0x30 } },             // power control B
    { 0xED, 4, { 0x64, 0x03, 0x12, 0x81 } },       // power-on sequence
    { 0xE8, 3, { 0x85, 0x00, 0x78 } },             // driver timing A
    { 0xCB, 5, { 0x39, 0x2C, 0x00, 0x34, 0x02 } }, // power control A
    { 0xF7, 1, { 0x20 } },                         // pump ratio
    { 0xEA, 2, { 0x00, 0x00 } },                   // driver timing B
    { 0xC0, 1, { 0x23 } },                         // power control 1
    { 0xC1, 1, { 0x10 } },                         // power control 2
    { 0xC5, 2, { 0x3E, 0x28 } },                   // VCOM 1
    { 0xC7, 1, { 0x86 } },                         // VCOM 2
    { 0xB1, 2, { 0x00, 0x18 } },                   // frame rate 79 Hz
    { 0xB6, 3, { 0x08, 0x82, 0x27 } },             // scan direction of the glass
    { 0xF2, 1, { 0x00 } },                         // three-gamma function off
    { 0x26, 1, { 0x01 } },                         // gamma curve 1
    { 0xE0, 15, { 0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00 } },
    { 0xE1, 15, { 0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F } },
};

// ===================================================================
// Write access
// ===================================================================

// The board table supplies chip select, it stays under the control of this file because write and read access share it.
static void select_display(bool on)
{
    gpio_set_level(s_board->lcd_cs, !on);
}

// Called when the pixel data of an lcd_blit() has been sent completely. The driver ignores the return value, so the switch to the waiting task is requested here. Without it the task only continues with the next tick, up to 10 ms later.
static bool on_color_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_done, &woken);
    portYIELD_FROM_ISR(woken);
    return woken == pdTRUE;
}

static void send(uint8_t cmd, const uint8_t *data, int len)
{
    s_next.y = -1;
    select_display(true);
    esp_lcd_panel_io_tx_param(s_io, cmd, data, (size_t)len);
    select_display(false);
}

static void range_bytes(int first, int last, uint8_t out[4])
{
    out[0] = (uint8_t)(first >> 8);
    out[1] = (uint8_t)first;
    out[2] = (uint8_t)(last >> 8);
    out[3] = (uint8_t)last;
}

void lcd_blit(int x, int y, int w, int h, const uint16_t *px)
{
    if (!s_io)
        return;
    const bool continues = x == s_next.x && w == s_next.w && y == s_next.y;
    select_display(true);
    if (!continues)
    {
        // The range reaches down to the last row, so that further strips can follow
        uint8_t cols[4], rows[4];
        range_bytes(x, x + w - 1, cols);
        range_bytes(y, LCD_HEIGHT - 1, rows);
        esp_lcd_panel_io_tx_param(s_io, CMD_CASET, cols, sizeof cols);
        esp_lcd_panel_io_tx_param(s_io, CMD_RASET, rows, sizeof rows);
    }
    const bool sent = esp_lcd_panel_io_tx_color(s_io, continues ? CMD_NONE : CMD_RAMWR, px, (size_t)(w * h) * sizeof *px) == ESP_OK;
    if (sent)
        xSemaphoreTake(s_done, pdMS_TO_TICKS(BLIT_WAIT_MS)); // gfx reuses the buffer right away
    select_display(false);
    s_next.x = x;
    s_next.w = w;
    s_next.y = sent ? y + h : -1;
}

void lcd_apply_colors(void)
{
    // Landscape format. The two controllers scan the glass in opposite directions and are therefore mirrored differently.
    uint8_t madctl = board_info()->panel == PANEL_ST7789 ? MADCTL_MV | MADCTL_MX : MADCTL_MV | MADCTL_BGR;
    if (settings_rotated())
        madctl ^= MADCTL_MX | MADCTL_MY;
    if (settings_swap_rb())
        madctl ^= MADCTL_BGR;
    send(CMD_MADCTL, &madctl, 1);
    send(settings_invert() ? CMD_INVON : CMD_INVOFF, NULL, 0);
}

// ===================================================================
// Read access
// ===================================================================

// Sends a command with at most four bytes of data over the read access.
static bool read_cmd(uint8_t cmd, const uint8_t *data, int len)
{
    spi_transaction_t t = { .flags = SPI_TRANS_USE_TXDATA, .length = 8, .tx_data = { cmd } };
    gpio_set_level(s_board->lcd_dc, 0);
    bool ok = spi_device_polling_transmit(s_read, &t) == ESP_OK;
    gpio_set_level(s_board->lcd_dc, 1);
    if (ok && len > 0)
    {
        memcpy(t.tx_data, data, (size_t)len);
        t.length = 8 * (size_t)len;
        ok = spi_device_polling_transmit(s_read, &t) == ESP_OK;
    }
    return ok;
}

// Selects the row and reads it. Chip select must stay active from here to the last pixel, otherwise the display starts again from the beginning.
static bool read_pixels(int y, uint16_t *px)
{
    uint8_t cols[4], rows[4];
    range_bytes(0, LCD_WIDTH - 1, cols);
    range_bytes(y, y, rows);
    if (!read_cmd(CMD_CASET, cols, sizeof cols) || !read_cmd(CMD_RASET, rows, sizeof rows) || !read_cmd(CMD_RAMRD, NULL, 0))
        return false;

    // The first byte after the command is a dummy byte
    spi_transaction_t dummy = { .flags = SPI_TRANS_USE_RXDATA, .rxlength = 8 };
    if (spi_device_polling_transmit(s_read, &dummy) != ESP_OK)
        return false;
    WORD_ALIGNED_ATTR uint8_t raw[READ_PX * READ_PX_BYTES];
    for (int x = 0; x < LCD_WIDTH; x += READ_PX)
    {
        spi_transaction_t t = { .rxlength = 8 * sizeof raw, .rx_buffer = raw };
        if (spi_device_polling_transmit(s_read, &t) != ESP_OK)
            return false;
        for (int i = 0; i < READ_PX; i++)
        {
            const uint8_t *p = raw + i * READ_PX_BYTES;
            px[x + i] = RGB(p[0], p[1], p[2]);
        }
    }
    return true;
}

bool lcd_read_row(int y, uint16_t *px)
{
    if (!s_read)
        return false;
    s_next.y = -1;
    // The write access switches DC to output only during its transfers
    gpio_set_direction(s_board->lcd_dc, GPIO_MODE_OUTPUT);
    select_display(true);
    bool ok = read_pixels(y, px);
    select_display(false);
    return ok;
}

// ===================================================================
// Backlight
// ===================================================================

static void set_duty(int index, int percent)
{
    if (s_board->backlight[index] == PIN_NONE)
        return;
    ledc_set_duty(BL_MODE, (ledc_channel_t)index, (uint32_t)(BL_DUTY_MAX * percent / 100));
    ledc_update_duty(BL_MODE, (ledc_channel_t)index);
}

void lcd_backlight(int percent)
{
    s_percent = percent < 0 ? 0 : percent > 100 ? 100
                                                : percent;
    for (int i = 0; i < BACKLIGHT_PINS; i++)
        set_duty(i, s_percent);
}

void lcd_backlight_pin(int index, bool on)
{
    if (on)
        ledc_set_pin(s_board->backlight[index], BL_MODE, (ledc_channel_t)index);
    set_duty(index, on ? s_percent : 0);
}

static void backlight_init(void)
{
    ledc_timer_config_t tcfg = {
        .speed_mode = BL_MODE,
        .timer_num = BL_TIMER,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .freq_hz = BL_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&tcfg));
    for (int i = 0; i < BACKLIGHT_PINS; i++)
    {
        if (s_board->backlight[i] == PIN_NONE)
        {
            continue;
        }
        ledc_channel_config_t ccfg = {
            .gpio_num = s_board->backlight[i],
            .speed_mode = BL_MODE,
            .channel = (ledc_channel_t)i,
            .timer_sel = BL_TIMER,
            .duty = 0,
        };
        ESP_ERROR_CHECK(ledc_channel_config(&ccfg));
    }
}

// ===================================================================
// Start
// ===================================================================

static void bus_init(void)
{
    spi_bus_config_t bus = {
        .sclk_io_num = s_board->lcd_sclk,
        .mosi_io_num = s_board->lcd_mosi,
        .miso_io_num = s_board->lcd_miso,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_WIDTH * BLIT_ROWS_MAX * (int)sizeof(uint16_t),
        // Must be the core of the controller task. If the interrupt runs on the other core, the task can start the next transfer while the interrupt of the previous one is still finishing, and the SPI driver can crash.
        .isr_cpu_id = ESP_INTR_CPU_AFFINITY_1,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .dc_gpio_num = s_board->lcd_dc,
        .cs_gpio_num = -1,
        .pclk_hz = WRITE_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_color_done,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &s_io));

    spi_device_interface_config_t rcfg = {
        .mode = 0,
        .clock_speed_hz = READ_HZ,
        .spics_io_num = -1,
        .flags = SPI_DEVICE_HALFDUPLEX | (board_info()->panel_on_mosi ? SPI_DEVICE_3WIRE : 0),
        .queue_size = 1,
    };
    if (spi_bus_add_device(SPI2_HOST, &rcfg, &s_read) != ESP_OK)
        ESP_LOGW(TAG, "Rücklesen des Displays nicht möglich");
}

void lcd_init(void)
{
    const board_info_t *info = board_info();
    s_board = info->board;
    s_done = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(s_done ? ESP_OK : ESP_ERR_NO_MEM);
    gpio_reset_pin(s_board->lcd_cs);
    gpio_set_level(s_board->lcd_cs, 1);
    gpio_set_direction(s_board->lcd_cs, GPIO_MODE_OUTPUT);
    backlight_init();
    bus_init();

    send(CMD_SWRESET, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(RESET_MS));
    if (info->panel == PANEL_ILI9341)
    {
        for (int i = 0; i < (int)(sizeof s_init_ili9341 / sizeof s_init_ili9341[0]); i++)
        {
            send(s_init_ili9341[i].cmd, s_init_ili9341[i].data, s_init_ili9341[i].len);
        }
    }
    const uint8_t colmod = 0x55; // RGB565
    send(CMD_COLMOD, &colmod, 1);
    lcd_apply_colors();
    send(CMD_SLPOUT, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(SLEEP_OUT_MS));
    gfx_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
    send(CMD_DISPON, NULL, 0);
    lcd_backlight(settings_brightness());
    ESP_LOGI(TAG, "Display bereit (%s, Helligkeit %d %%)", board_panel_name(info->panel), s_percent);
}
