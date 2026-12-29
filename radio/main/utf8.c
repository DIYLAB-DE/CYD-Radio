// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdbool.h>
#include <string.h>

#include "utf8.h"

// ===================================================================
// Characters
// ===================================================================

// Returns the length in bytes that the first byte of a character announces, 0 if no character begins with it.
static int announced(unsigned char first)
{
    return first < 0x80 ? 1 : first < 0xC0 ? 0
                          : first < 0xE0   ? 2
                          : first < 0xF0   ? 3
                          : first < 0xF8   ? 4
                                           : 0;
}

// Reads a valid character from [p, end). Returns its length in bytes, 0 if there is none.
static int decode(const unsigned char *p, const unsigned char *end, uint32_t *cp)
{
    static const uint32_t smallest[] = { 0, 0, 0x80, 0x800, 0x10000 };
    const int n = announced(*p);
    if (n == 0 || end - p < n)
        return 0;
    uint32_t c = n == 1 ? *p : *p & (0x7Fu >> n);
    for (int i = 1; i < n; i++)
    {
        if ((p[i] & 0xC0) != 0x80)
            return 0;
        c = c << 6 | (p[i] & 0x3Fu);
    }
    if (c < smallest[n] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000))
        return 0;
    *cp = c;
    return n;
}

static uint32_t next_until(const char **s, const char *end)
{
    uint32_t c = (unsigned char)**s;
    const int n = decode((const unsigned char *)*s, (const unsigned char *)end, &c);
    *s += n ? n : 1;
    return c;
}

uint32_t utf8_next(const char **s)
{
    return next_until(s, *s + strnlen(*s, UTF8_CHAR_MAX));
}

size_t utf8_put(char *dst, size_t room, uint32_t cp)
{
    static const uint8_t lead[] = { 0, 0, 0xC0, 0xE0, 0xF0 };
    const size_t n = cp < 0x80 ? 1 : cp < 0x800 ? 2
                                 : cp < 0x10000 ? 3
                                                : 4;
    if (n >= room || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000))
        return 0;
    for (size_t i = n - 1; i > 0; i--, cp >>= 6)
        dst[i] = (char)(0x80 | (cp & 0x3F));
    dst[0] = (char)(lead[n] | cp);
    return n;
}

// Returns whether [p, end) is the beginning of a character whose last bytes are missing.
static bool cut_off(const unsigned char *p, const unsigned char *end)
{
    if (end - p >= announced(*p))
        return false;
    while (++p < end)
    {
        if ((*p & 0xC0) != 0x80)
        {
            return false;
        }
    }
    return true;
}

// Returns the end of the last complete character, NULL if the text is not UTF-8. An incomplete character at the end only counts as UTF-8 if there is a complete one of several bytes in front of it, otherwise it is a letter in Latin-1.
static const char *utf8_end(const char *s)
{
    const unsigned char *p = (const unsigned char *)s, *end = p + strlen(s);
    bool several = false;
    uint32_t cp;
    while (p < end)
    {
        const int n = decode(p, end, &cp);
        if (n == 0)
            return several && cut_off(p, end) ? (const char *)p : NULL;
        several |= n > 1;
        p += n;
    }
    return (const char *)p;
}

void utf8_copy(char *dst, size_t size, const char *src)
{
    const char *const end = utf8_end(src);
    size_t used = 0;
    while (end ? src < end : *src != 0)
    {
        const uint32_t cp = end ? utf8_next(&src) : (unsigned char)*src++;
        const size_t n = utf8_put(dst + used, size - used, cp);
        if (n == 0)
            break;
        used += n;
    }
    dst[used] = 0;
}

// ===================================================================
// Order of names
// ===================================================================

/**
 * @brief Kinds of characters in the order in which they are sorted
 */
enum
{
    RANK_END,    ///< end of the name
    RANK_SIGN,   ///< space and punctuation
    RANK_NUMBER, ///< a digit
    RANK_LETTER  ///< everything else
};

/**
 * @brief Position while going through a name
 */
