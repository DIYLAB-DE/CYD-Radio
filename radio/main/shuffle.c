// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <string.h>

#include "shuffle.h"

#define PICKS_MAX 16         ///< picked titles that are remembered
#define ROUNDS    64         ///< rounds in which the titles are exchanged
#define SPREAD    0x9E3779B1 ///< odd number with evenly distributed bits

/**
 * @brief A title picked by hand
 */
typedef struct
{
    uint16_t after; ///< it follows after this many titles of the random order
    uint16_t title; ///< its number, `SHUFFLE_UNKNOWN` or `SHUFFLE_LOST`
} pick_t;

static uint32_t s_seed;
static uint16_t s_titles;
static shuffle_place_t s_at;      ///< place of the current title
static bool s_over;               ///< the pass is finished
static uint8_t s_npicks;          ///< used elements of s_picks
static pick_t s_picks[PICKS_MAX]; ///< picked titles in the order in which they are played

static uint32_t mix(uint32_t x)
{
    x = (x ^ x >> 16) * SPREAD;
    x = (x ^ x >> 15) * SPREAD;
    return x ^ x >> 16;
}

// Mirrors a position at a random point or leaves it where it is. Both positions of a pair decide alike, the same round therefore also leads back.
static uint32_t exchange(uint32_t position, uint32_t round)
{
    const uint32_t n = s_titles, key = mix(s_seed + round * SPREAD);
    const uint32_t mirrored = (key % n + n - position) % n;
    return mix(key + (position > mirrored ? position : mirrored)) & 1 ? mirrored : position;
}

// Returns the title at a position of the random order. No two positions ever lead to the same title.
static int drawn_title(uint32_t position)
{
    for (uint32_t round = 0; round < ROUNDS; round++)
        position = exchange(position, round);
    return (int)position;
}

// Returns the position at which the random order contains a title.
static int drawn_position(uint32_t title)
{
    for (uint32_t round = ROUNDS; round > 0; round--)
        title = exchange(title, round - 1);
    return (int)title;
}

static bool is_pick(const shuffle_place_t *p)
{
    return p->picks > 0 && s_picks[p->picks - 1].after == p->drawn;
}

static int title_at(const shuffle_place_t *p)
{
    if (is_pick(p))
        return s_picks[p->picks - 1].title;
    return p->drawn > 0 ? drawn_title(p->drawn - 1) : SHUFFLE_NONE;
}

// Returns whether the title at a place is left out: a picked one that cannot be found, or one of the random order that has been picked before.
static bool left_out(const shuffle_place_t *p)
{
    const int title = title_at(p);
    if (is_pick(p))
        return title == SHUFFLE_LOST;
    for (int i = 0; i < p->picks; i++)
    {
        if (s_picks[i].title == title)
        {
            return true;
        }
    }
    return false;
}

// Moves a place by one title. Returns false if there is none, the place is then undefined.
static bool move(shuffle_place_t *p, int dir)
{
    do
    {
        if (dir > 0)
        {
            if (p->picks < s_npicks && s_picks[p->picks].after == p->drawn)
                p->picks++;
            else if (p->drawn < s_titles)
                p->drawn++;
            else
                return false;
        }
        else
        {
            if (is_pick(p))
                p->picks--;
            else if (p->drawn > 0)
                p->drawn--;
            if (!is_pick(p) && p->drawn == 0)
                return false;
        }
    } while (left_out(p));
    return true;
}

void shuffle_begin(uint32_t seed, int titles, bool picked)
{
    s_seed = seed;
    s_titles = (uint16_t)titles;
    s_at = (shuffle_place_t){ 0 };
    s_npicks = 0;
    s_over = false;
    if (picked)
        shuffle_pick();
}

void shuffle_restart(uint32_t seed)
{
    const int last = shuffle_current();
    shuffle_begin(seed, s_titles, false);
    while (s_titles > 1 && drawn_title(0) == last)
        s_seed++;
}

void shuffle_set_over(bool over)
{
    s_over = over;
}

bool shuffle_over(void)
{
    return s_over;
}

void shuffle_set_titles(int titles)
{
    s_titles = (uint16_t)titles;
}

int shuffle_titles(void)
{
    return s_titles;
}

void shuffle_pick(void)
{
    if (shuffle_current() == SHUFFLE_UNKNOWN)
        return;
    if (s_npicks == PICKS_MAX)
    {
        memmove(s_picks, s_picks + 1, sizeof *s_picks * --s_npicks);
        s_at.picks -= s_at.picks > 0;
    }
    pick_t *p = &s_picks[s_at.picks];
    memmove(p + 1, p, sizeof *p * (size_t)(s_npicks - s_at.picks));
    *p = (pick_t){ s_at.drawn, SHUFFLE_UNKNOWN };
    s_npicks++;
    s_at.picks++;
}

void shuffle_set_number(int title)
{
    s_picks[s_at.picks - 1].title = (uint16_t)title;
}

int shuffle_current(void)
{
    return title_at(&s_at);
}

// Returns whether a title has already been picked before the pick with this index.
static bool picked_before(int index)
{
    for (int i = 0; i < index; i++)
    {
        if (s_picks[i].title == s_picks[index].title)
        {
            return true;
        }
    }
    return false;
}

bool shuffle_position(int *number, int *titles)
{
    const int current = shuffle_current();
    if (s_titles == 0 || current == SHUFFLE_NONE || current == SHUFFLE_UNKNOWN || current == SHUFFLE_LOST)
        return false;
    *number = s_at.drawn + s_at.picks;
    *titles = s_titles + s_npicks;
    // Only the places that are left out have to be found, not all those in front of the current title
    for (int i = 0; i < s_npicks; i++)
    {
        const pick_t *p = &s_picks[i];
        if (p->title == SHUFFLE_LOST)
        {
            *number -= i < s_at.picks;
            --*titles;
        }
        else if (!picked_before(i))
        {
            const int position = drawn_position(p->title);
            const bool later = position >= p->after;
            *number -= later && position < s_at.drawn;
            *titles -= later;
        }
    }
    return true;
}

int shuffle_look(int steps, shuffle_place_t *to, int *left)
{
    const int dir = steps > 0 ? 1 : -1;
    shuffle_place_t next = s_at;
    bool moved = false;
    while (steps != 0 && move(&next, dir))
    {
        *to = next;
        moved = true;
        steps -= dir;
    }
    *left = steps;
    return moved ? title_at(to) : SHUFFLE_NONE;
}

void shuffle_go(shuffle_place_t to)
{
    s_at = to;
    s_over = false;
}
