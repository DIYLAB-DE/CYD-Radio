// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "app.h"
#include "audio_out.h"
#include "board.h"
#include "bt_audio.h"
#include "console.h"
#include "gfx.h"
#include "lcd.h"
#include "net.h"
#include "pages.h"
#include "radio.h"
#include "sdcard.h"
#include "settings.h"
#include "stations.h"
#include "stats.h"
#include "text.h"
#include "touch.h"
#include "ui.h"

#define LINE_MAX_LEN 300  ///< longest command, enough for the address of a station
#define RX_BUFFER    512  ///< receive buffer of the serial port
#define STACK_SIZE   3072 ///< stack of the console task
#define TASK_PRIO    2    ///< priority of the console task
#define RUN_MAX      256  ///< longest run in a screenshot, its length minus 1 fits into one byte
#define CLOSE_MS     300  ///< the DAC fades out and returns the transmit line of the console within this time
#define RESTART_MS   200  ///< time for the last output before a restart
#define TASKS_EXTRA  4    ///< spare entries for tasks that start during the query

static const char *TAG = "console";

// Arguments for the controller task, which only receives numbers. A further command overwrites them, so at least 100 ms should pass in between.
static char s_url[LINE_MAX_LEN];

// ===================================================================
// Commands, executed in the controller task
// ===================================================================

static void print_id(const char *name, const uint64_t id[BOARD_ID_SOURCES])
{
    char miso[24], mosi[24];
    board_id_text(id[0], miso, sizeof miso);
    board_id_text(id[1], mosi, sizeof mosi);
    printf("Kennung %s: MISO %s | MOSI %s\n", name, miso, mosi);
}

static void print_sound(void)
{
    static const char *const states[] = { "kein Gerät gewählt", "getrennt", "verbindet", "verbunden", "Tonkanal offen" }; // the order corresponds to bt_state_t
    audio_status_t st;
    audio_out_status(&st);
    printf("Ton: gewählt %s, offen %s", audio_out_name(app_output()), audio_out_name(st.active));
    if (st.wanted != st.active)
        printf(" -> %s", audio_out_name(st.wanted));
    printf(", %d Werte/s, %u leere DMA-Puffer%s%s\n", st.rate, (unsigned)st.gaps, audio_out_muted() ? ", stumm geschaltet" : "", st.failed ? ", letzter Start gescheitert" : "");
    printf("Lautstärke: I2S Stufe %d, Bluetooth Stufe %d, höchstens %d\n", app_volume(OUT_I2S), app_volume(OUT_BLUETOOTH), VOLUME_MAX);
    if (st.active != OUT_BLUETOOTH)
        return;
    int peak, packets = bt_audio_tone_pkts(&peak);
    printf("Bluetooth: %s, Gerät \"%s\", Funkverbindung %s, Lautstärke regelt %s, gemeldet %d von 127, Tonpakete %d (höchstens %d), %u Takte ausgelassen\n",
           states[bt_audio_state()], bt_audio_peer_name(), bt_audio_link_up() ? "steht" : "fehlt",
           bt_audio_volume_remote() ? "das Gerät" : "das Board", bt_audio_volume_reported(), packets, peak, (unsigned)bt_audio_throttled());
}

static void print_radio(void)
{
    static const char *const nets[] = { "aus", "verbindet", "verbunden", "Einrichtung" };             // the order corresponds to net_state_t
    static const char *const states[] = { "steht", "verbindet", "füllt Puffer", "spielt", "Fehler" }; // the order corresponds to radio_state_t
    static const char *const cards[] = { "wird geprüft", "keine", "nicht lesbar", "lesbar" };         // the order corresponds to sd_state_t
    char first[APP_LINE_SIZE], second[APP_LINE_SIZE], name[STATION_NAME_SIZE];
    radio_status_t st;
    radio_get_status(&st);
    app_state(first, second);
    app_station_name(name, NULL);
    printf("WLAN: %s, Empfang %d dBm\n", nets[net_state()], net_rssi());
    printf("Sender: %s, %s, Anzeige \"%s\", \"%s\"\n", name, states[st.state], first, second);
    printf("Strom: %d kbit/s, %d Hz, %d Kanäle, Puffer %d %%, %u Rahmen, %u defekt, %u-mal neu gepuffert, %u Lücken\n",
           st.bitrate_kbps, st.sample_rate, st.channels, st.buf_pct, (unsigned)st.frames, (unsigned)st.dec_errors, (unsigned)st.rebuffers, (unsigned)st.pcm_gaps);
    printf("Karte: %s, %d MP3-Dateien, Zufallswiedergabe %s\n", cards[sdcard_state()], sdcard_mp3_files(), settings_shuffle() ? "an" : "aus");
}

