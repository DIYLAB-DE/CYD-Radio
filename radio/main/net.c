// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "board.h"
#include "net.h"

#define HOST_NAME      "cyd-radio" ///< name of the radio in the network
#define AP_CHANNEL     6           ///< channel of the access point until the radio joins a network
#define AP_CLIENTS     2           ///< devices in the access point at the same time
#define TRY_FAILS_MAX  3           ///< failed attempts until new credentials count as wrong
#define TRY_PAUSE_US   1000000     ///< pause between these attempts
#define RETRY_PAUSE_US 3000000     ///< pause before the radio joins its network again

static const char *TAG = "net";

static esp_netif_t *s_ap;
static volatile net_state_t s_state = NET_OFF;
static volatile net_try_t s_try = NET_TRY_NONE;
static volatile bool s_ap_mode;
static bool s_have_cred;
static int s_try_fails;
static volatile bool s_has_ip; ///< an address is assigned
static char s_mac[18];
static char s_address[16];
static RTC_SLOW_ATTR wifi_config_t s_previous; ///< network the radio returns to if the new one does not work, only filled during an attempt in normal operation
static volatile bool s_can_return;             ///< s_previous is filled
static SemaphoreHandle_t s_lock;               ///< a search and a change of the operating mode exclude each other
static esp_timer_handle_t s_retry;

net_state_t net_state(void)
{
    return s_state;
}

net_try_t net_try_state(void)
{
    return s_try;
}

bool net_has_credentials(void)
{
    return s_have_cred;
}

const char *net_address(void)
{
    return s_has_ip ? s_address : "";
}

const char *net_mac(void)
{
    return s_mac;
}

int net_rssi(void)
{
    int rssi = 0;
    if (s_state != NET_CONNECTED || esp_wifi_sta_get_rssi(&rssi) != ESP_OK)
        return 0;
    return rssi;
}

static void retry_cb(void *arg)
{
    if (!s_ap_mode || s_try == NET_TRY_RUNNING)
        esp_wifi_connect();
}

static void forget_previous(void)
{
    s_can_return = false;
    memset(&s_previous, 0, sizeof s_previous); // do not leave the password in memory
}

// Runs after a failed attempt in normal operation: returns to the previous network or continues the attempt.
static void attempt_failed(int reason)
{
    if (reason == WIFI_REASON_ASSOC_LEAVE)
        return; // the farewell from the previous network
    ESP_LOGW(TAG, "Neues WLAN nicht erreicht (Grund %d)", reason);
    if (++s_try_fails < TRY_FAILS_MAX)
    {
        esp_timer_start_once(s_retry, TRY_PAUSE_US);
        return;
    }
    s_try = NET_TRY_FAILED;
    esp_wifi_set_config(WIFI_IF_STA, &s_previous);
    forget_previous();
    esp_wifi_connect();
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == WIFI_EVENT_STA_START)
    {
        if (s_have_cred && !s_ap_mode)
        {
            esp_wifi_connect();
        }
    }
    else if (id == WIFI_EVENT_STA_DISCONNECTED)
    {
        wifi_event_sta_disconnected_t *d = data;
        s_has_ip = false;
        if (s_ap_mode)
        {
            if (s_try == NET_TRY_RUNNING)
            {
                ESP_LOGW(TAG, "Test-Verbindung fehlgeschlagen (Grund %d)", d->reason);
                if (++s_try_fails >= TRY_FAILS_MAX)
                    s_try = NET_TRY_FAILED;
                else
                    esp_timer_start_once(s_retry, TRY_PAUSE_US);
            }
            return;
        }
        s_state = NET_CONNECTING;
        if (s_can_return)
        {
            attempt_failed(d->reason);
            return;
        }
        ESP_LOGW(TAG, "WLAN getrennt (Grund %d), neuer Versuch", d->reason);
        esp_timer_stop(s_retry);
        esp_timer_start_once(s_retry, RETRY_PAUSE_US);
    }
}

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    const ip_event_got_ip_t *got = data;
    snprintf(s_address, sizeof s_address, IPSTR, IP2STR(&got->ip_info.ip));
    s_has_ip = true;
    ESP_LOGI(TAG, "WLAN verbunden");
    if (s_ap_mode)
    {
        s_try = NET_TRY_OK;
        return;
    }
    forget_previous();
    if (s_try == NET_TRY_RUNNING)
        s_try = NET_TRY_OK;
    s_state = NET_CONNECTED;
}

