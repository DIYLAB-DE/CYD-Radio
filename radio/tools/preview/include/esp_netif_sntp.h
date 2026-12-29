#ifndef ESP_NETIF_SNTP_H
#define ESP_NETIF_SNTP_H

#include <stdbool.h>
#include "esp_err.h"

typedef struct
{
    bool start;
    bool wait_for_sync;
} esp_sntp_config_t;

#define ESP_NETIF_SNTP_DEFAULT_CONFIG(server) \
    {                                         \
        true, true                            \
    }

static inline esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *cfg)
{
    return ESP_OK;
}

static inline esp_err_t esp_netif_sntp_start(void)
{
    return ESP_OK;
}

#endif // ESP_NETIF_SNTP_H