static const char *position_name(void)
{
    return settings_rotated() ? "um 180 Grad gedreht" : "normale Lage";
}

static void cmd_status(int a, int b)
{
    const board_info_t *info = board_info();
    printf("%s %s, Seite %s, Sprache %s\n", APP_NAME, APP_VERSION, pages_get(ui_current())->name, text_language_code());
    printf("Board: %s, %s (%s)\n", info->board->name, info->board->size, board_source_name(info->board_source));
    printf("Display: %s (%s), Antwort über %s, Farben: %s, Rot/Blau: %s, Bild: %s\n", board_panel_name(info->panel), board_source_name(info->panel_source),
           !info->panel_answers ? "keine Leitung" : info->panel_on_mosi ? "MOSI"
                                                                        : "MISO",
           settings_invert() ? "umgekehrt" : "normal", settings_swap_rb() ? "getauscht" : "normal", position_name());
    print_id("D3", info->id_d3);
    print_id("04", info->id_04);
    printf("Touch-Fühler: eigene Leitungen %u / %u (%s), Display-Bus %u / %u (%s)\n",
           info->touch[BOARD_CYD28].temp0, info->touch[BOARD_CYD28].temp1, info->touch[BOARD_CYD28].ok ? "antwortet" : "keine Antwort",
           info->touch[BOARD_CYD24].temp0, info->touch[BOARD_CYD24].temp1, info->touch[BOARD_CYD24].ok ? "antwortet" : "keine Antwort");
    touch_sample_t t;
    touch_read(&t);
    printf("Touch: roh X %u, Y %u, Z1 %u, Z2 %u, Druck %u, %s, IRQ %d, %s, %u Fehlmessungen neben der Taste\n", t.x, t.y, t.z1, t.z2, t.pressure,
           t.pressed ? "berührt" : "nicht berührt", touch_irq_level(), touch_calibrated() ? "kalibriert" : "nicht kalibriert", ui_touch_outliers());
    touch_calib_t c;
    if (settings_calib(&c))
        printf("Kalibrierung: links %d, rechts %d, oben %d, unten %d, Achsen %s\n", c.left, c.right, c.top, c.bottom, c.swap ? "getauscht" : "nicht getauscht");
    print_sound();
    print_radio();
    stats_print_now();
}

static void cmd_page(int page, int b)
{
    ui_show((ui_page_id_t)page);
}

// Run-length encoded picture: one line "Z<row> " per row with groups of six hexadecimal digits, four for the colour in RGB565 and two for the length minus 1. A row equal to the previous one is just "=".
static void cmd_shot(int a, int b)
{
    uint16_t px[LCD_WIDTH];
    uint32_t last = 0;
    // The data line of the DAC is the transmit line of the console. The controller opens the output again after the picture, the station then starts anew.
    if (audio_out_ready(OUT_I2S))
    {
        audio_out_select(OUT_NONE);
        vTaskDelay(pdMS_TO_TICKS(CLOSE_MS));
    }
    printf("SHOT %d %d\n", LCD_WIDTH, LCD_HEIGHT);
    for (int y = 0; y < LCD_HEIGHT; y++)
    {
        if (!lcd_read_row(y, px))
        {
            printf("SHOT-FEHLER Zeile %d nicht lesbar\n", y);
            return;
        }
        uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *)px, sizeof px);
        printf("Z%d ", y);
        if (y > 0 && crc == last)
        {
            printf("=\n");
            continue;
        }
        last = crc;
        for (int x = 0; x < LCD_WIDTH;)
        {
            int n = 1;
            while (x + n < LCD_WIDTH && n < RUN_MAX && px[x + n] == px[x])
                n++;
            printf("%04X%02X", px[x], n - 1);
            x += n;
        }
        printf("\n");
    }
    printf("SHOT-ENDE\n");
}

static void cmd_colors(int invert, int swap)
{
    if (invert)
        settings_set_invert(!settings_invert());
    if (swap)
        settings_set_swap_rb(!settings_swap_rb());
    lcd_apply_colors();
    printf("Farben: %s, Rot/Blau: %s\n", settings_invert() ? "umgekehrt" : "normal", settings_swap_rb() ? "getauscht" : "normal");
}

static void cmd_rotate(int a, int b)
{
    ui_rotate();
    printf("Bild: %s\n", position_name());
}

static void cmd_restart(int a, int b)
{
    printf("Neustart\n");
    vTaskDelay(pdMS_TO_TICKS(RESTART_MS));
    app_restart();
}

