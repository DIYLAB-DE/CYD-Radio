#ifndef FREERTOS_H
#define FREERTOS_H

#include <stdint.h>

typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;

#define pdTRUE            1
#define pdFALSE           0
#define pdPASS            1
#define pdMS_TO_TICKS(ms) (ms) // a tick of the preview lasts one millisecond

#endif // FREERTOS_H