void net_start_ap(void)
{
    if (!s_ap)
        s_ap = esp_netif_create_default_wifi_ap();
    // Open access point: everything entered travels over the air unencrypted, it must only be active during setup.
    wifi_config_t ap = { 0 };
    strcpy((char *)ap.ap.ssid, APP_NAME);
    ap.ap.ssid_len = (uint8_t)strlen(APP_NAME);
    ap.ap.channel = AP_CHANNEL;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    ap.ap.max_connection = AP_CLIENTS;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_ap_mode = true;
    s_try = NET_TRY_NONE;
    esp_timer_stop(s_retry);
    esp_wifi_disconnect();
    if (s_can_return)
    {
        // The setup interrupts an attempt in normal operation
        esp_wifi_set_config(WIFI_IF_STA, &s_previous);
        forget_previous();
    }
    esp_wifi_set_mode(WIFI_MODE_APSTA); // STA stays on, otherwise it is not possible to search for networks
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    esp_wifi_start();
    s_has_ip = false;
    s_state = NET_AP;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "Einrichtungsmodus: WLAN '%s'", APP_NAME);
}

void net_stop_ap(void)
{
    if (!s_ap_mode)
        return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_ap_mode = false;
    s_try = NET_TRY_NONE;
    esp_wifi_set_mode(WIFI_MODE_STA);
    xSemaphoreGive(s_lock);
    if (s_has_ip)
    {
        s_state = NET_CONNECTED; // the test connection is already up
    }
    else
    {
        s_state = s_have_cred ? NET_CONNECTING : NET_OFF;
        if (s_have_cred)
            esp_wifi_connect();
    }
}

void net_try_credentials(const char *ssid, const char *pass)
{
    wifi_config_t wc = { 0 };
    // A name of 32 characters fills the field completely, the driver then expects no terminator
    memcpy(wc.sta.ssid, ssid, strnlen(ssid, sizeof wc.sta.ssid));
    snprintf((char *)wc.sta.password, sizeof wc.sta.password, "%s", pass);
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    wc.sta.pmf_cfg.capable = true;
    esp_timer_stop(s_retry);
    if (!s_ap_mode && !s_can_return && s_have_cred && esp_wifi_get_config(WIFI_IF_STA, &s_previous) == ESP_OK)
        s_can_return = true;
    s_try_fails = 0;
    s_try = NET_TRY_RUNNING;
    esp_wifi_disconnect();
    esp_wifi_set_config(WIFI_IF_STA, &wc); // stored permanently by the Wi-Fi driver
    memset(&wc, 0, sizeof wc);
    s_have_cred = ssid[0] != 0;
    s_has_ip = false;
    if (!s_ap_mode)
        s_state = NET_CONNECTING;
    esp_wifi_connect();
}

static bool listed(const net_ap_t *list, int n, const char *ssid)
{
    for (int i = 0; i < n; i++)
    {
        if (strcmp(list[i].ssid, ssid) == 0)
        {
            return true;
        }
    }
    return false;
}

int net_scan(net_ap_t *out, int max)
{
    wifi_ap_record_t rec;
    int n = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (esp_wifi_scan_start(NULL, true) == ESP_OK)
    {
        // The driver hands over the strongest network first and frees every record
        while (n < max && esp_wifi_scan_get_ap_record(&rec) == ESP_OK)
        {
            const char *ssid = (const char *)rec.ssid;
            if (!ssid[0] || listed(out, n, ssid))
                continue;
            snprintf(out[n].ssid, sizeof out[n].ssid, "%s", ssid);
            out[n].rssi = rec.rssi;
            out[n].secure = rec.authmode != WIFI_AUTH_OPEN;
            n++;
        }
        esp_wifi_clear_ap_list(); // otherwise the rest stays allocated
    }
    xSemaphoreGive(s_lock);
    return n;
}

void net_init(void)
{
    // At level INFO, the driver writes the name of the network and the IDF the assigned address to the log
    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("esp_netif_handlers", ESP_LOG_WARN);
    s_lock = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(s_lock ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_set_hostname(esp_netif_create_default_wifi_sta(), HOST_NAME);

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_ip, NULL, NULL));
    const esp_timer_create_args_t targs = { .callback = retry_cb, .name = "wifi_retry" };
    ESP_ERROR_CHECK(esp_timer_create(&targs, &s_retry));

    uint8_t mac[6] = { 0 };
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    snprintf(s_mac, sizeof s_mac, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3],
             mac[4], mac[5]);
    ESP_LOGI(TAG, "WLAN-MAC-Adresse: %s", s_mac);

    wifi_config_t wc = { 0 };
    esp_wifi_get_config(WIFI_IF_STA, &wc);
    s_have_cred = wc.sta.ssid[0] != 0;
    memset(&wc, 0, sizeof wc); // do not leave the password on the stack

    if (!s_have_cred)
    {
        ESP_LOGI(TAG, "WLAN nicht eingerichtet");
        return;
    }
    s_state = NET_CONNECTING;
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_start();
}