static void cmd_board(int board, int b)
{
    settings_set_board(board);
    cmd_restart(0, 0);
}

static void cmd_panel(int panel, int b)
{
    settings_set_panel(panel);
    cmd_restart(0, 0);
}

static void cmd_calib_clear(int a, int b)
{
    touch_calib_clear();
    printf("Kalibrierung gelöscht\n");
    ui_show(PAGE_CALIBRATE);
}

static void cmd_tap(int x, int y)
{
    ui_simulate_tap(x, y);
}

static void cmd_raw(int x, int y)
{
    ui_simulate_raw(x, y);
}

// ===================================================================
// Commands for the radio, executed in the controller task
// ===================================================================

static void print_result(bool ok)
{
    printf("%s\n", ok ? "OK" : "In diesem Zustand nicht möglich");
}

static void cmd_play(int on, int b)
{
    app_play(on != 0);
    print_result(true);
}

static void print_station(void)
{
    char name[STATION_NAME_SIZE];
    app_station_name(name, NULL);
    printf("%d: %s\n", app_station() + 1, name);
}

static void cmd_step(int dir, int b)
{
    app_step(dir);
    print_station();
}

static void cmd_station(int number, int b)
{
    if (!stations_used(number - 1))
    {
        printf("Platz %d ist leer\n", number);
        return;
    }
    app_select_station(number - 1);
    print_station();
}

static void cmd_url(int a, int b)
{
    app_play_url(s_url);
    print_result(true);
}

static void cmd_output(int out, int b)
{
    app_set_output((audio_output_t)out);
    print_result(true);
}

static void cmd_volume(int step, int b)
{
    app_set_volume(step);
    printf("Stufe %d\n", app_volume(app_output()));
}

static void cmd_mute(int on, int b)
{
    audio_out_mute(on != 0);
    print_result(true);
}

static void cmd_shuffle(int on, int b)
{
    app_set_shuffle(on);
    print_result(true);
}

static void cmd_language(int lang, int b)
{
    app_set_language((text_lang_t)lang);
    print_result(true);
}

static void cmd_scan(int on, int b)
{
    print_result(app_bt_scan(on != 0));
}

static void cmd_scan_exclusive(int on, int b)
{
    bt_audio_scan_exclusive(on != 0);
    print_result(true);
}

static void cmd_high_power(int high, int b)
{
    bt_audio_high_power(high != 0);
    print_result(true);
}

static bt_dev_t s_devs[BT_SCAN_MAX]; ///< devices found, for cmd_list() and cmd_select(), which only run in the controller task

static void cmd_list(int a, int b)
{
    if (!audio_out_ready(OUT_BLUETOOTH))
    {
        print_result(false);
        return;
    }
    int n = bt_audio_scan_results(s_devs, BT_SCAN_MAX);
    printf("%d Geräte%s\n", n, bt_audio_scanning() ? ", Suche läuft" : "");
    for (int i = 0; i < n; i++)
        printf("%d: %s, %d dBm\n", i + 1, s_devs[i].name, s_devs[i].rssi);
}

static void cmd_select(int number, int b)
{
    print_result(app_bt_ready() && number >= 1 && number <= bt_audio_scan_results(s_devs, BT_SCAN_MAX) && app_bt_select(&s_devs[number - 1]));
}

static void cmd_forget(int a, int b)
{
    print_result(app_bt_forget());
}

// ===================================================================
// Commands that need no controller
// ===================================================================

static void print_tasks(void)
{
    static const char states[] = { 'L', 'B', 'W', 'S', 'G' }; // running, ready, blocked, suspended, deleted
    const UBaseType_t max = uxTaskGetNumberOfTasks() + TASKS_EXTRA;
    configRUN_TIME_COUNTER_TYPE total;
    TaskStatus_t *t = malloc(max * sizeof *t);
    if (!t)
    {
        printf("Zu wenig Speicher\n");
        return;
    }
    const UBaseType_t n = uxTaskGetSystemState(t, max, &total);
    for (UBaseType_t i = 0; i < n; i++)
    {
        const int core = t[i].xCoreID == tskNO_AFFINITY ? -1 : (int)t[i].xCoreID;
        printf("%-16s Kern %2d, Prio %2u, Stack frei %5u, Zustand %c, Laufzeit %u ms\n", t[i].pcTaskName, core, (unsigned)t[i].uxCurrentPriority,
               (unsigned)t[i].usStackHighWaterMark, t[i].eCurrentState < sizeof states ? states[t[i].eCurrentState] : '?', (unsigned)(t[i].ulRunTimeCounter / 1000));
    }
    free(t);
}

