#ifndef ESP_SYSTEM_H
#define ESP_SYSTEM_H

#include <stdint.h>

void esp_restart(void);
uint32_t esp_get_free_heap_size(void);

#endif // ESP_SYSTEM_H
