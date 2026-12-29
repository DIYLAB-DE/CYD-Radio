// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "esp_partition.h"
#include "esp_rom_crc.h"

#include "flash.h"

#define SECTOR 0x1000 ///< smallest area that can be erased

uint8_t *g_flash;
static long s_steps;        ///< accesses so far
static long s_left = -1;    ///< accesses until the interruption
static void (*s_off)(void); ///< called at the interruption

void flash_create(void)
{
    g_flash = mmap(NULL, FLASH_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (g_flash == MAP_FAILED)
        exit(1);
    memset(g_flash, 0xFF, FLASH_SIZE);
}

void flash_power_off_after(long steps, void (*off)(void))
{
    s_left = steps;
    s_off = off;
}

long flash_steps(void)
{
    return s_steps;
}

// Returns true if the power fails during this step.
static bool step(void)
{
    s_steps++;
    return s_left >= 0 && s_left-- == 0;
}

static void check(size_t at, size_t len)
{
    if (at > FLASH_SIZE || len > FLASH_SIZE - at)
    {
        fprintf(stderr, "Zugriff auf %zu + %zu liegt außerhalb der Partition\n", at, len);
        exit(1);
    }
}

const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *label)
{
    static const esp_partition_t part = { FLASH_SIZE };
    return strcmp(label, "stations") == 0 ? &part : NULL;
}

esp_err_t esp_partition_read(const esp_partition_t *p, size_t at, void *data, size_t len)
{
    check(at, len);
    memcpy(data, g_flash + at, len);
    return ESP_OK;
}

esp_err_t esp_partition_write(const esp_partition_t *p, size_t at, const void *data, size_t len)
{
    const uint8_t *src = data;
    check(at, len);
    for (size_t i = 0; i < len; i++)
    {
        if (step())
        {
            g_flash[at + i] &= src[i] | (uint8_t)rand();
            s_off();
        }
        g_flash[at + i] &= src[i];
    }
    return ESP_OK;
}

esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t at, size_t len)
{
    check(at, len);
    if (at % SECTOR || len % SECTOR)
        return ESP_FAIL;
    for (size_t i = 0; i < len; i += SECTOR)
    {
        if (step())
        {
            for (int k = 0; k < SECTOR; k++)
                g_flash[at + i + k] |= (uint8_t)rand();
            s_off();
        }
        memset(g_flash + at + i, 0xFF, SECTOR);
    }
    return ESP_OK;
}

uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *data, uint32_t len)
{
    crc = ~crc;
    while (len--)
    {
        crc ^= *data++;
        for (int i = 0; i < 8; i++)
            crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    return ~crc;
}
