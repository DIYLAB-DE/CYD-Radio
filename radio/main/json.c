// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdarg.h>
#include <stdio.h>

#include "json.h"

void json_begin(json_t *j, char *buf, size_t size)
{
    *j = (json_t){ .buf = buf, .size = size };
    buf[0] = 0;
}

void json_add(json_t *j, const char *format, ...)
{
    const size_t left = j->size - j->len;
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(j->buf + j->len, left, format, args);
    va_end(args);
    if (n >= 0 && (size_t)n < left)
    {
        j->len += (size_t)n;
    }
    else
    {
        j->buf[j->len] = 0;
        j->full = true;
    }
}

static void put(json_t *j, char c)
{
    if (j->len + 1 >= j->size)
    {
        j->full = true;
        return;
    }
    j->buf[j->len++] = c;
    j->buf[j->len] = 0;
}

void json_string(json_t *j, const char *s)
{
    const size_t start = j->len;
    put(j, '"');
    for (; *s && !j->full; s++)
    {
        if (*s == '"' || *s == '\\')
            put(j, '\\');
        put(j, (unsigned char)*s < ' ' ? ' ' : *s);
    }
    put(j, '"');
    if (j->full)
    {
        j->len = start;
        j->buf[start] = 0;
    }
}
