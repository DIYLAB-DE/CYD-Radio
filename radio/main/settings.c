// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include "esp_err.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "audio_out.h"
#include "board.h"
#include "settings.h"
#include "text.h"

#define NVS_NAMESPACE   "cydtest"  ///< area in the NVS, shared with the test firmware so that calibration, picture and Bluetooth device apply to both
#define KEY_INVERT      "invert"   ///< picture inverted, 0 or 1
#define KEY_SWAP_RB     "swap_rb"  ///< red and blue swapped, 0 or 1
#define KEY_ROTATED     "rotated"  ///< picture rotated by 180 degrees, 0 or 1
#define KEY_SHUFFLE     "shuffle"  ///< SD card in random order, 0 or 1
#define KEY_BOARD       "board"    ///< board set by hand, SETTINGS_AUTO for detection
#define KEY_PANEL       "panel"    ///< display controller set by hand, SETTINGS_AUTO for detection
#define KEY_CALIB       "calib"    ///< touch_calib_t as a block
#define KEY_LANGUAGE    "language" ///< value of text_lang_t
#define KEY_BRIGHTNESS  "bright"   ///< brightness of the display in percent
#define KEY_ZONE        "zone"     ///< identifier of the time zone
#define KEY_OUTPUT      "output"   ///< value of audio_output_t
#define KEY_STATION     "station"  ///< slot of the station selected last
#define KEY_BT_ADDR     "bt_addr"  ///< address of the selected Bluetooth device
#define KEY_BT_NAME     "bt_name"  ///< name of the selected Bluetooth device
#define KEY_VOLUME_I2S  "vol_i2s"  ///< volume step of the DAC after a restart
#define KEY_VOLUME_BT   "vol_bt"   ///< volume step of Bluetooth after a restart
#define OLD_VOLUME_I2S  "volume2"  ///< the same in percent, from earlier versions
#define OLD_VOLUME_BT   "volume3"  ///< the same in percent, from earlier versions
#define ROTATED_DEFAULT 1          ///< orientation without a stored value
#define BRIGHTNESS      80         ///< brightness without a stored value in percent
#define BT_START        8          ///< volume step of Bluetooth without a stored value
#define OLD_START       5          ///< highest start volume of earlier versions in percent, it was not stored without a change
#define BT_ADDR_LEN     6          ///< bytes of a Bluetooth address

static const char *TAG = "settings";
static nvs_handle_t s_nvs;
static bool s_invert;
static bool s_swap_rb;
static bool s_rotated;
static bool s_shuffle;
static int s_board = SETTINGS_AUTO;
static int s_panel = SETTINGS_AUTO;
static int s_language;
static int s_brightness;
static int s_zone;
static int s_output;
static int s_station;
static int s_volume[OUT_COUNT];
static touch_calib_t s_calib;
static bool s_has_calib;

static int load_int(const char *key, int fallback)
{
    int8_t v;
    return nvs_get_i8(s_nvs, key, &v) == ESP_OK ? v : fallback;
}

static void commit(esp_err_t e, const char *key)
{
    if (e == ESP_OK)
        e = nvs_commit(s_nvs);
    if (e != ESP_OK)
        ESP_LOGE(TAG, "Speichern von \"%s\" fehlgeschlagen: %s", key, esp_err_to_name(e));
}

static void store_int(const char *key, int v)
{
    commit(nvs_set_i8(s_nvs, key, (int8_t)v), key);
}

static void erase(const char *key)
{
    esp_err_t e = nvs_erase_key(s_nvs, key);
    commit(e == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : e, key);
}

static bool volume_valid(int step)
{
    return step >= 0 && step <= VOLUME_MAX;
}

// Loads the volumes. Earlier versions stored a start volume in percent, which is converted once. A calibrated board without any stored volume was in use with OLD_START. Needs s_has_calib.
static void load_volumes(void)
{
    static const int8_t dac_steps[OLD_START + 1] = { 1, 1, 3, 5, 6, 7 }; // step of the DAC per percent, the nearest one that is not louder, at least 1
    s_volume[OUT_I2S] = load_int(KEY_VOLUME_I2S, -1);
    s_volume[OUT_BLUETOOTH] = load_int(KEY_VOLUME_BT, -1);
    const int unset = s_has_calib ? OLD_START : -1;
    if (!volume_valid(s_volume[OUT_I2S]))
    {
        const int old = load_int(OLD_VOLUME_I2S, unset);
        settings_set_volume(OUT_I2S, old >= 0 && old <= OLD_START ? dac_steps[old] : SETTINGS_DAC_START);
    }
    if (!volume_valid(s_volume[OUT_BLUETOOTH]))
    {
        const int old = load_int(OLD_VOLUME_BT, unset);
        settings_set_volume(OUT_BLUETOOTH, old < 0 ? BT_START : 1);
        ESP_LOGI(TAG, "Lautstärke umgestellt: bisher %d %%, Bluetooth jetzt Stufe %d", old, s_volume[OUT_BLUETOOTH]);
    }
    erase(OLD_VOLUME_I2S);
    erase(OLD_VOLUME_BT);
}