static void print_stations(void)
{
    char name[STATION_NAME_SIZE];
    for (int i = 0; i < stations_count(false); i++)
    {
        const int slot = stations_at(i, false);
        stations_name(slot, name, NULL);
        printf("%d: %s%s\n", slot + 1, name, stations_favourite(slot) ? " *" : "");
    }
}

// ===================================================================
// Input
// ===================================================================

static void help(void)
{
    printf("s Zustand | shot Bildschirmfoto | seite NAME | tap X Y Berührung | roh X Y Berührung mit Rohwerten\n"
           "invert Farben umkehren | rb Rot/Blau tauschen | drehen Bild um 180 Grad drehen | board auto|28|24 | display auto|ili|st\n"
           "kalweg Kalibrierung löschen | neustart | sprache de|en\n"
           "start | stopp | vor | zurück | sender Liste | sender NUMMER | url ADRESSE | ausgabe dac|bt | laut 0-20 | stumm an|aus digitale Stille | zufall an|aus SD-Karte in zufälliger Reihenfolge\n"
           "suche [aus] | liste | wahl NUMMER | vergessen | suchsperre an|aus keine eingehenden Verbindungen während der Suche | sendestark an|aus bis 9 statt 3 dBm\n"
           "t Tasks | karte SD-Karte prüfen\n"
           "Seiten:");
    for (int i = 0; i < PAGE_COUNT; i++)
        printf(" %s", pages_get(i)->name);
    printf("\n");
}

static void post(ui_fn_t fn, int a, int b)
{
    if (!ui_post(fn, a, b))
        printf("Steuerung ausgelastet, Befehl verworfen\n");
}

// Returns the index of a word in a list of alternatives or -1.
static int choice(const char *word, const char *const *list, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (!strcmp(word, list[i]))
        {
            return i;
        }
    }
    return -1;
}

static void run_page(const char *name)
{
    for (int i = 0; i < PAGE_COUNT; i++)
    {
        if (!strcmp(name, pages_get(i)->name))
        {
            post(cmd_page, i, 0);
            return;
        }
    }
    printf("Seite unbekannt\n");
}

static void run_position(ui_fn_t fn, const char *arg, int max_x, int max_y)
{
    int x, y;
    if (sscanf(arg, "%d %d", &x, &y) == 2 && x >= 0 && x <= max_x && y >= 0 && y <= max_y)
        post(fn, x, y);
    else
        printf("Zwei Zahlen bis %d und %d angeben\n", max_x, max_y);
}

static const char *const s_switches[] = { "aus", "an" }; // the order corresponds to false and true

// Handles the commands for Bluetooth. Returns false if the command is not one of them.
static bool run_bluetooth(const char *cmd, const char *arg)
{
    const int on = choice(arg, s_switches, 2);
    if (!strcmp(cmd, "suche"))
        post(cmd_scan, on != 0, 0);
    else if (!strcmp(cmd, "suchsperre") && on >= 0)
        post(cmd_scan_exclusive, on, 0);
    else if (!strcmp(cmd, "sendestark") && on >= 0)
        post(cmd_high_power, on, 0);
    else if (!strcmp(cmd, "liste"))
        post(cmd_list, 0, 0);
    else if (!strcmp(cmd, "wahl"))
        post(cmd_select, atoi(arg), 0);
    else if (!strcmp(cmd, "vergessen"))
        post(cmd_forget, 0, 0);
    else
        return false;
    return true;
}

// Handles the commands for tasks and card. Returns false if the command is not one of them.
static bool run_measurement(const char *cmd)
{
    if (!strcmp(cmd, "t"))
        print_tasks();
    else if (!strcmp(cmd, "karte"))
        sdcard_check();
    else
        return false;
    return true;
}