typedef struct
{
    const char *p;   ///< next character
    const char *end; ///< end of the name
    uint32_t second; ///< second letter of a character that counts as two, 0 for none
} walk_t;

// Base letters of the characters from U+00C0 and U+0100, "*" for those without one
static const char s_latin1[] = "aaaaaaaceeeeiiiidnooooo*ouuuuytsaaaaaaaceeeeiiiidnooooo*ouuuuyty";
static const char s_extended[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";

_Static_assert(sizeof s_latin1 == 0x100 - 0xC0 + 1, "one letter per character from U+00C0 to U+00FF");
_Static_assert(sizeof s_extended == 0x180 - 0x100 + 1, "one letter per character from U+0100 to U+017F");

// Returns the letter that counts for the order. second receives the letter after it for "ß", "æ" and "œ".
static uint32_t base_letter(uint32_t c, uint32_t *second)
{
    if (c >= 'A' && c <= 'Z')
        return c + ('a' - 'A');
    if (c < 0xC0)
        return c;
    if (c == 0xDF)
        *second = 's';
    if (c == 0xC6 || c == 0xE6 || c == 0x152 || c == 0x153)
        *second = 'e';
    if (c < 0x100)
        return s_latin1[c - 0xC0] == '*' ? c : (uint32_t)s_latin1[c - 0xC0];
    if (c < 0x180)
        return (uint32_t)s_extended[c - 0x100];
    // Greek and Cyrillic capital letters
    if ((c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F))
        return c + 0x20;
    if (c >= 0x400 && c <= 0x40F)
        return c + 0x50;
    return c;
}

// Returns the next letter that counts, 0 at the end.
static uint32_t walk(walk_t *w)
{
    if (w->second)
    {
        const uint32_t c = w->second;
        w->second = 0;
        return c;
    }
    while (w->p < w->end)
    {
        const uint32_t c = next_until(&w->p, w->end);
        // Accents that follow their letter as a character of their own
        if (c >= 0x300 && c <= 0x36F)
            continue;
        return base_letter(c, &w->second);
    }
    return 0;
}

static bool is_digit(uint32_t c)
{
    return c >= '0' && c <= '9';
}

static int rank(uint32_t c)
{
    if (c == 0)
        return RANK_END;
    if (is_digit(c))
        return RANK_NUMBER;
    return c < '0' || (c > '9' && c < 'a') || (c > 'z' && c < 0xC0) || (c >= 0x2000 && c < 0x2070) ? RANK_SIGN : RANK_LETTER;
}

// Compares two numbers whose first digits have already been read, and leaves the characters behind them in x and y.
static int compare_numbers(walk_t *a, walk_t *b, uint32_t *x, uint32_t *y)
{
    int first = 0; // the first digits that differ decide if both numbers have the same length
    while (*x == '0')
        *x = walk(a);
    while (*y == '0')
        *y = walk(b);
    while (is_digit(*x) && is_digit(*y))
    {
        if (first == 0)
            first = (int)*x - (int)*y;
        *x = walk(a);
        *y = walk(b);
    }
    if (is_digit(*x) != is_digit(*y))
        return is_digit(*x) ? 1 : -1;
    return first;
}

int utf8_compare(const char *a, size_t na, const char *b, size_t nb)
{
    walk_t wa = { .p = a, .end = a + na }, wb = { .p = b, .end = b + nb };
    uint32_t x = walk(&wa), y = walk(&wb);
    while (x || y)
    {
        if (rank(x) != rank(y))
            return rank(x) - rank(y);
        if (rank(x) == RANK_NUMBER)
        {
            const int order = compare_numbers(&wa, &wb, &x, &y);
            if (order)
                return order;
            continue;
        }
        if (x != y)
            return x < y ? -1 : 1;
        x = walk(&wa);
        y = walk(&wb);
    }
    // The names only differ in case, accents or leading zeros
    const int order = memcmp(a, b, na < nb ? na : nb);
    return order ? order : (na > nb) - (na < nb);
}
