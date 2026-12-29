// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include "card.h"
#include "radio.h"

card_t g_card = { .list = { .state = LIST_READING, .chosen = -1 }, .picked = -1, .folder = -1, .sought = -1 };

void card_changed(void)
{
    g_card.generation++;
}

// ===================================================================
// The player for the controller
// ===================================================================

void player_browse(bool on)
{
    g_card.browsing = on;
}

void player_turn(int dir)
{
    g_card.turned += dir;
}

void player_leave_folder(void)
{
    g_card.left++;
}

bool player_pick(int row)
{
    g_card.picked = row;
    return !g_card.rows[row].folder;
}

bool player_pick_folder(int row)
{
    if (!g_card.rows[row].folder)
        return false;
    g_card.folder = row;
    return true;
}

void player_step(int dir)
{
    g_card.stepped += dir;
}

bool player_seek(int seconds)
{
    if (g_card.status.length == 0)
        return false;
    g_card.sought = g_card.status.seconds = seconds;
    g_card.seeks++;
    return true;
}

void player_shuffle(bool on)
{
    g_card.shuffled = on;
}

unsigned player_generation(void)
{
    return g_card.generation;
}

void player_get_list(player_list_t *list)
{
    *list = g_card.list;
}

void player_get_row(int row, player_row_t *r)
{
    *r = g_card.rows[row];
}

void radio_play_card(void)
{
    g_card.plays = true;
    g_card.starts++;
}

void radio_card_status(player_status_t *st)
{
    *st = g_card.status;
}
