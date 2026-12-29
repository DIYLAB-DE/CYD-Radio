// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "gfx.h"
#include "utf8.h"

#define BUF_PIXELS (LCD_WIDTH * 4) ///< size of the buffer, a strip of the full width has 4 rows
#define ELLIPSIS   0x2026          ///< code point of "..."
#define OPAQUE     15              ///< highest opacity of a pixel
#define CORNER_SUB 4               ///< samples per pixel and axis at the rounded corners

static uint16_t s_buf[BUF_PIXELS];

static inline int min_int(int a, int b)
{
    return a < b ? a : b;
}

static inline uint16_t be16(uint16_t v)
{
    return (uint16_t)((v << 8) | (v >> 8));
}

// Mixes two colours, a is the opacity of fg from 0 to OPAQUE.
static uint16_t mix(uint16_t fg, uint16_t bg, int a)
{
    const int fr = fg >> 11, fgn = (fg >> 5) & 0x3F, fb = fg & 0x1F;
    const int br = bg >> 11, bgn = (bg >> 5) & 0x3F, bb = bg & 0x1F;
    const int r = br + ((fr - br) * a + OPAQUE / 2) / OPAQUE;
    const int g = bgn + ((fgn - bgn) * a + OPAQUE / 2) / OPAQUE;
    const int b = bb + ((fb - bb) * a + OPAQUE / 2) / OPAQUE;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static bool outside(int x, int y, int w, int h)
{
    return x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > LCD_WIDTH || y + h > LCD_HEIGHT;
}

// ===================================================================
// Areas
// ===================================================================

void gfx_fill(int x, int y, int w, int h, uint16_t color)
{
    if (x < 0)
    {
        w += x;
        x = 0;
    }
    if (y < 0)
    {
        h += y;
        y = 0;
    }
    w = min_int(w, LCD_WIDTH - x);
    h = min_int(h, LCD_HEIGHT - y);
    if (w <= 0 || h <= 0)
        return;
    const int strip = min_int(h, BUF_PIXELS / w);
    for (int i = 0; i < w * strip; i++)
        s_buf[i] = be16(color);
    for (int done = 0; done < h; done += strip)
        lcd_blit(x, y + done, w, min_int(strip, h - done), s_buf);
}

// Opacity of a pixel of a rounded rectangle, 0 outside of it
static int round_opacity(int px, int py, int w, int h, int r)
{
    if (px >= w)
        return 0;
    const int dx = min_int(px, w - 1 - px), dy = min_int(py, h - 1 - py);
    if (dx >= r || dy >= r)
        return OPAQUE;
    int hits = 0;
    const int radius = 2 * CORNER_SUB * r; // positions in halves of a sample
    for (int i = 0; i < CORNER_SUB * CORNER_SUB; i++)
    {
        const int sx = radius - 2 * (dx * CORNER_SUB + i % CORNER_SUB) - 1, sy = radius - 2 * (dy * CORNER_SUB + i / CORNER_SUB) - 1;
        if (sx * sx + sy * sy <= radius * radius)
        {
            hits++;
        }
    }
    return hits * OPAQUE / (CORNER_SUB * CORNER_SUB);
}

// Draws the columns of a bar from `left` up to but not including `right`.
static void draw_bar(int x, int y, int w, int h, int filled, uint16_t fg, uint16_t track, uint16_t bg, int left, int right)
{
    const int width = right - left;
    if (width <= 0 || outside(x, y, w, h))
        return;
    const int r = h / 2, strip = min_int(h, BUF_PIXELS / width);
    for (int done = 0; done < h; done += strip)
    {
        const int rows = min_int(strip, h - done);
        for (int i = 0; i < width * rows; i++)
        {
            const int column = left + i % width, row = done + i / width;
            const uint16_t c = mix(track, bg, round_opacity(column, row, w, h, r));
            s_buf[i] = be16(mix(fg, c, round_opacity(column, row, filled, h, r)));
        }
        lcd_blit(x + left, y + done, width, rows, s_buf);
    }
}

void gfx_bar(int x, int y, int w, int h, int filled, uint16_t fg, uint16_t track, uint16_t bg)
{
    draw_bar(x, y, w, h, filled, fg, track, bg, 0, w);
}

void gfx_bar_change(int x, int y, int w, int h, int before, int filled, uint16_t fg, uint16_t track, uint16_t bg)
{
    // The round end of the shorter filled part lies in front of its right edge
    const int left = min_int(before, filled) - h / 2, right = before > filled ? before : filled;
    if (before != filled)
        draw_bar(x, y, w, h, filled, fg, track, bg, left > 0 ? left : 0, right);
}

void gfx_round_row(int x, int y, int w, int h, int r, int pitch, int count, const uint16_t *colors, uint16_t bg)
{
    const int all = pitch * count;
    if (outside(x, y, all, h))
        return;
    const int strip = min_int(h, BUF_PIXELS / all);
    for (int done = 0; done < h; done += strip)
    {
        const int rows = min_int(strip, h - done);
        for (int i = 0; i < all * rows; i++)
        {
            const int column = i % all;
            s_buf[i] = be16(mix(colors[column / pitch], bg, round_opacity(column % pitch, done + i / all, w, h, r)));
        }
        lcd_blit(x, y + done, all, rows, s_buf);
    }
}

void gfx_round(int x, int y, int w, int h, int r, uint16_t fg, uint16_t bg)
{
    gfx_round_row(x, y, w, h, r, w, 1, &fg, bg);
}

// ===================================================================
// Characters
// ===================================================================

static const glyph_t *find_glyph(const font_t *f, uint32_t cp)
{
    int lo = 0, hi = f->count - 1;
    while (lo <= hi)
    {
        const int mid = (lo + hi) / 2;
        const uint32_t m = f->glyphs[mid].cp;
        if (m == cp)
            return &f->glyphs[mid];
        if (m < cp)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return NULL;
}

static const glyph_t *glyph_or_fallback(const font_t *f, uint32_t cp)
{
    const glyph_t *g = find_glyph(f, cp);
    return g ? g : find_glyph(f, '?');
}

// Correction of the distance between two characters in 1/FONT_ADVANCE_UNIT pixels
static int kerning(const font_t *f, uint32_t first, uint32_t second)
{
    int lo = 0, hi = f->nkerns - 1;
    const uint32_t key = first << 8 | second;
    if (first > UINT8_MAX || second > UINT8_MAX)
        return 0;
    while (lo <= hi)
    {
        const int mid = (lo + hi) / 2;
        const uint32_t m = (uint32_t)f->kerns[mid].first << 8 | f->kerns[mid].second;
        if (m == key)
            return f->kerns[mid].dist * f->size * FONT_ADVANCE_UNIT / FONT_KERN_UNIT;
        if (m < key)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return 0;
}

/**
 * @brief Position while going through a text
 */
typedef struct
{
    int pos;       ///< pen position in 1/FONT_ADVANCE_UNIT pixels
    uint32_t prev; ///< previous character, 0 at the beginning
} pen_t;

// Moves the pen to the position of the next character. The caller adds the advance width afterwards.
static void pen_to(pen_t *pen, const font_t *f, const glyph_t *g)
{
    pen->pos += kerning(f, pen->prev, g->cp);
    pen->prev = g->cp;
}

// Width of [s, end) in 1/FONT_ADVANCE_UNIT pixels, followed by the character more if given
static int width_range(const font_t *f, const char *s, const char *end, const glyph_t *more)
{
    pen_t pen = { 0 };
    while (s < end && *s)
    {
        const glyph_t *g = glyph_or_fallback(f, utf8_next(&s));
        if (g)
        {
            pen_to(&pen, f, g);
            pen.pos += g->adv;
        }
    }
    if (more)
    {
        pen_to(&pen, f, more);
        pen.pos += more->adv;
    }
    return pen.pos;
}

static int to_pixels(int pos)
{
    return (pos + FONT_ADVANCE_UNIT / 2) / FONT_ADVANCE_UNIT;
}

int gfx_text_width(const font_t *f, const char *s)
{
    return (width_range(f, s, s + strlen(s), NULL) + FONT_ADVANCE_UNIT - 1) / FONT_ADVANCE_UNIT;
}

int gfx_middle(const font_t *f, int y, int h)
{
    const glyph_t *g = find_glyph(f, 'H');
    return y + (h + (g ? g->h : f->ascent) + 1) / 2;
}

// ===================================================================
// Text and icons
// ===================================================================

/**
 * @brief A strip of a field while text is being drawn into it
 */
typedef struct
{
    int y;         ///< first row of the strip in the field
    int w;         ///< width of the field
    int rows;      ///< number of rows
    uint16_t *lut; ///< colour for each opacity, high byte first
} strip_t;

static void draw_glyph(const strip_t *s, const font_t *f, const glyph_t *g, int gx, int gy)
{
    const uint8_t *d = f->data + g->off;
    for (int r = 0; r < g->h; r++)
    {
        const int row = gy + g->yo + r - s->y;
        if (row < 0 || row >= s->rows)
            continue;
        uint16_t *dst = s_buf + row * s->w;
        int i = r * g->w;
        for (int c = 0; c < g->w; c++, i++)
        {
            const int a = (i & 1) ? (d[i >> 1] & 0x0F) : (d[i >> 1] >> 4), px = gx + g->xo + c;
            if (a && px >= 0 && px < s->w)
            {
                dst[px] = s->lut[a];
            }
        }
    }
}

// Fills the field and draws [s, end), followed by the character more if given. start is the pen position in the field in 1/FONT_ADVANCE_UNIT pixels, top the row of the field in which the line of text begins.
static void draw_field(int x, int y, int w, int h, const font_t *f, uint16_t fg, uint16_t bg, int start, int top, const char *s, const char *end, const glyph_t *more)
{
    uint16_t lut[OPAQUE + 1];
    if (outside(x, y, w, h))
        return;
    for (int a = 0; a <= OPAQUE; a++)
        lut[a] = be16(mix(fg, bg, a));

    const int height = min_int(h, BUF_PIXELS / w);
    for (int done = 0; done < h; done += height)
    {
        const strip_t strip = { .y = done, .w = w, .rows = min_int(height, h - done), .lut = lut };
        for (int i = 0; i < w * strip.rows; i++)
            s_buf[i] = lut[0];
        pen_t pen = { .pos = start };
        const char *p = s;
        while (p < end && *p)
        {
            const glyph_t *g = glyph_or_fallback(f, utf8_next(&p));
            if (g)
            {
                pen_to(&pen, f, g);
                draw_glyph(&strip, f, g, to_pixels(pen.pos), top);
                pen.pos += g->adv;
            }
        }
        if (more)
        {
            pen_to(&pen, f, more);
            draw_glyph(&strip, f, more, to_pixels(pen.pos), top);
        }
        lcd_blit(x, y + done, w, strip.rows, s_buf);
    }
}

// Longest beginning of [s, end) that fits into w pixels, followed by the character more if given
static const char *fit(const font_t *f, const char *s, const char *end, int w, const glyph_t *more)
{
    const char *p = s, *best = s;
    while (p < end && *p)
    {
        utf8_next(&p);
        if (width_range(f, s, p, more) > w * FONT_ADVANCE_UNIT)
            break;
        best = p;
    }
    return best;
}

static const char *trim_end(const char *s, const char *end)
{
    while (end > s && end[-1] == ' ')
        end--;
    return end;
}

// Draws [s, end) into the field. Text that is too long ends with "...".
static void draw_line(int x, int y, int w, int h, int base, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s, const char *end)
{
    const glyph_t *more = NULL;
    if (width_range(f, s, end, NULL) > w * FONT_ADVANCE_UNIT)
    {
        more = glyph_or_fallback(f, ELLIPSIS);
        end = trim_end(s, fit(f, s, end, w, more));
    }
    const int rest = w * FONT_ADVANCE_UNIT - width_range(f, s, end, more);
    const int start = align == ALIGN_CENTER ? rest / 2 : align == ALIGN_RIGHT ? rest
                                                                              : 0;
    draw_field(x, y, w, h, f, fg, bg, start, base - f->ascent - y, s, end, more);
}

void gfx_text(int x, int y, int w, int h, int base, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s)
{
    draw_line(x, y, w, h, base, f, fg, bg, align, s, s + strlen(s));
}

void gfx_icon(int x, int y, int w, int h, const font_t *f, uint16_t fg, uint16_t bg, const char *icon)
{
    const char *end = icon;
    const glyph_t *g = *icon ? find_glyph(f, utf8_next(&end)) : NULL;
    const int left = g ? (w - g->adv / FONT_ADVANCE_UNIT) / 2 : 0;
    draw_field(x, y, w, h, f, fg, bg, left * FONT_ADVANCE_UNIT, (h - f->height) / 2, icon, g ? end : icon, NULL);
}

void gfx_text_wrap(int x, int y, int w, int line_h, int max_lines, const font_t *f, uint16_t fg, uint16_t bg, int align, const char *s)
{
    const char *end = s + strlen(s);
    for (int line = 0; line < max_lines; line++, y += line_h)
    {
        while (*s == ' ')
            s++;
        const char *stop = end;
        if (line < max_lines - 1 && width_range(f, s, end, NULL) > w * FONT_ADVANCE_UNIT)
        {
            // Break at the last space that still fits, without one in the middle of the word
            const char *cut = fit(f, s, end, w, NULL);
            stop = cut;
            while (stop > s && *stop != ' ')
                stop--;
            if (stop == s)
                stop = cut;
        }
        draw_line(x, y, w, line_h, gfx_middle(f, y, line_h), f, fg, bg, align, s, trim_end(s, stop));
        s = stop;
    }
}
