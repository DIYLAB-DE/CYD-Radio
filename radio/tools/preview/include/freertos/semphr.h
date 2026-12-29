#ifndef FREERTOS_SEMPHR_H
#define FREERTOS_SEMPHR_H

#include <assert.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"

#define portMAX_DELAY 0xFFFFFFFFu

typedef int *SemaphoreHandle_t;

// Values of a semaphore
enum
{
    HOST_MUTEX_FREE,
    HOST_MUTEX_TAKEN,
    HOST_BINARY_EMPTY,
    HOST_BINARY_FULL
};

void host_run(int ms) __attribute__((weak)); // only the programs with a controller have it

static inline SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    return calloc(1, sizeof(int));
}

static inline SemaphoreHandle_t xSemaphoreCreateBinary(void)
{
    SemaphoreHandle_t s = malloc(sizeof *s);
    *s = HOST_BINARY_EMPTY;
    return s;
}

// Only one task runs at a time: whoever waits for a binary semaphore lets the controller continue. Taking a mutex twice would block forever on the board.
static inline BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t wait)
{
    while (*s == HOST_BINARY_EMPTY)
        host_run(1);
    assert(*s != HOST_MUTEX_TAKEN);
    *s = *s == HOST_BINARY_FULL ? HOST_BINARY_EMPTY : HOST_MUTEX_TAKEN;
    return pdTRUE;
}

static inline BaseType_t xSemaphoreGive(SemaphoreHandle_t s)
{
    assert(*s != HOST_MUTEX_FREE);
    *s = *s == HOST_MUTEX_TAKEN ? HOST_MUTEX_FREE : HOST_BINARY_FULL;
    return pdTRUE;
}

#endif // FREERTOS_SEMPHR_H
