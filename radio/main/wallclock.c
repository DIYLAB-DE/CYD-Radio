// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdint.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_netif_sntp.h"

#include "net.h"
#include "settings.h"
#include "wallclock.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

#define SERVER     "pool.ntp.org" ///< source of the time, asked once an hour
#define KNOWN_FROM 1767225600     ///< start of 2026, an earlier time means that none has been received since power-on

/**
 * @brief A time zone
 */
typedef struct
{
    int8_t id;         ///< stored value, must never be given to another time zone
    text_key_t name;   ///< name
    text_key_t cities; ///< well-known cities
    const char *rule;  ///< difference from UTC and rule for summer time in the POSIX format
} zone_t;

static const zone_t s_zones[] = {
    { 1, TEXT_ZONE_HAWAII, TEXT_CITIES_HAWAII, "HST10" },
    { 2, TEXT_ZONE_ALASKA, TEXT_CITIES_ALASKA, "AKST9AKDT,M3.2.0,M11.1.0" },
    { 3, TEXT_ZONE_PACIFIC, TEXT_CITIES_PACIFIC, "PST8PDT,M3.2.0,M11.1.0" },
    { 4, TEXT_ZONE_MOUNTAIN, TEXT_CITIES_MOUNTAIN, "MST7MDT,M3.2.0,M11.1.0" },
    { 5, TEXT_ZONE_ARIZONA, TEXT_CITIES_ARIZONA, "MST7" },
    { 6, TEXT_ZONE_CENTRAL, TEXT_CITIES_CENTRAL, "CST6CDT,M3.2.0,M11.1.0" },
    { 7, TEXT_ZONE_MEXICO, TEXT_CITIES_MEXICO, "CST6" },
    { 8, TEXT_ZONE_EASTERN, TEXT_CITIES_EASTERN, "EST5EDT,M3.2.0,M11.1.0" },
    { 9, TEXT_ZONE_ATLANTIC, TEXT_CITIES_ATLANTIC, "AST4ADT,M3.2.0,M11.1.0" },
    { 10, TEXT_ZONE_BRAZIL, TEXT_CITIES_BRAZIL, "<-03>3" },
    { 11, TEXT_ZONE_AZORES, TEXT_CITIES_AZORES, "<-01>1<+00>,M3.5.0/0,M10.5.0/1" },
    { 12, TEXT_ZONE_ICELAND, TEXT_CITIES_ICELAND, "GMT0" },
    { 13, TEXT_ZONE_WEST, TEXT_CITIES_WEST, "GMT0BST,M3.5.0/1,M10.5.0" },
    { 0, TEXT_ZONE_MIDDLE, TEXT_CITIES_MIDDLE, "CET-1CEST,M3.5.0,M10.5.0/3" },
    { 14, TEXT_ZONE_EAST, TEXT_CITIES_EAST, "EET-2EEST,M3.5.0/3,M10.5.0/4" },
    { 15, TEXT_ZONE_AFRICA, TEXT_CITIES_AFRICA, "SAST-2" },
    { 16, TEXT_ZONE_TURKEY, TEXT_CITIES_TURKEY, "<+03>-3" },
    { 17, TEXT_ZONE_GULF, TEXT_CITIES_GULF, "<+04>-4" },
    { 18, TEXT_ZONE_INDIA, TEXT_CITIES_INDIA, "IST-5:30" },
    { 19, TEXT_ZONE_THAILAND, TEXT_CITIES_THAILAND, "<+07>-7" },
    { 20, TEXT_ZONE_CHINA, TEXT_CITIES_CHINA, "CST-8" },
    { 21, TEXT_ZONE_JAPAN, TEXT_CITIES_JAPAN, "JST-9" },
    { 22, TEXT_ZONE_AUSTRALIA, TEXT_CITIES_AUSTRALIA, "AEST-10AEDT,M10.1.0,M4.1.0/3" },
    { 23, TEXT_ZONE_ZEALAND, TEXT_CITIES_ZEALAND, "NZST-12NZDT,M9.5.0,M4.1.0/3" },
};

static const char *TAG = "clock";
static int s_zone;    ///< index of the selected time zone
static bool s_ready;  ///< the service is set up
static bool s_online; ///< the Wi-Fi was connected during the last pass

static int find_zone(int id)
{
    int middle = 0;
    for (int i = 0; i < COUNT(s_zones); i++)
    {
        if (s_zones[i].id == id)
            return i;
        if (s_zones[i].id == SETTINGS_ZONE_DEFAULT)
        {
            middle = i;
        }
    }
    return middle;
}

static void apply_zone(void)
{
    setenv("TZ", s_zones[s_zone].rule, 1);
    tzset();
}

void wallclock_init(void)
{
    s_zone = find_zone(settings_zone());
    apply_zone();
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(SERVER);
    cfg.start = false;
    cfg.wait_for_sync = false;
    s_ready = esp_netif_sntp_init(&cfg) == ESP_OK;
    if (!s_ready)
        ESP_LOGE(TAG, "Uhrzeit aus dem Netz nicht möglich");
}

void wallclock_tick(void)
{
    const bool online = net_state() == NET_CONNECTED;
    // Every new connection asks again, otherwise the pause after a failed attempt grows to several minutes
    if (online && !s_online && s_ready)
        esp_netif_sntp_start();
    s_online = online;
}

bool wallclock_now(struct tm *t)
{
    const time_t now = time(NULL);
    localtime_r(&now, t);
    return now >= KNOWN_FROM;
}

int wallclock_zones(void)
{
    return COUNT(s_zones);
}

text_key_t wallclock_zone_name(int index)
{
    return s_zones[index].name;
}

text_key_t wallclock_zone_cities(int index)
{
    return s_zones[index].cities;
}

int wallclock_zone(void)
{
    return s_zone;
}

void wallclock_set_zone(int index)
{
    s_zone = index;
    settings_set_zone(s_zones[index].id);
    apply_zone();
}
