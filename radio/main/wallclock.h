// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef WALLCLOCK_H
#define WALLCLOCK_H

#include <stdbool.h>
#include <time.h>
#include "text.h"

// Time of day from the network and the time zones the user can choose from. All functions may only be called from the controller task, except wallclock_zones(), wallclock_zone_name() and wallclock_zone_cities().

/**
 * @brief Applies the stored time zone
 *
 * Needs settings_init() and net_init().
 */
void wallclock_init(void);

/**
 * @brief Asks for the time as soon as the Wi-Fi is connected, called about every 20 ms
 */
void wallclock_tick(void);

/**
 * @brief Returns the local time
 * @param t Destination
 * @return false as long as the time is unknown
 */
bool wallclock_now(struct tm *t);

/**
 * @brief Returns the number of time zones, they are sorted from west to east
 */
int wallclock_zones(void);

/**
 * @brief Returns the name of a time zone
 * @param index Time zone from 0
 */
text_key_t wallclock_zone_name(int index);

/**
 * @brief Returns well-known cities in a time zone
 * @param index Time zone from 0
 */
text_key_t wallclock_zone_cities(int index);

/**
 * @brief Returns the selected time zone, Central Europe before the first change
 */
int wallclock_zone(void);

/**
 * @brief Selects and stores a time zone
 * @param index Time zone from 0
 */
void wallclock_set_zone(int index);

#endif // WALLCLOCK_H
