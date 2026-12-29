// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#ifndef STATS_H
#define STATS_H

// Free memory, failed allocations and free stacks for the serial console.

/**
 * @brief Starts counting failed allocations, belongs at the very beginning
 */
void stats_init(void);

/**
 * @brief Prints free memory, failed allocations and the smallest free stacks
 */
void stats_print_now(void);

#endif // STATS_H
