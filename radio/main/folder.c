// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <string.h>
#include <strings.h>

#include "folder.h"
#include "utf8.h"

#define ENDING     ".mp3" ///< ending of the files that count as titles
#define STEP_CHUNK 32     ///< entries that folder_step() looks at between two calls of stop()

// ===================================================================
// Paths and entries
// ===================================================================

static const char *path_part(const entry_t *e)
{
    return e->id[0] ? e->id : e->name;
}

static bool append(char *path, const char *part)
{
    const size_t len = strlen(path);
    if (len + 1 + strlen(part) >= FOLDER_PATH_SIZE)
        return false;
    path[len] = '/';
    strcpy(path + len + 1, part);
    return true;
}

bool folder_join(char *path, const entry_t *e)
{
    return append(path, path_part(e));
}

bool folder_parent(char *path)
{
    char *slash = strrchr(path, '/');
    if (!slash)
        return false;
    *slash = 0;
    return true;
}

static bool is_title(const char *name)
{
    const size_t len = strlen(name);
    return len > strlen(ENDING) && strcasecmp(name + len - strlen(ENDING), ENDING) == 0;
}

// The short name contains every character of the path only if all of them are ASCII, other ones depend on the code page.
static bool is_ascii(const char *s)
{
    while (*s && (unsigned char)*s < 0x80)
        s++;
    return *s == 0;
}

static const char *short_name(const FILINFO *info)
{
    return is_ascii(info->altname) ? info->altname : "";
}

static void take(entry_t *e, const FILINFO *info)
{
    e->folder = info->fattrib & AM_DIR;
    strcpy(e->id, short_name(info));
    strcpy(e->name, info->fname);
}

FRESULT folder_entry(folder_scan_t *s, char *path, entry_t *e)
{
    char *slash = strrchr(path, '/');
    e->name[0] = 0;
    if (!slash)
        return FR_NO_FILE;
    *slash = 0;
    FRESULT r = f_opendir(&s->dir, path);
    *slash = '/';
    while (r == FR_OK && !e->name[0])
    {
        r = f_readdir(&s->dir, &s->info);
        if (r == FR_OK && !s->info.fname[0])
            r = FR_NO_FILE;
        else if (r == FR_OK && (strcmp(s->info.altname, slash + 1) == 0 || strcmp(s->info.fname, slash + 1) == 0))
            take(e, &s->info);
    }
    f_closedir(&s->dir);
    return r;
}

// Returns the length of the name that counts for the order. The ending of a title does not, "Track.mp3" would otherwise come after "Track 2.mp3".
static size_t sorted_length(const entry_t *e)
{
    return strlen(e->name) - (e->folder ? 0 : strlen(ENDING));
}

int folder_compare(const entry_t *a, const entry_t *b)
{
    if (a->folder != b->folder)
        return a->folder ? -1 : 1;
    const int order = utf8_compare(a->name, sorted_length(a), b->name, sorted_length(b));
    return order ? order : strcmp(a->name, b->name);
}

// ===================================================================
// Pass through a folder
// ===================================================================

static bool counts(const FILINFO *info, folder_filter_t filter)
{
    // Names that begin with a dot belong to companions created by some computers. FatFs delivers "?" for a name it cannot represent
    if ((info->fattrib & (AM_HID | AM_SYS)) || info->fname[0] == '.' || info->fname[0] == '?')
        return false;
    if (info->fattrib & AM_DIR)
        return filter != FOLDER_TITLES;
    return filter != FOLDER_FOLDERS && is_title(info->fname);
}

// Keeps the n largest entries in ascending order at the end of `list`.
static void keep_largest(entry_t *list, int n, int *got, const entry_t *e)
{
    int i = n - *got; // first element of the list that is used
    if (n == 0 || (*got == n && folder_compare(e, &list[0]) < 0))
        return;
    if (*got < n)
        (*got)++;
    else
        i++;
    // Smaller entries move one place towards the beginning
    for (; i < n && folder_compare(&list[i], e) < 0; i++)
        list[i - 1] = list[i];
    list[i - 1] = *e;
}

// Keeps the n smallest entries in ascending order at the beginning of `list`.
static void keep_smallest(entry_t *list, int n, int *got, const entry_t *e)
{
    int i = *got;
    if (n == 0 || (*got == n && folder_compare(e, &list[n - 1]) > 0))
        return;
    if (*got < n)
        (*got)++;
    else
        i--;
    for (; i > 0 && folder_compare(&list[i - 1], e) > 0; i--)
        list[i] = list[i - 1];
    list[i] = *e;
}

FRESULT folder_open(folder_scan_t *s, const char *path)
{
    s->got_before = s->got_after = s->smaller = s->count = 0;
    s->found = false;
    if (s->n_before > 0)
        memset(s->before, 0, sizeof *s->before * (size_t)s->n_before);
    if (s->n_after > 0)
        memset(s->after, 0, sizeof *s->after * (size_t)s->n_after);
    return f_opendir(&s->dir, path);
}

