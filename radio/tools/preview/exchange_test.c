// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "exchange.h"

#include "flash.h"

// Imports the files that arrive on the standard input and reports every result, see ../exchange_test.py. Every file is preceded by its length and by the way it is cut into pieces, both as numbers of 32 bits.

#define PIECE_MAX  700   ///< longest piece
#define BUF_MAX    1200  ///< size of the buffer in the web server
#define EXPORT_MAX 65536 ///< longest exported file
#define PAGE       4096  ///< smallest area whose access can be forbidden

static char s_export[EXPORT_MAX], s_last[EXPORT_MAX]; ///< file exported after the present and after the previous import

// Returns the end of a block of one page, any access behind it ends the program.
static char *guarded_end(void)
{
    char *p = mmap(NULL, 2 * PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED || mprotect(p + PAGE, PAGE, PROT_NONE) != 0)
        exit(1);
    return p + PAGE;
}

static size_t export_all(char *out)
{
    static char *end;
    export_t ex;
    size_t len = 0;
    const size_t size = EXPORT_ENTRY_MAX + 1 + (size_t)(rand() % (BUF_MAX - EXPORT_ENTRY_MAX));
    end = end ? end : guarded_end();
    char *const buf = end - size;
    export_begin(&ex);
    for (;;)
    {
        const int n = export_read(&ex, buf, size);
        if (n < 0 || len + (size_t)n >= EXPORT_MAX)
        {
            printf("FEHLER beim Export\n");
            exit(1);
        }
        if (n == 0)
            break;
        memcpy(out + len, buf, (size_t)n);
        len += (size_t)n;
    }
    out[len] = 0;
    return len;
}

// Feeds a file in pieces. 0 stands for the size used by the web server, any other number for the longest random piece.
static bool import(import_t *im, const char *data, size_t len, uint32_t pieces)
{
    static char *end;
    bool ok = true;
    end = end ? end : guarded_end();
    import_begin(im);
    for (size_t at = 0; ok && at < len;)
    {
        size_t n = pieces ? 1 + (size_t)rand() % (pieces < PIECE_MAX ? pieces : PIECE_MAX) : 448;
        n = n < len - at ? n : len - at;
        memcpy(end - n, data + at, n);
        ok = import_feed(im, end - n, n);
        at += n;
    }
    return ok && import_end(im);
}

int main(void)
{
    uint32_t head[2];
    import_t *const im = (import_t *)guarded_end() - 1;
    flash_create();
    stations_init();
    export_all(s_last);
    while (fread(head, sizeof head, 1, stdin) == 1)
    {
        char *data = malloc(head[0] ? head[0] : 1);
        if (head[0] && fread(data, head[0], 1, stdin) != 1)
            return 1;
        const bool ok = import(im, data, head[0], head[1]);
        free(data);
        if (ok != (im->result.error == IMPORT_OK))
            printf("FEHLER: widersprüchliches Ergebnis\n");
        printf("%s %s %d %d %d %d", import_error_name(im->result.error), im->result.field ? im->result.field : "-", im->result.slot, im->result.entry, im->result.used, im->result.favourites);
        for (int i = 0; ok && i < STATIONS_SLOTS; i++)
        {
            if (im->result.changed[i / 8] >> i % 8 & 1)
                printf(" %d", i + 1);
        }
        putchar('\n');
        // Until the commit, and after an error for good, the previous list applies
        export_all(s_export);
        if (strcmp(s_export, s_last) != 0)
            printf("FEHLER: Die alte Liste ist verändert\n");
        if (ok != stations_replace_commit())
            printf("FEHLER beim Umschalten\n");
        const size_t len = export_all(s_last);
        printf("%zu\n", ok ? len : 0);
        if (ok)
            fwrite(s_last, len, 1, stdout);
    }
    return 0;
}
