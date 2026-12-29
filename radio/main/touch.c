// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#include "gfx.h"
#include "settings.h"
#include "touch.h"

// Commands of the XPT2046, 12 bits. Position and pressure are measured differentially, the temperature against the reference voltage.
#define CMD_X       0xD0 ///< position on the X plate
#define CMD_Y       0x90 ///< position on the Y plate
#define CMD_Z1      0xB0 ///< first pressure measurement
#define CMD_Z2      0xC0 ///< second pressure measurement
#define CMD_TEMP0   0x84 ///< diode at low current
#define CMD_TEMP1   0xF4 ///< diode at high current
#define CMD_KEEP_ON 0x01 ///< the converter stays on until the next command, the interrupt line is then without function
#define CMD_REF_ON  0x02 ///< use the internal reference voltage of 2.5 V

#define SPI_HZ        (2 * 1000 * 1000) ///< clock on the bus of the display, the XPT2046 tolerates at most 2.5 MHz
#define HALF_CLOCK_US 1                 ///< half a clock period when operating the pins directly
#define REPLY_BITS    16                ///< one busy clock, 12 data bits, 3 unused bits
#define REPLY_SHIFT   3                 ///< unused bits at the end of the answer

#define SAMPLES      7   ///< measurements per axis, the median is used
#define SPREAD_MAX   120 ///< largest permitted distance between the values next to the median, more means that the finger is just arriving or leaving
#define PRESSURE_ON  400 ///< from this pressure on the glass counts as touched
#define PRESSURE_OFF 250 ///< below this pressure the touch ends

#define PROBE_SAMPLES  5    ///< measurements per temperature value during detection
#define PROBE_SPREAD   60   ///< largest permitted fluctuation of a temperature value
#define PROBE_MIN      400  ///< smallest plausible temperature value
#define PROBE_MAX      1700 ///< largest plausible temperature value
#define PROBE_DISTANCE 80   ///< TEMP1 is at least this far above TEMP0

#define CALIB_SPAN_MIN  1200 ///< smallest distance between two crosses in raw values
#define CALIB_TOLERANCE 5    ///< opposite sides may differ by a fifth, the other axis may change by a fifth

static const char *TAG = "touch";
static const touch_pins_t *s_pins;
static spi_device_handle_t s_spi; ///< NULL if the pins are operated directly
static bool s_pressed;            ///< state for the two pressure thresholds
static bool s_calibrated;

// Typical values of the glass, used until a calibration exists
static touch_calib_t s_calib = { .version = TOUCH_CALIB_VERSION, .left = 250, .right = 3850, .top = 250, .bottom = 3850 };

// ===================================================================
// Transfer
// ===================================================================

static uint16_t soft_transfer(const touch_pins_t *p, uint8_t cmd)
{
    uint32_t in = 0;
    gpio_set_level(p->cs, 0);
    for (int i = 7 + REPLY_BITS; i >= 0; i--)
    {
        gpio_set_level(p->mosi, i >= REPLY_BITS ? (cmd >> (i - REPLY_BITS)) & 1 : 0);
        esp_rom_delay_us(HALF_CLOCK_US);
        in = (in << 1) | (uint32_t)gpio_get_level(p->miso);
        gpio_set_level(p->sclk, 1);
        esp_rom_delay_us(HALF_CLOCK_US);
        gpio_set_level(p->sclk, 0);
    }
    gpio_set_level(p->cs, 1);
    return (uint16_t)((in >> REPLY_SHIFT) & TOUCH_RAW_MAX);
}

static uint16_t transfer(uint8_t cmd)
{
    if (!s_spi)
        return soft_transfer(s_pins, cmd);
    spi_transaction_t t = { .flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA, .length = 8 + REPLY_BITS, .tx_data = { cmd } };
    if (spi_device_polling_transmit(s_spi, &t) != ESP_OK)
        return 0;
    return (uint16_t)((((uint32_t)t.rx_data[1] << 8 | t.rx_data[2]) >> REPLY_SHIFT) & TOUCH_RAW_MAX);
}

// ===================================================================
// Detection
// ===================================================================

// Averages several measurements. Returns false if they fluctuate too much or are not plausible.
static bool probe_value(const touch_pins_t *p, uint8_t cmd, uint16_t *mean)
{
    int lo = TOUCH_RAW_MAX, hi = 0, sum = 0;
    soft_transfer(p, cmd | CMD_KEEP_ON); // lets the voltage settle
    for (int i = 0; i < PROBE_SAMPLES; i++)
    {
        int v = soft_transfer(p, cmd | CMD_KEEP_ON);
        sum += v;
        if (v < lo)
            lo = v;
        if (v > hi)
            hi = v;
    }
    *mean = (uint16_t)(sum / PROBE_SAMPLES);
    return hi - lo <= PROBE_SPREAD && *mean >= PROBE_MIN && *mean <= PROBE_MAX;
}

