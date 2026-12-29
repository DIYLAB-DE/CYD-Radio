#ifndef ESP_HTTP_SERVER_H
#define ESP_HTTP_SERVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#define HTTPD_SOCK_ERR_FAIL    (-1)
#define HTTPD_SOCK_ERR_TIMEOUT (-3)
#define HTTPD_MAX_URI_LEN      512

typedef void *httpd_handle_t;

typedef enum
{
    HTTP_GET = 1,
    HTTP_POST = 3
} httpd_method_t;

typedef struct httpd_req
{
    httpd_handle_t handle;
    int method;
    const char uri[HTTPD_MAX_URI_LEN + 1];
    size_t content_len;
    void *aux;
    void *user_ctx;
} httpd_req_t;

typedef struct
{
    const char *uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t *r);
    void *user_ctx;
} httpd_uri_t;

typedef bool (*httpd_uri_match_func_t)(const char *reference, const char *uri, size_t len);

typedef struct
{
    unsigned task_priority;
    size_t stack_size;
    size_t max_req_hdr_len;
    uint16_t max_open_sockets;
    uint16_t max_uri_handlers;
    uint16_t backlog_conn;
    bool lru_purge_enable;
    httpd_uri_match_func_t uri_match_fn;
} httpd_config_t;

#define HTTPD_DEFAULT_CONFIG() { 0 }

esp_err_t httpd_start(httpd_handle_t *handle, const httpd_config_t *config);
esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri);
bool httpd_uri_match_wildcard(const char *reference, const char *uri, size_t len);
size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *field);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t size);
int httpd_req_recv(httpd_req_t *r, char *buf, size_t len);
int httpd_req_to_sockfd(httpd_req_t *r);
int httpd_send(httpd_req_t *r, const char *buf, size_t len);

#endif // ESP_HTTP_SERVER_H
