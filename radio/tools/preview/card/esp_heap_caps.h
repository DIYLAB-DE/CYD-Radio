#ifndef ESP_HEAP_CAPS_H
#define ESP_HEAP_CAPS_H

#include <stddef.h>

#define MALLOC_CAP_DMA 1

void *heap_caps_calloc(size_t n, size_t size, unsigned caps); ///< fails when the test wants it to

#endif // ESP_HEAP_CAPS_H
