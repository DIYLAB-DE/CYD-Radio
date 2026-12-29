#ifndef NVS_H
#define NVS_H

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

typedef int nvs_handle_t;

enum
{
    NVS_READONLY,
    NVS_READWRITE
};

esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *h);
esp_err_t nvs_commit(nvs_handle_t h);
esp_err_t nvs_erase_key(nvs_handle_t h, const char *key);
esp_err_t nvs_get_i8(nvs_handle_t h, const char *key, int8_t *v);
esp_err_t nvs_set_i8(nvs_handle_t h, const char *key, int8_t v);
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *data, size_t *len);
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *data, size_t len);
esp_err_t nvs_get_str(nvs_handle_t h, const char *key, char *s, size_t *len);
esp_err_t nvs_set_str(nvs_handle_t h, const char *key, const char *s);

#endif // NVS_H