touch_probe_t touch_probe(const touch_pins_t *p)
{
    // The reference voltage comes from the board on some boards and must be switched on in the controller on others
    static const uint8_t refs[] = { 0, CMD_REF_ON };
    touch_probe_t r = { 0 };
    for (int i = 0; i < (int)(sizeof refs) && !r.ok; i++)
    {
        bool ok0 = probe_value(p, CMD_TEMP0 | refs[i], &r.temp0);
        bool ok1 = probe_value(p, CMD_TEMP1 | refs[i], &r.temp1);
        r.ok = ok0 && ok1 && r.temp1 >= r.temp0 + PROBE_DISTANCE;
    }
    soft_transfer(p, CMD_Y); // converter and reference off, interrupt line active again
    return r;
}

// ===================================================================
// Measurement
// ===================================================================

static int compare(const void *a, const void *b)
{
    return *(const uint16_t *)a - *(const uint16_t *)b;
}

// Returns the median of several measurements. stable becomes false if the values next to it are too far apart.
static uint16_t measure(uint8_t cmd, bool *stable)
{
    uint16_t v[SAMPLES];
    transfer(cmd | CMD_KEEP_ON); // lets the voltage on the plate settle
    for (int i = 0; i < SAMPLES; i++)
        v[i] = transfer(cmd | CMD_KEEP_ON);
    qsort(v, SAMPLES, sizeof v[0], compare);
    if (v[SAMPLES - 2] - v[1] > SPREAD_MAX)
        *stable = false;
    return v[SAMPLES / 2];
}

// With contact z2 is always above z1. Equal values come from an open or shorted line and count as no contact.
static uint16_t measure_pressure(touch_sample_t *t)
{
    t->z1 = transfer(CMD_Z1 | CMD_KEEP_ON);
    t->z2 = transfer(CMD_Z2 | CMD_KEEP_ON);
    return (uint16_t)(t->z2 > t->z1 ? t->z1 + TOUCH_RAW_MAX - t->z2 : 0);
}

void touch_read(touch_sample_t *t)
{
    bool stable = true;
    uint16_t before = measure_pressure(t);
    t->x = measure(CMD_X, &stable);
    t->y = measure(CMD_Y, &stable);
    uint16_t after = measure_pressure(t);
    transfer(CMD_Y); // converter off, interrupt line active again
    t->pressure = before < after ? before : after;
    s_pressed = t->pressure >= (s_pressed ? PRESSURE_OFF : PRESSURE_ON);
    t->pressed = s_pressed && stable;
}

int touch_irq_level(void)
{
    return gpio_get_level(s_pins->irq);
}

void touch_init(void)
{
    const board_t *b = board_info()->board;
    s_pins = &b->touch;
    gpio_reset_pin(s_pins->irq);
    gpio_set_direction(s_pins->irq, GPIO_MODE_INPUT);
    if (b->touch_shared)
    {
        spi_device_interface_config_t cfg = {
            .mode = 0,
            .clock_speed_hz = SPI_HZ,
            .spics_io_num = s_pins->cs,
            .queue_size = 1,
        };
        ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &cfg, &s_spi));
    }
    else
    {
        const int8_t outputs[] = { s_pins->sclk, s_pins->mosi };
        for (int i = 0; i < (int)(sizeof outputs); i++)
        {
            gpio_reset_pin(outputs[i]);
            gpio_set_level(outputs[i], 0);
            gpio_set_direction(outputs[i], GPIO_MODE_OUTPUT);
        }
        gpio_set_level(s_pins->cs, 1);
        gpio_set_direction(s_pins->cs, GPIO_MODE_OUTPUT);
        gpio_set_direction(s_pins->miso, GPIO_MODE_INPUT);
    }
    s_calibrated = settings_calib(&s_calib);
    ESP_LOGI(TAG, "Touch bereit (%s, %s)", b->touch_shared ? "am Bus des Displays" : "eigene Leitungen", s_calibrated ? "kalibriert" : "nicht kalibriert");
}

// ===================================================================
// Calibration
// ===================================================================

static int scale(int raw, int from, int to, int size)
{
    if (from == to)
        return 0;
    int v = (raw - from) * (size - 1) / (to - from);
    return v < 0 ? 0 : v >= size ? size - 1
                                 : v;
}

bool touch_calibrated(void)
{
    return s_calibrated;
}

void touch_map(const touch_sample_t *t, int *x, int *y)
{
    *x = scale(s_calib.swap ? t->y : t->x, s_calib.left, s_calib.right, LCD_WIDTH);
    *y = scale(s_calib.swap ? t->x : t->y, s_calib.top, s_calib.bottom, LCD_HEIGHT);
    if (settings_rotated())
    {
        *x = LCD_WIDTH - 1 - *x;
        *y = LCD_HEIGHT - 1 - *y;
    }
}

