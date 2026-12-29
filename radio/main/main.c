// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

// Internet radio for the Cheap Yellow Display boards: plays MP3 stations over Bluetooth or through an external DAC.
#include "esp_heap_caps.h"
#include "esp_log.h"

#include "app.h"
#include "board.h"
#include "console.h"
#include "lcd.h"
#include "net.h"
#include "radio.h"
#include "sdcard.h"
#include "settings.h"
#include "stations.h"
#include "stats.h"
#include "touch.h"
#include "ui.h"

static const char *TAG = "main";

static void heap(const char *when)
{
    ESP_LOGI(TAG, "Heap %s: frei %u, größter Block %u", when, (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT));
}

void app_main(void)
{
    board_amplifier_off();
    stats_init();
    ESP_LOGI(TAG, APP_NAME " " APP_VERSION);
    heap("beim Start");
    settings_init();
    // The large buffers come first, while the free memory is still contiguous
    radio_init();
    board_init();
    sdcard_init();
    lcd_init();
    touch_init();
    net_init();
    heap("nach WLAN");
    stations_init();
    app_init();
    ui_start();
    console_start();
    sdcard_check();
    heap("alles gestartet");
}