FRESULT folder_read(folder_scan_t *s, int entries, bool *done)
{
    entry_t e;
    *done = false;
    while (entries-- > 0)
    {
        const FRESULT r = f_readdir(&s->dir, &s->info);
        if (r != FR_OK || !s->info.fname[0])
        {
            f_closedir(&s->dir);
            *done = r == FR_OK;
            return r;
        }
        if (!counts(&s->info, s->filter))
            continue;
        s->count++;
        take(&e, &s->info);
        const int order = s->anchor ? folder_compare(&e, s->anchor) : 0;
        s->smaller += order < 0;
        s->found |= s->anchor && order == 0;
        if (order < 0 || !s->anchor)
            keep_largest(s->before, s->n_before, &s->got_before, &e);
        if (order > 0 || !s->anchor)
            keep_smallest(s->after, s->n_after, &s->got_after, &e);
    }
    return FR_OK;
}

// ===================================================================
// Tour of the card
// ===================================================================

_Static_assert(FF_FS_LOCK == 0, "a tour that is given up leaves its folders open");

FRESULT folder_tour_open(folder_tour_t *t)
{
    t->path[0] = 0;
    t->titles = t->depth = 0;
    t->at_title = false;
    return f_opendir(&t->dir[0], t->path);
}

FRESULT folder_tour_read(folder_tour_t *t, int *entries, tour_event_t *event)
{
    *event = TOUR_PAUSE;
    if (t->at_title)
        folder_parent(t->path);
    t->at_title = false;
    while (*entries > 0)
    {
        --*entries;
        const FRESULT r = f_readdir(&t->dir[t->depth], &t->info);
        if (r != FR_OK)
            return r;
        if (!t->info.fname[0])
        {
            f_closedir(&t->dir[t->depth]);
            if (t->depth == 0)
            {
                *event = TOUR_END;
                return FR_OK;
            }
            t->depth--;
            folder_parent(t->path);
            continue;
        }
        const bool folder = t->info.fattrib & AM_DIR;
        const char *id = short_name(&t->info);
        if (!counts(&t->info, FOLDER_ALL) || (folder && t->depth == FOLDER_DEPTH) || !append(t->path, id[0] ? id : t->info.fname))
            continue;
        if (folder)
        {
            *entries = 0;
            return f_opendir(&t->dir[++t->depth], t->path);
        }
        t->titles++;
        t->at_title = true;
        *event = TOUR_TITLE;
        return FR_OK;
    }
    return FR_OK;
}

void folder_tour_entry(const folder_tour_t *t, entry_t *e)
{
    take(e, &t->info);
}

// ===================================================================
// Search across folders
// ===================================================================

// Looks for the neighbour of w->at in w->path. If its name is empty, for the first or the last entry.
static FRESULT neighbour(folder_walk_t *w, folder_filter_t filter, int dir, folder_stop_t stop, void *ctx, bool *stopped)
{
    folder_scan_t *s = &w->scan;
    bool done = false;
    s->filter = filter;
    s->anchor = w->at.name[0] ? &w->at : NULL;
    s->before = s->after = &w->found;
    s->n_before = dir < 0;
    s->n_after = dir > 0;
    FRESULT r = folder_open(s, w->path);
    while (r == FR_OK && !done)
    {
        if (stop(ctx))
        {
            *stopped = true;
            f_closedir(&s->dir);
            return FR_OK;
        }
        r = folder_read(s, STEP_CHUNK, &done);
    }
    return r;
}

FRESULT folder_step(folder_walk_t *w, int dir, folder_stop_t stop, void *ctx, bool *ok)
{
    folder_filter_t filter = FOLDER_TITLES;
    bool stopped = false;
    *ok = false;
    for (;;)
    {
        FRESULT r = neighbour(w, filter, dir, stop, ctx, &stopped);
        if (r != FR_OK || stopped)
            return r;
        if (w->found.name[0] && filter == FOLDER_TITLES)
        {
            *ok = true;
            return FR_OK;
        }
        if (w->found.name[0])
        {
            // Forwards, the titles of a folder come before its subfolders. Backwards, they come after them. A folder whose path would be too long is left out
            const bool entered = folder_join(w->path, &w->found);
            filter = entered && dir > 0 ? FOLDER_TITLES : FOLDER_FOLDERS;
            w->at = w->found;
            if (entered)
                w->at.name[0] = 0;
            continue;
        }
        if (filter == (dir > 0 ? FOLDER_TITLES : FOLDER_FOLDERS))
        {
            // Second half of the folder
            filter = dir > 0 ? FOLDER_FOLDERS : FOLDER_TITLES;
            w->at.name[0] = 0;
            continue;
        }
        // The folder is done, the search continues next to it. The path only ever changes by whole names, its length is enough to recognise the folder that must not be left
        if (strlen(w->path) <= w->root)
            return FR_OK;
        r = folder_entry(&w->scan, w->path, &w->at);
        if (r != FR_OK)
            return r;
        folder_parent(w->path);
        filter = FOLDER_FOLDERS;
    }
}