void settings_init(void)
{
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);
    ESP_ERROR_CHECK(nvs_open(NVS_NAMESPACE, NVS_READWRITE, &s_nvs));

    s_invert = load_int(KEY_INVERT, 0) != 0;
    s_swap_rb = load_int(KEY_SWAP_RB, 0) != 0;
    s_rotated = load_int(KEY_ROTATED, ROTATED_DEFAULT) != 0;
    s_shuffle = load_int(KEY_SHUFFLE, 0) != 0;
    s_board = load_int(KEY_BOARD, SETTINGS_AUTO);
    s_panel = load_int(KEY_PANEL, SETTINGS_AUTO);
    s_language = load_int(KEY_LANGUAGE, LANG_EN) == LANG_DE ? LANG_DE : LANG_EN;
    s_brightness = load_int(KEY_BRIGHTNESS, BRIGHTNESS);
    if (s_brightness < SETTINGS_BRIGHTNESS_MIN || s_brightness > SETTINGS_BRIGHTNESS_MAX)
        s_brightness = BRIGHTNESS;
    s_zone = load_int(KEY_ZONE, SETTINGS_ZONE_DEFAULT);
    s_output = load_int(KEY_OUTPUT, OUT_BLUETOOTH) == OUT_I2S ? OUT_I2S : OUT_BLUETOOTH;
    s_station = load_int(KEY_STATION, 0);
    size_t len = sizeof s_calib;
    s_has_calib = nvs_get_blob(s_nvs, KEY_CALIB, &s_calib, &len) == ESP_OK && len == sizeof s_calib && s_calib.version == TOUCH_CALIB_VERSION;
    load_volumes();
}

bool settings_invert(void)
{
    return s_invert;
}

void settings_set_invert(bool on)
{
    s_invert = on;
    store_int(KEY_INVERT, on);
}

bool settings_swap_rb(void)
{
    return s_swap_rb;
}

void settings_set_swap_rb(bool on)
{
    s_swap_rb = on;
    store_int(KEY_SWAP_RB, on);
}

bool settings_rotated(void)
{
    return s_rotated;
}

void settings_set_rotated(bool on)
{
    s_rotated = on;
    store_int(KEY_ROTATED, on);
}

bool settings_shuffle(void)
{
    return s_shuffle;
}

void settings_set_shuffle(bool on)
{
    s_shuffle = on;
    store_int(KEY_SHUFFLE, on);
}

int settings_board(void)
{
    return s_board;
}

void settings_set_board(int board)
{
    s_board = board;
    store_int(KEY_BOARD, board);
}

int settings_panel(void)
{
    return s_panel;
}

void settings_set_panel(int panel)
{
    s_panel = panel;
    store_int(KEY_PANEL, panel);
}

bool settings_calib(touch_calib_t *c)
{
    if (s_has_calib)
        *c = s_calib;
    return s_has_calib;
}

void settings_set_calib(const touch_calib_t *c)
{
    s_has_calib = c != NULL;
    if (c)
    {
        s_calib = *c;
        commit(nvs_set_blob(s_nvs, KEY_CALIB, c, sizeof *c), KEY_CALIB);
    }
    else
    {
        erase(KEY_CALIB);
    }
}

int settings_language(void)
{
    return s_language;
}

void settings_set_language(int language)
{
    s_language = language;
    store_int(KEY_LANGUAGE, language);
}

int settings_brightness(void)
{
    return s_brightness;
}

void settings_set_brightness(int percent)
{
    s_brightness = percent;
    store_int(KEY_BRIGHTNESS, percent);
}

int settings_zone(void)
{
    return s_zone;
}

void settings_set_zone(int id)
{
    s_zone = id;
    store_int(KEY_ZONE, id);
}

int settings_output(void)
{
    return s_output;
}

void settings_set_output(int output)
{
    s_output = output;
    store_int(KEY_OUTPUT, output);
}

int settings_station(void)
{
    return s_station;
}

void settings_set_station(int slot)
{
    s_station = slot;
    store_int(KEY_STATION, slot);
}

int settings_volume(int output)
{
    return s_volume[output];
}

void settings_set_volume(int output, int step)
{
    if (step == s_volume[output])
        return;
    s_volume[output] = step;
    store_int(output == OUT_BLUETOOTH ? KEY_VOLUME_BT : KEY_VOLUME_I2S, step);
}

bool settings_bt_peer(uint8_t bda[6], char *name, size_t size)
{
    size_t len = BT_ADDR_LEN;
    if (nvs_get_blob(s_nvs, KEY_BT_ADDR, bda, &len) != ESP_OK || len != BT_ADDR_LEN)
        return false;
    if (nvs_get_str(s_nvs, KEY_BT_NAME, name, &size) != ESP_OK)
        name[0] = 0;
    return true;
}

void settings_set_bt_peer(const uint8_t bda[6], const char *name)
{
    commit(nvs_set_blob(s_nvs, KEY_BT_ADDR, bda, BT_ADDR_LEN), KEY_BT_ADDR);
    commit(nvs_set_str(s_nvs, KEY_BT_NAME, name), KEY_BT_NAME);
}

void settings_clear_bt_peer(void)
{
    erase(KEY_BT_ADDR);
    erase(KEY_BT_NAME);
}