// Handles the commands for the playback. Returns false if the command is not one of them.
static bool run_playback(const char *cmd, const char *arg)
{
    static const char *const outputs[] = { "aus", "dac", "bt" }; // the order corresponds to audio_output_t
    static const char *const languages[] = { "de", "en" };       // the order corresponds to text_lang_t
    if (!strcmp(cmd, "start") || !strcmp(cmd, "stopp"))
    {
        post(cmd_play, !strcmp(cmd, "start"), 0);
    }
    else if (!strcmp(cmd, "vor") || !strcmp(cmd, "zurück"))
    {
        post(cmd_step, !strcmp(cmd, "vor") ? 1 : -1, 0);
    }
    else if (!strcmp(cmd, "sender") && !arg[0])
    {
        print_stations();
    }
    else if (!strcmp(cmd, "sender"))
    {
        post(cmd_station, atoi(arg), 0);
    }
    else if (!strcmp(cmd, "url") && arg[0])
    {
        snprintf(s_url, sizeof s_url, "%s", arg);
        post(cmd_url, 0, 0);
    }
    else if (!strcmp(cmd, "ausgabe") && choice(arg, outputs, OUT_COUNT) > OUT_NONE)
    {
        post(cmd_output, choice(arg, outputs, OUT_COUNT), 0);
    }
    else if (!strcmp(cmd, "laut") && arg[0] >= '0' && arg[0] <= '9')
    {
        post(cmd_volume, atoi(arg), 0);
    }
    else if (!strcmp(cmd, "stumm") && choice(arg, s_switches, 2) >= 0)
    {
        post(cmd_mute, choice(arg, s_switches, 2), 0);
    }
    else if (!strcmp(cmd, "zufall") && choice(arg, s_switches, 2) >= 0)
    {
        post(cmd_shuffle, choice(arg, s_switches, 2), 0);
    }
    else if (!strcmp(cmd, "sprache") && choice(arg, languages, LANG_COUNT) >= 0)
    {
        post(cmd_language, choice(arg, languages, LANG_COUNT), 0);
    }
    else
    {
        return false;
    }
    return true;
}

static void run(char *line)
{
    static const char *const boards[] = { "28", "24", "auto" };  // the order corresponds to board_id_t
    static const char *const panels[] = { "ili", "st", "auto" }; // the order corresponds to panel_t
    char *arg = strchr(line, ' ');
    if (arg)
        *arg++ = 0;
    else
        arg = line + strlen(line);

    if (!strcmp(line, "s"))
    {
        post(cmd_status, 0, 0);
    }
    else if (!strcmp(line, "shot"))
    {
        post(cmd_shot, 0, 0);
    }
    else if (!strcmp(line, "seite"))
    {
        run_page(arg);
    }
    else if (!strcmp(line, "tap"))
    {
        run_position(cmd_tap, arg, LCD_WIDTH - 1, LCD_HEIGHT - 1);
    }
    else if (!strcmp(line, "roh"))
    {
        run_position(cmd_raw, arg, TOUCH_RAW_MAX, TOUCH_RAW_MAX);
    }
    else if (!strcmp(line, "invert"))
    {
        post(cmd_colors, 1, 0);
    }
    else if (!strcmp(line, "rb"))
    {
        post(cmd_colors, 0, 1);
    }
    else if (!strcmp(line, "drehen"))
    {
        post(cmd_rotate, 0, 0);
    }
    else if (!strcmp(line, "board") && choice(arg, boards, BOARD_COUNT + 1) >= 0)
    {
        int i = choice(arg, boards, BOARD_COUNT + 1);
        post(cmd_board, i < BOARD_COUNT ? i : SETTINGS_AUTO, 0);
    }
    else if (!strcmp(line, "display") && choice(arg, panels, PANEL_COUNT + 1) >= 0)
    {
        int i = choice(arg, panels, PANEL_COUNT + 1);
        post(cmd_panel, i < PANEL_COUNT ? i : SETTINGS_AUTO, 0);
    }
    else if (!strcmp(line, "kalweg"))
    {
        post(cmd_calib_clear, 0, 0);
    }
    else if (!strcmp(line, "neustart"))
    {
        post(cmd_restart, 0, 0);
    }
    else if (!run_playback(line, arg) && !run_bluetooth(line, arg) && !run_measurement(line))
    {
        help();
    }
}

static void console_task(void *arg)
{
    static char line[LINE_MAX_LEN];
    size_t len = 0;
    for (;;)
    {
        uint8_t c;
        if (uart_read_bytes(UART_NUM_0, &c, 1, portMAX_DELAY) != 1)
            continue;
        if (c == '\n' || c == '\r')
        {
            line[len] = 0;
            if (len)
            {
                printf("> %s\n", line);
                run(line);
            }
            len = 0;
        }
        else if (len < sizeof line - 1 && c >= 0x20)
        {
            line[len++] = (char)c;
        }
    }
}

void console_start(void)
{
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, RX_BUFFER, 0, 0, NULL, 0));
    uart_vfs_dev_use_driver(UART_NUM_0); // output waits without occupying the processor
    if (xTaskCreatePinnedToCore(console_task, "console", STACK_SIZE, NULL, TASK_PRIO, NULL, 1) != pdPASS)
        ESP_LOGE(TAG, "Konsole nicht gestartet, zu wenig Speicher");
}