// Checks one direction: a0 -> a1 and b0 -> b1 are the two opposite sides on the axis that is supposed to change, cross is the change on the other axis.
static bool side_ok(int a0, int a1, int b0, int b1, int cross)
{
    int a = a1 - a0, b = b1 - b0, mean = (a + b) / 2;
    return abs(mean) >= CALIB_SPAN_MIN && abs(a - b) <= abs(mean) / CALIB_TOLERANCE && abs(cross) <= abs(mean) / CALIB_TOLERANCE;
}

// Extends the straight line through two points to the edges of the picture.
static void extend(int p0, int raw0, int p1, int raw1, int size, int16_t *first, int16_t *last)
{
    *first = (int16_t)(raw0 - (raw1 - raw0) * p0 / (p1 - p0));
    *last = (int16_t)(raw0 + (raw1 - raw0) * (size - 1 - p0) / (p1 - p0));
}

bool touch_calibrate(const touch_point_t points[TOUCH_CALIB_POINTS])
{
    enum
    {
        TOP_LEFT,     ///< top left
        TOP_RIGHT,    ///< top right
        BOTTOM_RIGHT, ///< bottom right
        BOTTOM_LEFT   ///< bottom left
    };

    // In a rotated picture, each cross is at the place of the opposite one of the picture that is not rotated
    touch_point_t p[TOUCH_CALIB_POINTS];
    for (int i = 0; i < TOUCH_CALIB_POINTS; i++)
    {
        p[i] = points[settings_rotated() ? (i + TOUCH_CALIB_POINTS / 2) % TOUCH_CALIB_POINTS : i];
        if (settings_rotated())
        {
            p[i].x = LCD_WIDTH - 1 - p[i].x;
            p[i].y = LCD_HEIGHT - 1 - p[i].y;
        }
    }

    int h[TOUCH_CALIB_POINTS], v[TOUCH_CALIB_POINTS]; // raw values for horizontal and vertical
    bool swap = abs(p[TOP_RIGHT].raw_y - p[TOP_LEFT].raw_y) > abs(p[TOP_RIGHT].raw_x - p[TOP_LEFT].raw_x);
    for (int i = 0; i < TOUCH_CALIB_POINTS; i++)
    {
        h[i] = swap ? p[i].raw_y : p[i].raw_x;
        v[i] = swap ? p[i].raw_x : p[i].raw_y;
        ESP_LOGI(TAG, "Kreuz %d bei %d, %d: roh %d, %d", i + 1, p[i].x, p[i].y, p[i].raw_x, p[i].raw_y);
    }
    int h_left = (h[TOP_LEFT] + h[BOTTOM_LEFT]) / 2, h_right = (h[TOP_RIGHT] + h[BOTTOM_RIGHT]) / 2;
    int v_top = (v[TOP_LEFT] + v[TOP_RIGHT]) / 2, v_bottom = (v[BOTTOM_LEFT] + v[BOTTOM_RIGHT]) / 2;
    int h_cross = (h[BOTTOM_LEFT] + h[BOTTOM_RIGHT] - h[TOP_LEFT] - h[TOP_RIGHT]) / 2, v_cross = (v[TOP_RIGHT] + v[BOTTOM_RIGHT] - v[TOP_LEFT] - v[BOTTOM_LEFT]) / 2;
    if (!side_ok(h[TOP_LEFT], h[TOP_RIGHT], h[BOTTOM_LEFT], h[BOTTOM_RIGHT], h_cross) || !side_ok(v[TOP_LEFT], v[BOTTOM_LEFT], v[TOP_RIGHT], v[BOTTOM_RIGHT], v_cross))
    {
        ESP_LOGW(TAG, "Kalibrierung nicht plausibel");
        return false;
    }

    touch_calib_t c = { .version = TOUCH_CALIB_VERSION, .swap = swap };
    extend(p[TOP_LEFT].x, h_left, p[TOP_RIGHT].x, h_right, LCD_WIDTH, &c.left, &c.right);
    extend(p[TOP_LEFT].y, v_top, p[BOTTOM_LEFT].y, v_bottom, LCD_HEIGHT, &c.top, &c.bottom);
    s_calib = c;
    s_calibrated = true;
    settings_set_calib(&c);
    ESP_LOGI(TAG, "Kalibriert: links %d, rechts %d, oben %d, unten %d, Achsen %s", c.left, c.right, c.top, c.bottom, swap ? "getauscht" : "nicht getauscht");
    return true;
}

void touch_calib_clear(void)
{
    s_calibrated = false;
    settings_set_calib(NULL);
}
