// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "stats.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

// Tasks whose stack is observed. Not all of them exist all the time.
static const char *const s_tasks[] = { "IDLE0", "IDLE1", "radio_dec", "radio_net", "audio", "ui", "wifi", "tiT", "btController", "hciT", "BTU_TASK", "BTC_TASK", "httpd", "console", "esp_timer", "sys_evt" };

static volatile uint32_t s_fails;     ///< failed allocations since the start
static volatile uint32_t s_fail_size; ///< size of the last one in bytes
static char s_fail_task[configMAX_TASK_NAME_LEN];

// May run in any task, also with little stack.
static void on_alloc_failed(size_t size, uint32_t caps, const char *function)
{
    s_fails++;
    s_fail_size = size;
    if (xPortInIsrContext())
        strcpy(s_fail_task, "ISR");
    else
        strlcpy(s_fail_task, pcTaskGetName(NULL), sizeof s_fail_task);
}

void stats_init(void)
{
    heap_caps_register_failed_alloc_callback(on_alloc_failed);
}

void stats_print_now(void)
{
    printf("Heap: frei %u, Tiefstwert %u, größter Block %u | Speicherfehler %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT), (unsigned)s_fails);
    if (s_fails)
        printf(", zuletzt %u Byte in %s", (unsigned)s_fail_size, s_fail_task);
    printf("\nStack frei:");
    for (int i = 0; i < COUNT(s_tasks); i++)
    {
        const TaskHandle_t t = xTaskGetHandle(s_tasks[i]);
        if (t)
        {
            printf(" %s %u", s_tasks[i], (unsigned)uxTaskGetStackHighWaterMark(t));
        }
    }
    printf("\n");
}
