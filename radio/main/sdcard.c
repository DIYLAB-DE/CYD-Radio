// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <limits.h>
#include <stdlib.h>
#include "diskio_impl.h"
#include "diskio_sdmmc.h"
#include "driver/sdspi_host.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdmmc_cmd.h"

#include "board.h"
#include "folder.h"
#include "sdcard.h"

#define SD_HOST      SPI3_HOST ///< the display and, depending on the board, the touch use SPI2_HOST
#define DRIVE        0         ///< number of the card for the file system
#define TRANSFER_MAX 4096      ///< largest transfer in bytes
#define FILES_MAX    9999      ///< the count ends here

static const char *TAG = "sd";
static volatile sd_state_t s_state = SD_CHECKING;
static volatile int s_files;
static bool s_ready;                ///< the SPI bus of the card is in operation
static SemaphoreHandle_t s_mounted; ///< is taken as long as the card is mounted
static sdmmc_card_t *s_card;        ///< the mounted card
static sdspi_dev_handle_t s_device; ///< its connection to the SPI bus
static uint32_t s_mark;             ///< result of sdcard_mark()
static uint32_t s_counted;          ///< the same for the card whose titles have been counted

void sdcard_init(void)
{
    const sd_pins_t *p = &board_info()->board->sd;
    const spi_bus_config_t bus = {
        .mosi_io_num = p->mosi,
        .miso_io_num = p->miso,
        .sclk_io_num = p->sclk,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = TRANSFER_MAX,
        // Must be the core of the tasks that read the card, only the check after power-on runs on the other one. If the interrupt runs on the other core, the task can release the bus while the interrupt of its last transfer is still finishing, and the SPI driver can crash.
        .isr_cpu_id = ESP_INTR_CPU_AFFINITY_1,
    };
    // spi_bus_initialize() resets the DMA unit that both SPI buses share, and spi_bus_free() switches off its clock. The display would lose a running transfer or stop working for good, so the bus is taken once and never released.
    const esp_err_t e = spi_bus_initialize(SD_HOST, &bus, SPI_DMA_CH_AUTO);
    s_ready = e == ESP_OK;
    if (!s_ready)
        ESP_LOGE(TAG, "SPI für die Karte startet nicht: %s", esp_err_to_name(e));
    s_mounted = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(s_mounted ? ESP_OK : ESP_ERR_NO_MEM);
    xSemaphoreGive(s_mounted);
}

// Undoes everything that open_card() has done.
static void close_card(void)
{
    f_mount(NULL, "", 0);
    ff_diskio_unregister(DRIVE);
    sdspi_host_remove_device(s_device);
    free(s_card);
    s_card = NULL;
}

// Combines what tells one card from another and one state of a card from the next.
static uint32_t make_mark(const FATFS *fs)
{
    const uint32_t parts[] = { (uint32_t)s_card->cid.serial, (uint32_t)s_card->cid.date, fs->volbase, fs->n_fatent, fs->last_clst, fs->free_clst };
    return esp_rom_crc32_le(0, (const uint8_t *)parts, sizeof parts);
}

static sd_state_t open_card(FATFS *fs)
{
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = board_info()->board->sd.cs;
    slot.host_id = SD_HOST;
    s_card = calloc(1, sizeof *s_card);
    if (!s_card)
        return SD_NONE;
    esp_err_t e = sdspi_host_init_device(&slot, &s_device);
    if (e != ESP_OK)
    {
        ESP_LOGE(TAG, "SPI-Gerät: %s", esp_err_to_name(e));
        free(s_card);
        s_card = NULL;
        return SD_NONE;
    }
    host.slot = s_device;
    e = sdmmc_card_init(&host, s_card);
    // The file system is used directly. The layer for the functions of the C library would need another 5 KB
    ff_diskio_register_sdmmc(DRIVE, s_card);
    const FRESULT r = e == ESP_OK ? f_mount(fs, "", 1) : FR_NOT_READY;
    if (r == FR_OK)
    {
        s_mark = make_mark(fs);
        return SD_READABLE;
    }
    ESP_LOGI(TAG, "Keine lesbare Karte: %s, %d", esp_err_to_name(e), r);
    close_card();
    return e == ESP_OK ? SD_UNREADABLE : SD_NONE;
}

sd_state_t sdcard_open(FATFS *fs)
{
    if (!s_ready)
        return SD_NONE;
    xSemaphoreTake(s_mounted, portMAX_DELAY);
    const sd_state_t state = open_card(fs);
    if (state != SD_READABLE)
        xSemaphoreGive(s_mounted);
    return state;
}

void sdcard_close(void)
{
    close_card();
    xSemaphoreGive(s_mounted);
}

/**
 * @brief Memory for the check
 */
typedef struct
{
    FATFS fs;
    folder_tour_t tour;
} check_t;

// Counts the titles of the mounted card. The number is only used for sdcard_titles() if the whole card has been searched.
static int count_titles(folder_tour_t *t)
{
    tour_event_t event = TOUR_PAUSE;
    FRESULT r = folder_tour_open(t);
    while (r == FR_OK && event != TOUR_END && t->titles < FILES_MAX)
    {
        int entries = INT_MAX;
        r = folder_tour_read(t, &entries, &event);
    }
    if (event == TOUR_END)
        s_counted = s_mark;
    return t->titles;
}

void sdcard_check(void)
{
    int files = 0;
    s_state = SD_CHECKING;
    s_files = 0;
    s_counted = 0;
    const unsigned before = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
    check_t *c = heap_caps_calloc(1, sizeof *c, MALLOC_CAP_DMA);
    const sd_state_t state = c ? sdcard_open(&c->fs) : SD_NONE;
    if (state == SD_READABLE)
    {
        ESP_LOGI(TAG, "Karte: %llu MB, %d kHz, belegt %u Byte", (unsigned long long)s_card->csd.capacity * s_card->csd.sector_size / 1000000,
                 s_card->real_freq_khz, before - (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT));
        files = count_titles(&c->tour);
        ESP_LOGI(TAG, "%d MP3-Dateien", files);
        sdcard_close();
    }
    free(c);
    s_files = files;
    s_state = state;
}

sd_state_t sdcard_state(void)
{
    return s_state;
}

int sdcard_mp3_files(void)
{
    return s_files;
}

uint32_t sdcard_mark(void)
{
    return s_mark;
}

int sdcard_titles(void)
{
    return s_mark == s_counted ? s_files : 0;
}
