// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diskio.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "folder.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "player.h"
#include "sdcard.h"
#include "shuffle.h"
#include "tags.h"
#include "utf8.h"

// Tests everything that reads the SD card with the file system of the firmware on a card in the memory of the computer. All names are invented.

#define SECTOR       512
#define CARD_SECTORS (40u * 1024 * 2) ///< 40 MB, enough for FAT32 with clusters of one sector
#define FRAME_SIZE   417              ///< MP3 frame with 128 kbit/s at 44.1 kHz
#define FRAME_PCM    1152             ///< stereo pairs per frame
#define NEVER        0x7FFFFFFF

#define CHECK(ok, ...)                                      \
    do                                                      \
    {                                                       \
        s_checks++;                                         \
        if (!(ok))                                          \
        {                                                   \
            printf("%s:%d: %s: ", __func__, __LINE__, #ok); \
            printf(" " __VA_ARGS__);                        \
            printf("\n");                                   \
            s_failed++;                                     \
            if (s_failed > 20)                              \
                exit(1);                                    \
        }                                                   \
    } while (0)

static int s_checks, s_failed;

// ===================================================================
// Card, time and memory
// ===================================================================

static uint8_t *s_disk;               ///< content of the card, NULL while none is inserted
static bool s_formatted = true;       ///< the card has a file system that can be read
static int s_reads;                   ///< sectors read
static int s_reads_left = NEVER;      ///< the card is pulled after this many sectors
static void (*s_read_hook)(void);     ///< called with every sector that is read
static LBA_t s_bad_first, s_bad_last; ///< damaged sectors, 0 for none
static int s_mounts;                  ///< the card is mounted
static int s_opened;                  ///< how often the card has been mounted
static int s_heap_left = NEVER;       ///< allocations that still succeed
static int64_t s_time_us;
static int s_sector_us = 400; ///< time for reading a sector
static uint32_t s_card_mark;  ///< changes with every card that is prepared
static int s_known_titles;    ///< titles counted when the radio was switched on, 0 if they were not

PARTITION VolToPart[FF_VOLUMES]; ///< the file system is looked for on the only drive

DSTATUS disk_initialize(BYTE drive)
{
    return 0;
}

DSTATUS disk_status(BYTE drive)
{
    return 0;
}

DRESULT disk_read(BYTE drive, BYTE *buf, LBA_t sector, UINT count)
{
    for (; count > 0; count--, sector++, buf += SECTOR)
    {
        if (s_reads_left <= 0 || !s_disk || sector >= CARD_SECTORS)
            return RES_ERROR;
        if (s_reads_left != NEVER)
            s_reads_left--;
        if (s_bad_first && sector >= s_bad_first && sector <= s_bad_last)
            return RES_ERROR;
        s_reads++;
        if (s_read_hook)
            s_read_hook();
        s_time_us += s_sector_us;
        memcpy(buf, s_disk + (size_t)sector * SECTOR, SECTOR);
    }
    return RES_OK;
}

static bool s_writable; ///< the test is preparing a card. The firmware never writes

DRESULT disk_write(BYTE drive, const BYTE *buf, LBA_t sector, UINT count)
{
    CHECK(s_writable, "Schreibzugriff auf Sektor %u", (unsigned)sector);
    memcpy(s_disk + (size_t)sector * SECTOR, buf, (size_t)count * SECTOR);
    return RES_OK;
}

DRESULT disk_ioctl(BYTE drive, BYTE cmd, void *buf)
{
    if (cmd == GET_SECTOR_COUNT)
        *(LBA_t *)buf = CARD_SECTORS;
    if (cmd == GET_BLOCK_SIZE)
        *(DWORD *)buf = 1;
    if (cmd == GET_SECTOR_SIZE)
        *(WORD *)buf = SECTOR;
    return RES_OK;
}

DWORD get_fattime(void)
{
    return (DWORD)(2026 - 1980) << 25 | 12u << 21 | 26u << 16;
}

static bool heap_ok(void)
{
    if (s_heap_left == NEVER)
        return true;
    return s_heap_left > 0 && s_heap_left-- > 0;
}

void *heap_caps_calloc(size_t n, size_t size, unsigned caps)
{
    return heap_ok() ? calloc(n, size) : NULL;
}

void *ff_memalloc(UINT size)
{
    return heap_ok() ? malloc(size) : NULL;
}

void ff_memfree(void *p)
{
    free(p);
}

int ff_mutex_create(int vol)
{
    return 1;
}

void ff_mutex_delete(int vol)
{
}

int ff_mutex_take(int vol)
{
    return 1;
}

void ff_mutex_give(int vol)
{
}

int64_t esp_timer_get_time(void)
{
    return s_time_us;
}

void vTaskDelay(TickType_t ticks)
{
    s_time_us += (int64_t)ticks * 1000;
}

uint32_t esp_random(void)
{
    return (uint32_t)rand() << 16 ^ (uint32_t)rand();
}

uint32_t sdcard_mark(void)
{
    return s_card_mark;
}

int sdcard_titles(void)
{
    return s_known_titles;
}

sd_state_t sdcard_open(FATFS *fs)
{
    s_opened++;
    CHECK(s_mounts == 0, "doppelt eingebunden");
    if (!s_disk || s_reads_left <= 0)
        return SD_NONE;
    if (!s_formatted || f_mount(fs, "", 1) != FR_OK)
        return SD_UNREADABLE;
    s_mounts = 1;
    return SD_READABLE;
}

void sdcard_close(void)
{
    CHECK(s_mounts == 1, "nicht eingebunden");
    f_mount(NULL, "", 0);
    s_mounts = 0;
}

// ===================================================================
// Preparing a card
// ===================================================================

static FATFS s_fs;

static void idle(void);

static void begin_card(void)
{
    static uint8_t work[4096];
    const MKFS_PARM format = { .fmt = FM_FAT32 | FM_SFD, .n_fat = 1, .au_size = SECTOR };
    // The player must not have the previous card in use any more
    player_browse(false);
    idle();
    CHECK(s_mounts == 0);
    if (!s_disk)
        s_disk = malloc((size_t)CARD_SECTORS * SECTOR);
    memset(s_disk, 0, (size_t)CARD_SECTORS * SECTOR);
    s_writable = true;
    s_card_mark++;
    s_known_titles = 0;
    s_reads_left = NEVER;
    s_bad_first = s_bad_last = 0;
    s_formatted = true;
    CHECK(f_mkfs("", &format, work, sizeof work) == FR_OK);
    CHECK(f_mount(&s_fs, "", 1) == FR_OK);
}

static void end_card(void)
{
    f_mount(NULL, "", 0);
    s_writable = false;
    s_reads = 0;
}

static void folder(const char *path)
{
    const FRESULT r = f_mkdir(path);
    CHECK(r == FR_OK, "%s: %d", path, r);
}

static void put(const char *path, const void *data, size_t n)
{
    FIL f;
    UINT written = 0;
    const FRESULT r = f_open(&f, path, FA_WRITE | FA_CREATE_NEW);
    CHECK(r == FR_OK, "%s: %d", path, r);
    if (r != FR_OK)
        return;
    f_write(&f, data, (UINT)n, &written);
    CHECK(written == n, "%s: Karte voll", path);
    f_close(&f);
}

// Writes MP3 frames whose content tells the title and the position in it.
static size_t make_sound(uint8_t *dst, int title, int frames)
{
    for (int i = 0; i < frames; i++, dst += FRAME_SIZE)
    {
        memset(dst, 0x11, FRAME_SIZE);
        dst[0] = 0xFF;
        dst[1] = 0xFB;
        dst[2] = 0x90;
        dst[3] = 0x00;
        dst[4] = 'T';
        dst[5] = (uint8_t)(title >> 8);
        dst[6] = (uint8_t)title;
        dst[7] = (uint8_t)(i >> 8);
        dst[8] = (uint8_t)i;
    }
    return (size_t)frames * FRAME_SIZE;
}

static void put_title(const char *path, int title, int frames)
{
    uint8_t *sound = malloc((size_t)frames * FRAME_SIZE + 1);
    put(path, sound, make_sound(sound, title, frames));
    free(sound);
}

// ===================================================================
// Texts
// ===================================================================

static int order(const char *a, const char *b)
{
    const int x = utf8_compare(a, strlen(a), b, strlen(b)), y = utf8_compare(b, strlen(b), a, strlen(a));
    CHECK((x < 0) == (y > 0) && (x == 0) == (y == 0), "'%s' und '%s' widersprechen sich", a, b);
    return x;
}

static void test_order(void)
{
    // Every name comes before the next one
    static const char *const sorted[] = {
        "", " Anfang", "(Zugabe)", "- Pause", "0", "1", "1 Beginn", "01b", "2", "2 Mitte", "9", "10", "010 a", "11", "99", "100",
        "99999999999999999999998", "99999999999999999999999", "a", "A 2", "a 10", "Abend", "Äpfel", "Apfelbaum", "Bär", "Bar 2", "bärtig",
        "Café", "Cafe 2", "Čaj", "Dvorana", "Émile", "Emilia", "Łódka", "Lodz", "Ñandu", "Nanu", "Œuvre", "Of", "Öl", "olga", "Straße", "Strasse 1", "Straßen", "Übung", "Ufer", "Wald", "Zebra", "žebrák",
        "Αλφα", "βήτα", "Ωμέγα", "Анна", "борис", "Ёлка", "東京", "音楽", "😀"
    };
    const int n = sizeof sorted / sizeof *sorted;
    for (int i = 0; i < n; i++)
    {
        CHECK(order(sorted[i], sorted[i]) == 0);
        for (int k = i + 1; k < n; k++)
            CHECK(order(sorted[i], sorted[k]) < 0, "'%s' nicht vor '%s'", sorted[i], sorted[k]);
    }
    CHECK(order("A\xCC\x88pfel", "Apfelbaum") < 0); // the accent is a character of its own
    CHECK(order("Teil 2", "teil 2") != 0);
    CHECK(order("\xE4\xFF", "\xC3") != 0); // no valid UTF-8
}

static void test_copy(void)
{
    static const struct
    {
        const char *in, *out;
        size_t size;
    } cases[] = {
        { "abc", "abc", 4 },
        { "abc", "ab", 3 },
        { "abc", "", 1 },
        { "Grün", "Grün", 6 },
        { "Grün", "Gr", 4 }, // the "ü" would need the last byte
        { "Gr\xFCn", "Grün", 8 },
        { "\xE4\xF6\xFC", "äöü", 7 },
        { "\xC0\x80", "À\xC2\x80", 8 }, // not a permitted way to write 0
        { "\xED\xA0\x80", "í\xC2\xA0\xC2\x80", 8 },
        { "音楽", "音", 6 },
        { "😀", "😀", 5 },
        { "😀", "", 4 },
        { "Привет", "Прив", 10 },
        { "При\xD0", "При", 12 }, // cut off by the sender
        { "音\xE6\xA5", "音", 12 },
        { "Gr\xFC\xDF Caf\xE9", "Grüß Café", 13 }, // the last byte could begin a longer character
        { "Caf\xE9", "Café", 8 },
    };

    char s[16];
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
        utf8_copy(s, cases[i].size, cases[i].in);
        CHECK(strcmp(s, cases[i].out) == 0, "Fall %zu: '%s'", i, s);
    }
}

// ===================================================================
// Information in the files
// ===================================================================

/**
 * @brief ID3v2 information under construction
 */
typedef struct
{
    uint8_t data[1024 * 1024];
    size_t n;
} tag_t;

static tag_t s_tag;

static void put_bytes(tag_t *t, const void *data, size_t n)
{
    memcpy(t->data + t->n, data, n);
    t->n += n;
}

static void put_size(uint8_t *p, size_t v, int bits)
{
    for (int i = 3; i >= 0; i--, v >>= bits)
        p[i] = (uint8_t)(v & (0xFF >> (8 - bits)));
}

static void tag_begin(tag_t *t, int version, int flags)
{
    const uint8_t h[10] = { 'I', 'D', '3', (uint8_t)version, 0, (uint8_t)flags };
    t->n = 0;
    put_bytes(t, h, sizeof h);
}

static void tag_frame(tag_t *t, const char *id, int flags, const void *data, size_t n)
{
    uint8_t h[10] = { 0 };
    const int version = t->data[3];
    if (version == 2)
    {
        put_size(h + 2, n, 8); // three bytes, the first of the four is overwritten by the name
        memcpy(h, id, 3);
        put_bytes(t, h, 6);
    }
    else
    {
        memcpy(h, id, 4);
        put_size(h + 4, n, version == 4 ? 7 : 8);
        h[9] = (uint8_t)flags;
        put_bytes(t, h, 10);
    }
    put_bytes(t, data, n);
}

// Adds a text. encoding: 0 Latin-1, 1 UTF-16 with a mark, 2 UTF-16 without, 3 UTF-8. The text is given in UTF-8.
static void tag_text(tag_t *t, const char *id, int encoding, const char *text)
{
    uint8_t b[2048];
    size_t n = 0;
    b[n++] = (uint8_t)encoding;
    if (encoding == 1)
    {
        b[n++] = 0xFF;
        b[n++] = 0xFE;
    }
    while (*text)
    {
        if (encoding == 3)
        {
            b[n++] = (uint8_t)*text++;
            continue;
        }
        const uint32_t c = utf8_next(&text);
        uint16_t units[2] = { (uint16_t)c };
        int count = 1;
        if (encoding == 0)
        {
            b[n++] = (uint8_t)c;
            continue;
        }
        if (c > 0xFFFF)
        {
            units[0] = (uint16_t)(0xD800 + ((c - 0x10000) >> 10));
            units[1] = (uint16_t)(0xDC00 + ((c - 0x10000) & 0x3FF));
            count = 2;
        }
        for (int i = 0; i < count; i++)
        {
            b[n++] = (uint8_t)(encoding == 1 ? units[i] : units[i] >> 8);
            b[n++] = (uint8_t)(encoding == 1 ? units[i] >> 8 : units[i]);
        }
    }
    tag_frame(t, id, 0, b, n);
}

static void tag_end(tag_t *t, size_t padding)
{
    memset(t->data + t->n, 0, padding);
    t->n += padding;
    put_size(t->data + 6, t->n - 10, 7);
}

// Inserts a zero byte behind every 0xFF, as programs do that avoid false frames.
static void unsynchronise(tag_t *t, size_t from)
{
    static uint8_t copy[sizeof t->data];
    size_t n = 0;
    for (size_t i = from; i < t->n; i++)
    {
        copy[n++] = t->data[i];
        if (t->data[i] == 0xFF)
            copy[n++] = 0;
    }
    memcpy(t->data + from, copy, n);
    t->n = from + n;
}

static tags_t s_got;
static bool s_found;
static FSIZE_t s_sound;

// Writes a file from the information, three frames and what follows, and reads it. Returns the sectors that this took.
static int read_back(const tag_t *t, size_t tag_size, const void *rest, size_t n_rest, const char *name)
{
    static uint8_t file[sizeof t->data + 8192];
    static FATFS fs;
    static _Alignas(4) uint8_t buf[TAGS_BUFFER_SIZE];
    FIL f;
    FSIZE_t end;
    memcpy(file, t->data, tag_size);
    size_t n = tag_size + make_sound(file + tag_size, 1, 3);
    if (n_rest)
        memcpy(file + n, rest, n_rest);
    n += n_rest;
    s_writable = true;
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    f_unlink("/probe.mp3");
    put("/probe.mp3", file, n);
    s_writable = false;
    CHECK(f_open(&f, "/probe.mp3", FA_READ) == FR_OK);
    s_reads = 0;
    s_sound = 0;
    CHECK(tags_read(&f, &s_got, &end) == FR_OK);
    tags_complete(&s_got, name);
    CHECK(tags_find_sound(&f, end, buf, &s_sound, &s_found) == FR_OK);
    if (!s_found && end > 0)
        CHECK(tags_find_sound(&f, 0, buf, &s_sound, &s_found) == FR_OK);
    f_close(&f);
    f_mount(NULL, "", 0);
    return s_reads;
}

static void expect(int line, const char *performer, const char *title, const char *album)
{
    CHECK(strcmp(s_got.performer, performer) == 0 && strcmp(s_got.title, title) == 0 && strcmp(s_got.album, album) == 0,
          "Zeile %d: '%s' '%s' '%s'", line, s_got.performer, s_got.title, s_got.album);
}

#define EXPECT(performer, title, album) expect(__LINE__, performer, title, album)

static void test_tags(void)
{
    tag_t *t = &s_tag;
    begin_card();
    end_card();
    // All versions and encodings
    static const char *const ids[][3] = { { "TP1", "TT2", "TAL" }, { "TPE1", "TIT2", "TALB" }, { "TPE1", "TIT2", "TALB" } };
    for (int version = 2; version <= 4; version++)
    {
        const char *const *id = ids[version - 2];
        for (int encoding = 0; encoding <= 3; encoding++)
        {
            for (int padding = 0; padding < 3; padding++)
            {
                tag_begin(t, version, 0);
                tag_text(t, version == 2 ? "TEN" : "TENC", 0, "Beispielprogramm");
                tag_text(t, id[2], encoding, "Fröhliche Lieder");
                tag_text(t, id[0], encoding, "Die Müßiggänger");
                tag_text(t, id[1], encoding, "Über den Dächern");
                tag_end(t, (size_t)padding * 700);
                read_back(t, t->n, NULL, 0, "x.mp3");
                EXPECT("Die Müßiggänger", "Über den Dächern", "Fröhliche Lieder");
                CHECK(s_found && s_sound == t->n, "Ton bei %u statt %zu", (unsigned)s_sound, t->n);
            }
        }
    }
    // Other scripts, characters outside the first plane, control characters, several texts, no terminator
    for (int encoding = 1; encoding <= 3; encoding++)
    {
        tag_begin(t, 4, 0);
        tag_text(t, "TIT2", encoding, "Пример 音楽 😀");
        tag_text(t, "TPE1", encoding, "  Zeile\r\nzwei ");
        tag_text(t, "TALB", encoding, "");
        tag_end(t, 0);
        read_back(t, t->n, NULL, 0, "x.mp3");
        EXPECT("Zeile  zwei", "Пример 音楽 😀", "");
    }
    tag_begin(t, 4, 0);
    tag_frame(t, "TPE1", 0, "\x03"
                            "Erste\0Zweite",
              13);
    tag_frame(t, "TIT2", 0, "\x00", 1);
    tag_frame(t, "TALB", 0, "", 0);
    tag_frame(t, "TALB", 0, "Ohne Kennung", 12);
    tag_end(t, 10);
    read_back(t, t->n, NULL, 0, "Nur der Name.mp3");
    EXPECT("Erste", "Nur der Name", "Ohne Kennung");
    // UTF-16 with the other mark, and without a mark although there should be one
    tag_begin(t, 3, 0);
    tag_frame(t, "TIT2", 0, "\x01\xFE\xFF\0A\0b", 7);
    tag_frame(t, "TPE1", 0, "\x01"
                            "C\0d\0",
              5);
    tag_frame(t, "TALB", 0, "\x01\0E\0f", 5);
    tag_end(t, 0);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("Cd", "Ab", "Ef");
    // Half a character of two, odd length
    tag_begin(t, 3, 0);
    tag_frame(t, "TIT2", 0, "\x01\xFF\xFE\x3D\xD8"
                            "A\0\0\xDC"
                            "B",
              10);
    tag_end(t, 0);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("", "A", "");
}

static void test_long_tags(void)
{
    tag_t *t = &s_tag;
    static uint8_t picture[700 * 1024];
    char text[600], expected[600];
    begin_card();
    end_card();
    for (size_t i = 0; i < sizeof picture; i++)
        picture[i] = (uint8_t)(i * 7 + (i >> 8));
    // A picture of 700 KB in front of the texts costs next to nothing
    for (int version = 2; version <= 4; version++)
    {
        tag_begin(t, version, 0);
        tag_frame(t, version == 2 ? "PIC" : "APIC", 0, picture, sizeof picture);
        tag_text(t, version == 2 ? "TT2" : "TIT2", 1, "Hinter dem Bild");
        tag_text(t, version == 2 ? "TP1" : "TPE1", 1, "Beispiel");
        tag_end(t, 100);
        const int reads = read_back(t, t->n, NULL, 0, "x.mp3");
        EXPECT("Beispiel", "Hinter dem Bild", "");
        CHECK(s_found && s_sound == t->n);
        CHECK(reads < 60, "%d Sektoren gelesen", reads);
        printf("  Bild mit 700 KB, Version 2.%d: %d Sektoren gelesen\n", version, reads);
    }
    // Texts that are too long are cut at a character. In UTF-8, the Cyrillic one does not fit into the buffer for reading
    static const char *const letters[][2] = { { "a", "ü" }, { "Ж", "я" } };
    for (int i = 0; i < 4; i++)
    {
        const int encoding = i % 2 ? 3 : 1;
        *text = 0;
        for (int k = 0; k < 150; k++)
            strcat(text, letters[i / 2][k % 2]);
        tag_begin(t, 4, 0);
        tag_text(t, "TIT2", encoding, text);
        tag_text(t, "TPE1", encoding, text);
        tag_text(t, "TALB", encoding, text);
        tag_end(t, 0);
        read_back(t, t->n, NULL, 0, "x.mp3");
        CHECK(strlen(s_got.title) >= TAGS_TITLE_SIZE - 2 && strncmp(s_got.title, text, strlen(s_got.title)) == 0, "%zu", strlen(s_got.title));
        CHECK(strlen(s_got.performer) >= TAGS_PERFORMER_SIZE - 2 && strncmp(s_got.performer, text, strlen(s_got.performer)) == 0);
        CHECK(strlen(s_got.album) >= TAGS_ALBUM_SIZE - 2 && strncmp(s_got.album, text, strlen(s_got.album)) == 0);
        utf8_copy(expected, sizeof expected, s_got.title);
        CHECK(strcmp(expected, s_got.title) == 0, "in einem Zeichen abgeschnitten");
    }
}

static void test_special_tags(void)
{
    tag_t *t = &s_tag;
    begin_card();
    end_card();
    // Zero bytes behind 0xFF: whole information in 2.3, single frame in 2.4
    tag_begin(t, 3, 0x80);
    tag_frame(t, "PRIV", 0, "\xFF\xFF\xE0\xFF\0\xFF", 6);
    tag_text(t, "TIT2", 1, "Mit \xC3\xBF Zeichen");
    tag_text(t, "TPE1", 1, "Beispiel");
    unsynchronise(t, 10);
    tag_end(t, 20);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("Beispiel", "Mit ÿ Zeichen", "");
    CHECK(s_found && s_sound == t->n);
    tag_begin(t, 4, 0);
    tag_frame(t, "TIT2", 0x02, "\x01\xFF\0\xFE"
                               "A\0\xFF\0\0",
              9);
    tag_text(t, "TPE1", 3, "Beispiel");
    tag_end(t, 0);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("Beispiel", "Aÿ", "");
    // Extended header in both versions
    tag_begin(t, 3, 0x40);
    put_bytes(t, "\0\0\0\x06\0\0\0\0\0\0", 10);
    tag_text(t, "TIT2", 0, "Kopf");
    tag_end(t, 0);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("", "Kopf", "");
    tag_begin(t, 4, 0x40);
    put_bytes(t, "\0\0\0\x06\x01\0", 6);
    tag_text(t, "TIT2", 0, "Kopf");
    tag_end(t, 0);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("", "Kopf", "");
    // Compressed and encrypted frames are left out, length and group are skipped
    tag_begin(t, 4, 0);
    tag_frame(t, "TIT2", 0x08, "\x03"
                               "falsch",
              7);
    tag_frame(t, "TIT2", 0x04, "\x03"
                               "falsch",
              7);
    tag_frame(t, "TIT2", 0x41, "G\0\0\0\x08\x03"
                               "richtig",
              13);
    tag_end(t, 0);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("", "richtig", "");
    tag_begin(t, 3, 0);
    tag_frame(t, "TIT2", 0x80, "\0\0\0\x07\0falsch", 11);
    tag_frame(t, "TIT2", 0x20, "G\0richtig", 9);
    tag_end(t, 0);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("", "richtig", "");
    // Sizes of version 2.3 in version 2.4
    static char lyrics[300];
    memset(lyrics, 'x', sizeof lyrics);
    tag_begin(t, 4, 0);
    tag_frame(t, "USLT", 0, lyrics, sizeof lyrics);
    put_size(t->data + 14, sizeof lyrics, 8);
    tag_text(t, "TIT2", 0, "Hinter dem Liedtext");
    tag_end(t, 50);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("", "Hinter dem Liedtext", "");
    // Footer, and a second piece of information behind the first one
    tag_begin(t, 4, 0x10);
    tag_text(t, "TIT2", 0, "Erstes");
    tag_end(t, 0);
    put_bytes(t, "3DI\x04\0\x10\0\0\0\0", 10);
    const size_t first = t->n;
    static tag_t second;
    tag_begin(&second, 3, 0);
    tag_text(&second, "TIT2", 0, "Zweites");
    tag_text(&second, "TPE1", 0, "Beispiel");
    tag_end(&second, 0);
    put_bytes(t, second.data, second.n);
    read_back(t, t->n, NULL, 0, "x.mp3");
    EXPECT("Beispiel", "Erstes", "");
    CHECK(s_found && s_sound == first + second.n);
}

static void test_old_tags(void)
{
    char old[128];
    begin_card();
    end_card();
    memset(old, 0, sizeof old);
    memcpy(old, "TAG", 3);
    memcpy(old + 3, "Sch\xF6ner Titel mit 30 Zeichen!", 30);
    memcpy(old + 33, "Beispiel   ", 11);
    memcpy(old + 63, "Album", 5);
    s_tag.n = 0;
    read_back(&s_tag, 0, old, sizeof old, "x.mp3");
    EXPECT("Beispiel", "Schöner Titel mit 30 Zeichen!", "Album");
    CHECK(s_found && s_sound == 0);
    // Only fills what is missing at the beginning
    tag_begin(&s_tag, 3, 0);
    tag_text(&s_tag, "TIT2", 1, "Voller Titel");
    tag_end(&s_tag, 0);
    read_back(&s_tag, s_tag.n, old, sizeof old, "x.mp3");
    EXPECT("Beispiel", "Voller Titel", "Album");
    // UTF-8 whose last character has no room for its second byte
    memcpy(old + 3, "Вечерняя песенка", 30);
    read_back(&s_tag, 0, old, sizeof old, "x.mp3");
    EXPECT("Beispiel", "Вечерняя песенк", "Album");
}

static void test_names(void)
{
    static const struct
    {
        const char *name, *performer, *title;
    } cases[] = {
        { "Titel.mp3", "", "Titel" },
        { "03 Titel.mp3", "", "Titel" },
        { "03 - Titel.MP3", "", "Titel" },
        { "3. Titel.mp3", "", "Titel" },
        { "03_Titel_mit_Strichen.mp3", "", "Titel mit Strichen" },
        { "Gruppe - Titel.mp3", "Gruppe", "Titel" },
        { "03 - Gruppe - Titel.mp3", "Gruppe", "Titel" },
        { "Gruppe - 03 - Titel.mp3", "Gruppe", "Titel" },
        { "Gruppe - Titel - Zugabe.mp3", "Gruppe", "Titel - Zugabe" },
        { "3-2-1.mp3", "", "3-2-1" },
        { "1000 Lichter.mp3", "", "1000 Lichter" },
        { "2nd Try.mp3", "", "2nd Try" },
        { "07.mp3", "", "07" },
        { "Vers. 1.5.mp3", "", "Vers. 1.5" },
        { "10.000 Schritte.mp3", "", "10.000 Schritte" },
        { "Übung 音.mp3", "", "Übung 音" },
        { "03 - Ансамбль Пример - Вечерняя песня.mp3", "Ансамбль Пример", "Вечерняя песня" },
        { " - .mp3", "", "-" },
        { "Gruppe - .mp3", "", "Gruppe -" },
    };

    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
        tags_t t = { 0 };
        tags_complete(&t, cases[i].name);
        CHECK(strcmp(t.performer, cases[i].performer) == 0 && strcmp(t.title, cases[i].title) == 0, "'%s': '%s' '%s'", cases[i].name, t.performer, t.title);
    }
    tags_t t = { .performer = "Aus der Datei" };
    tags_complete(&t, "Gruppe - Titel.mp3");
    CHECK(strcmp(t.performer, "Aus der Datei") == 0 && strcmp(t.title, "Titel") == 0);
}

// Damages the information at random places. Nothing may crash or take long, and the sound must be found if it is still there.
static void test_damaged_tags(void)
{
    static tag_t good, bad;
    char old[128] = "TAGAlt";
    int most = 0, sounds = 0, runs = 0;
    begin_card();
    end_card();
    for (int round = 0; round < 6000; round++)
    {
        const int version = 2 + round % 3;
        tag_begin(&good, version, round % 7 == 0 ? 0x80 : 0);
        tag_text(&good, version == 2 ? "TT2" : "TIT2", round % 4, "Titel mit Ümläuten");
        tag_frame(&good, version == 2 ? "PIC" : "APIC", 0, s_tag.data, 3000);
        tag_text(&good, version == 2 ? "TP1" : "TPE1", round / 4 % 4, "Beispiel");
        tag_text(&good, version == 2 ? "TAL" : "TALB", round / 16 % 4, "Album");
        if (round % 7 == 0)
            unsynchronise(&good, 10);
        tag_end(&good, 200);
        bad = good;
        size_t n = bad.n;
        for (int i = 0; i <= round % 5; i++)
        {
            const size_t at = (size_t)rand() % (rand() % 2 ? 40 : n);
            bad.data[at] = (uint8_t)(rand() % 3 ? rand() : rand() % 2 ? 0xFF
                                                                      : 0);
        }
        if (round % 6 == 5)
            n = (size_t)rand() % n; // cut off
        const int reads = read_back(&bad, n, old, round % 2 ? sizeof old : 0, "Name.mp3");
        CHECK(s_got.title[0], "Titel fehlt");
        CHECK(memchr(s_got.title, 0, sizeof s_got.title) && memchr(s_got.performer, 0, sizeof s_got.performer) && memchr(s_got.album, 0, sizeof s_got.album));
        most = reads > most ? reads : most;
        sounds += s_found;
        runs++;
    }
    CHECK(sounds == runs, "Ton in %d von %d Dateien gefunden", sounds, runs);
    CHECK(most < 300, "%d Sektoren", most);
    printf("  %d beschädigte Dateien, höchstens %d Sektoren gelesen\n", runs, most);
}

static void test_no_sound(void)
{
    static FATFS fs;
    static _Alignas(4) uint8_t buf[TAGS_BUFFER_SIZE];
    static uint8_t noise[3 * 1024 * 1024];

    static const struct
    {
        const char *name;
        size_t size;
        int kind; // 0 zeros, 1 text, 2 0xFF, 3 layer II, 4 free format, 5 single frame at the end
    } files[] = {
        { "/leer.mp3", 0, 0 }, { "/nullen.mp3", 3000, 0 }, { "/text.mp3", 100000, 1 }, { "/ff.mp3", sizeof noise, 2 }, { "/layer2.mp3", 50000, 3 }, { "/frei.mp3", 50000, 4 }, { "/einer.mp3", FRAME_SIZE, 5 }, { "/kurz.mp3", 3, 2 }
    };

    begin_card();
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
    {
        for (size_t k = 0; k < files[i].size; k++)
        {
            noise[k] = (uint8_t)(files[i].kind == 1 ? 'a' + k % 26 : files[i].kind == 2 ? 0xFF
                                                                                        : 0);
        }
        if (files[i].kind >= 3)
        {
            const uint8_t h[3][4] = { { 0xFF, 0xFD, 0x90, 0 }, { 0xFF, 0xFB, 0x00, 0 }, { 0xFF, 0xFB, 0x90, 0 } };
            for (size_t k = 0; k + 4 <= files[i].size; k += FRAME_SIZE)
                memcpy(noise + k, h[files[i].kind - 3], 4);
        }
        put(files[i].name, noise, files[i].size);
    }
    end_card();
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
    {
        FIL f;
        tags_t t;
        FSIZE_t end, sound;
        bool found = true;
        CHECK(f_open(&f, files[i].name, FA_READ) == FR_OK);
        s_reads = 0;
        CHECK(tags_read(&f, &t, &end) == FR_OK && end == 0);
        CHECK(tags_find_sound(&f, end, buf, &sound, &found) == FR_OK);
        CHECK(!found, "%s", files[i].name);
        CHECK(s_reads < 2200, "%s: %d Sektoren", files[i].name, s_reads);
        f_close(&f);
    }
    f_mount(NULL, "", 0);
}

// ===================================================================
// Folders
// ===================================================================

/**
 * @brief First frame of a file and what follows from it
 */
typedef struct
{
    uint8_t h[4];     ///< header
    const char *name; ///< name of the overview, NULL for none
    int at;           ///< its position in the frame
    uint32_t flags;   ///< its flags
    uint32_t frames;  ///< number of frames it gives
    int size;         ///< bytes of the file
    uint32_t ms;      ///< expected length
} length_t;

// Writes a file and returns the length the player determines for it.
static uint32_t length_of(const length_t *l, int in_front)
{
    static uint8_t file[400000];
    static FATFS fs;
    static _Alignas(4) uint8_t buf[TAGS_BUFFER_SIZE];
    uint32_t ms = 12345;
    FIL f;
    memset(file, 0x11, sizeof file);
    uint8_t *p = file + in_front;
    memcpy(p, l->h, sizeof l->h);
    if (l->name)
    {
        memcpy(p + l->at, l->name, 4);
        if (strcmp(l->name, "VBRI") == 0)
        {
            put_size(p + l->at + 14, l->frames, 8);
        }
        else
        {
            put_size(p + l->at + 4, l->flags, 8);
            put_size(p + l->at + 8, l->frames, 8);
        }
    }
    s_writable = true;
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    f_unlink("/probe.mp3");
    put("/probe.mp3", file, (size_t)(in_front + l->size));
    s_writable = false;
    CHECK(f_open(&f, "/probe.mp3", FA_READ) == FR_OK);
    CHECK(tags_length(&f, (FSIZE_t)in_front, buf, &ms) == FR_OK);
    f_close(&f);
    f_mount(NULL, "", 0);
    return ms;
}

static void test_length(void)
{
    static const length_t cases[] = {
        // Without an overview: size and data rate. MPEG 1 with 128, 320 and 32 kbit/s, MPEG 2 with 64 and MPEG 2.5 with 8 kbit/s
        { { 0xFF, 0xFB, 0x90, 0x00 }, NULL, 0, 0, 0, 160000, 10000 },
        { { 0xFF, 0xFB, 0xE0, 0x00 }, NULL, 0, 0, 0, 160000, 4000 },
        { { 0xFF, 0xFB, 0x10, 0x00 }, NULL, 0, 0, 0, 160000, 40000 },
        { { 0xFF, 0xF3, 0x80, 0x00 }, NULL, 0, 0, 0, 160000, 20000 },
        { { 0xFF, 0xE3, 0x10, 0x00 }, NULL, 0, 0, 0, 160000, 160000 },
        // With one, stereo and mono, at 44.1, 48, 22.05 and 8 kHz
        { { 0xFF, 0xFB, 0x90, 0x00 }, "Xing", 36, 15, 7350, 200000, 192000 },
        { { 0xFF, 0xFB, 0x94, 0xC0 }, "Xing", 21, 1, 5000, 200000, 120000 },
        { { 0xFF, 0xFB, 0x90, 0x40 }, "Info", 36, 3, 7350, 200000, 192000 },
        { { 0xFF, 0xF3, 0x80, 0x00 }, "Xing", 21, 1, 7350, 200000, 192000 },
        { { 0xFF, 0xE3, 0x88, 0xC0 }, "Xing", 13, 1, 1000, 200000, 72000 },
        { { 0xFF, 0xFB, 0x90, 0x00 }, "VBRI", 36, 0, 7350, 200000, 192000 },
        { { 0xFF, 0xF3, 0x80, 0x00 }, "VBRI", 36, 0, 7350, 200000, 192000 },
        // With a checksum in front of it, which some encoders count and others do not
        { { 0xFF, 0xFA, 0x90, 0x00 }, "Xing", 38, 1, 7350, 200000, 192000 },
        { { 0xFF, 0xFA, 0x90, 0x00 }, "Xing", 36, 1, 7350, 200000, 192000 },
        // The number is missing, zero or impossible: with a constant data rate the size helps, otherwise nothing is known
        { { 0xFF, 0xFB, 0x90, 0x00 }, "Info", 36, 14, 7350, 160000, 10000 },
        { { 0xFF, 0xFB, 0x90, 0x00 }, "Xing", 36, 14, 7350, 160000, 0 },
        { { 0xFF, 0xFB, 0x90, 0x00 }, "Xing", 36, 1, 0, 160000, 0 },
        { { 0xFF, 0xFB, 0x90, 0x00 }, "Xing", 36, 1, 0xFFFFFFFF, 160000, 0 },
        { { 0xFF, 0xFB, 0x90, 0x00 }, "Info", 36, 1, 0x7FFFFFFF, 160000, 10000 },
        { { 0xFF, 0xFB, 0x90, 0x00 }, "VBRI", 36, 0, 100000, 160000, 0 },
        // No frame at all, and a file that ends in its first frame
        { { 'a', 'b', 'c', 'd' }, NULL, 0, 0, 0, 160000, 0 },
        { { 0xFF, 0xFB, 0x90, 0x00 }, NULL, 0, 0, 0, 40, 2 },
        { { 0xFF, 0xFB, 0x90, 0x00 }, NULL, 0, 0, 0, 3, 0 },
    };
    begin_card();
    end_card();
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
        for (int in_front = 0; in_front < 1200; in_front += 397)
        {
            const uint32_t ms = length_of(&cases[i], in_front);
            CHECK(ms == cases[i].ms, "Fall %zu: %u ms statt %u", i, (unsigned)ms, (unsigned)cases[i].ms);
        }
    }
}

#define NODES_MAX 3000

/**
 * @brief A folder or a file of the card as it has been created
 */
typedef struct
{
    int parent; ///< folder, 0 for the root
    entry_t e;  ///< without the short name
    int title;  ///< number of the title, 0 if it contains no sound
    int frames; ///< length of the title
    bool other; ///< neither a folder nor a title, must not appear anywhere
} node_t;

static node_t s_nodes[NODES_MAX]; ///< the first one is the root
static int s_node_count;
static int s_titles;

static void node_path(int node, char *path)
{
    char s[2048];
    *path = 0;
    for (; node > 0; node = s_nodes[node].parent)
    {
        snprintf(s, sizeof s, "/%s%s", s_nodes[node].e.name, path);
        strcpy(path, s);
    }
}

static void begin_tree(void)
{
    begin_card();
    memset(s_nodes, 0, sizeof s_nodes);
    s_nodes[0].e.folder = true;
    s_node_count = 1;
    s_titles = 0;
}

static int add(int parent, const char *name, bool is_folder)
{
    char path[2048];
    node_t *n = &s_nodes[s_node_count];
    n->parent = parent;
    n->e.folder = is_folder;
    snprintf(n->e.name, sizeof n->e.name, "%s", name);
    node_path(s_node_count, path);
    if (is_folder)
        folder(path);
    return s_node_count++;
}

static int add_folder(int parent, const char *name)
{
    return add(parent, name, true);
}

static int add_title(int parent, const char *name, int frames)
{
    char path[2048];
    const int n = add(parent, name, false);
    node_path(n, path);
    s_nodes[n].frames = frames;
    if (frames > 0)
        s_nodes[n].title = ++s_titles;
    if (frames > 0)
        put_title(path, s_titles, frames);
    else
        put(path, "kein Ton", 8);
    return n;
}

static void add_other(int parent, const char *name, bool is_folder, int attributes)
{
    char path[2048];
    const int n = add(parent, name, is_folder);
    node_path(n, path);
    s_nodes[n].other = true;
    if (!is_folder)
        put_title(path, 9999, 5);
    if (attributes)
        CHECK(f_chmod(path, (BYTE)attributes, AM_HID | AM_SYS) == FR_OK);
}

static int compare_nodes(const void *a, const void *b)
{
    return folder_compare(&s_nodes[*(const int *)a].e, &s_nodes[*(const int *)b].e);
}

// Lists the entries of a folder in the order that is expected.
static int children(int parent, int *list)
{
    int n = 0;
    for (int i = 1; i < s_node_count; i++)
    {
        if (s_nodes[i].parent == parent && !s_nodes[i].other)
        {
            list[n++] = i;
        }
    }
    qsort(list, (size_t)n, sizeof *list, compare_nodes);
    return n;
}

// Lists all titles in the order in which they are played.
static int play_order(int parent, int *list, int n)
{
    int *own = malloc(NODES_MAX * sizeof *own);
    const int count = children(parent, own);
    for (int pass = 0; pass < 2; pass++)
    {
        for (int i = 0; i < count; i++)
        {
            if (pass == 0 && !s_nodes[own[i]].e.folder)
                list[n++] = own[i];
            if (pass == 1 && s_nodes[own[i]].e.folder)
                n = play_order(own[i], list, n);
        }
    }
    free(own);
    return n;
}

// Fills a card with everything that can be difficult. big: titles in one folder.
static void make_card(int big)
{
    char name[300];
    begin_tree();
    static const char *const names[] = { "Übungen", "Zebra", "apfel", "Äpfel und Birnen", "Песни", "音楽", "Straße", "Ordner 10", "Ordner 9", "Ordner 09b", "ordner", "Ça va", "Emoji 😀", "a.b.c", "KURZ" };
    int folders[16];
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        folders[i] = add_folder(0, names[i]);
    // Mixed order of creation, numbers with and without zeros
    for (int i = 0; i < big; i++)
    {
        const int k = (int)((unsigned)i * 7919u % (unsigned)big);
        snprintf(name, sizeof name, k % 3 ? "%d - Stück Nummer %d.mp3" : "%03d Stück.mp3", k + 1, k);
        add_title(folders[0], name, 2 + k % 3);
    }
    for (int i = 0; i < 12; i++)
    {
        snprintf(name, sizeof name, "Kapitel %d.MP3", i + 1);
        add_title(folders[7], name, 3);
    }
    add_title(0, "Zuletzt.mp3", 4);
    add_title(0, "Ärger.mp3", 4);
    add_title(0, "Titel.mp3", 40);
    add_title(0, "Titel 2.mp3", 4);
    add_title(0, "K.MP3", 4);
    add_title(0, "Без слов.mp3", 4);
    // Names of up to 255 bytes that only differ at their end
    for (int i = 3; i > 0; i--)
    {
        memset(name, 'l', sizeof name);
        snprintf(name + 240, sizeof name - 240, " Teil %d.mp3", i);
        add_title(folders[1], name, 2);
        for (int k = 0; k < 120; k++)
            memcpy(name + 2 * k, "ü", 2);
        add_title(folders[1], name, 2);
    }
    // 255 characters in UTF-16, more than 255 bytes in UTF-8. FatFs delivers the short name
    // Folders without titles, nested deeply
    int deep = folders[2];
    for (int i = 0; i < 17; i++)
    {
        snprintf(name, sizeof name, "Ebene %d mit einem längeren Namen", i);
        deep = add_folder(deep, name);
        if (i % 6 == 5)
            add_title(deep, "Tief unten.mp3", 2);
        add_folder(deep, "leer");
    }
    add_folder(folders[3], "leer");
    add_folder(folders[3], "auch leer");
    add_title(folders[4], "Первая.mp3", 3);
    add_title(folders[4], "вторая.mp3", 3);
    add_title(folders[5], "曲.mp3", 3);
    // Neither folders nor titles
    add_other(0, "._Titel.mp3", false, 0);
    add_other(0, ".versteckt", true, 0);
    add_other(0, "Notiz.txt", false, 0);
    add_other(0, "mp3", false, 0);
    add_other(0, "Lied.mp3.bak", false, 0);
    add_other(0, "System", true, AM_HID | AM_SYS);
    add_other(folders[7], "versteckt.mp3", false, AM_HID);
    // Titles without sound
    add_title(folders[6], "Kaputt.mp3", 0);
    add_title(folders[8], "Kaputt 1.mp3", 0);
    add_title(folders[8], "Kaputt 2.mp3", 0);
    add_title(folders[8], "Heil.mp3", 3);
    end_card();
}

// Returns whether a tour of the card reaches a title.
static bool on_tour(int node)
{
    int levels = -1;
    for (int i = node; i > 0; i = s_nodes[i].parent)
        levels++;
    return node > 0 && !s_nodes[node].other && !s_nodes[node].e.folder && levels <= FOLDER_DEPTH;
}

// Every title must be found exactly once, in the same order however long the pieces of the tour are.
static void test_tour(void)
{
    static FATFS fs;
    static folder_tour_t t;
    static folder_scan_t scan;
    static entry_t found[NODES_MAX];
    static bool seen[NODES_MAX];
    int expected = 0, deeper = 0, most = 0;
    make_card(600);
    for (int i = 1; i < s_node_count; i++)
    {
        expected += on_tour(i);
        deeper += !on_tour(i) && !s_nodes[i].other && !s_nodes[i].e.folder;
    }
    CHECK(deeper == 1);
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    for (int step = 1; step <= 1000; step *= 10)
    {
        tour_event_t event = TOUR_PAUSE;
        CHECK(folder_tour_open(&t) == FR_OK);
        while (event != TOUR_END)
        {
            int entries = step;
            s_reads = 0;
            CHECK(folder_tour_read(&t, &entries, &event) == FR_OK && entries >= 0 && entries < step);
            most = step == 10 && s_reads > most ? s_reads : most;
            if (event != TOUR_TITLE)
                continue;
            entry_t e, same;
            folder_tour_entry(&t, &e);
            CHECK(folder_entry(&scan, t.path, &same) == FR_OK && folder_compare(&same, &e) == 0, "%s", t.path);
            if (step == 1)
                found[t.titles - 1] = e;
            CHECK(folder_compare(&found[t.titles - 1], &e) == 0, "%d", t.titles);
        }
        CHECK(t.titles == expected && !t.path[0], "%d statt %d", t.titles, expected);
    }
    for (int k = 0; k < expected; k++)
    {
        int i = 1;
        while (i < s_node_count && (seen[i] || !on_tour(i) || strcmp(s_nodes[i].e.name, found[k].name) != 0))
            i++;
        CHECK(i < s_node_count, "'%s' zu viel", found[k].name);
        seen[i] = true;
    }
    // An error ends the tour
    FRESULT r = folder_tour_open(&t);
    s_reads_left = 20;
    while (r == FR_OK)
    {
        int entries = 100;
        tour_event_t event;
        r = folder_tour_read(&t, &entries, &event);
        CHECK(event != TOUR_END);
    }
    s_reads_left = NEVER;
    f_mount(NULL, "", 0);
    printf("  %d Titel, einer liegt zu tief, höchstens %d Sektoren am Stück\n", expected, most);
}

static bool never(void *ctx)
{
    return false;
}

static void test_walk(void)
{
    static FATFS fs;
    static folder_walk_t w;
    static int list[NODES_MAX];
    char name[2048], path[FOLDER_PATH_SIZE] = "";
    bool ok = true;
    make_card(600);
    const int n = play_order(0, list, 0);
    CHECK(f_mount(&fs, "", 1) == FR_OK);
    int most = 0;
    for (int dir = 1; dir >= -1; dir -= 2)
    {
        int count = 0;
        // Forwards from the root, backwards from the last title found
        if (dir > 0)
            memset(&w, 0, sizeof w);
        for (;;)
        {
            s_reads = 0;
            CHECK(folder_step(&w, dir, never, NULL, &ok) == FR_OK);
            most = s_reads > most ? s_reads : most;
            if (!ok)
                break;
            const node_t *expected = &s_nodes[list[dir > 0 ? count : n - 2 - count]];
            CHECK(strcmp(w.found.name, expected->e.name) == 0, "%d: '%s' statt '%s'", count, w.found.name, expected->e.name);
            FILINFO info;
            strcpy(path, w.path);
            CHECK(folder_join(path, &w.found) && f_stat(path, &info) == FR_OK, "%s", path);
            count++;
            w.at = w.found;
        }
        CHECK(count == (dir > 0 ? n : n - 1), "%d von %d Titeln", count, n);
        if (dir > 0)
        {
            // The search has changed the starting point
            CHECK(folder_entry(&w.scan, path, &w.at) == FR_OK);
            strcpy(w.path, path);
            folder_parent(w.path);
        }
    }
    f_mount(NULL, "", 0);
    node_path(list[n - 1], name);
    printf("  %d Titel vorwärts und rückwärts, höchstens %d Sektoren für einen Schritt\n", n, most);
}

// ===================================================================
// Player
// ===================================================================

static size_t s_buffer = 8192; ///< size of the MP3 buffer
static uint8_t *s_log;         ///< everything that has been heard
static size_t s_log_size;
static size_t s_logged;
static size_t s_waiting; ///< bytes in the buffer, they are at the end of s_log
static uint32_t s_pcm;
static bool s_stop; ///< there is a new request
static int s_sends;
static void (*s_hook)(void);       ///< called with every transfer, takes the place of the controller task
static void (*s_drain_hook)(void); ///< the same while the rest of the buffer is played behind the last title
static int s_stop_asks = NEVER;    ///< the request comes after this many questions
static player_cb_t s_cb;
static bool s_real_time;      ///< the buffer runs empty while the card is read
static int64_t s_heard_until; ///< time up to which the buffer has been emptied
static bool s_filled;         ///< the buffer has been filled for the first time
static int s_gaps;            ///< how often it was empty before the title was over
static int s_least = NEVER;   ///< fewest bytes that were waiting while a title played

static bool cb_stop(void *ctx)
{
    if (s_stop_asks != NEVER && s_stop_asks-- <= 0)
        s_stop = true;
    return s_stop;
}

static void consume(size_t n);

// Empties the buffer as far as the time has passed.
static void pass_time(void)
{
    if (!s_real_time || s_time_us - s_heard_until < 1000)
        return;
    const int64_t until = s_time_us;
    const size_t n = (size_t)((until - s_heard_until) * FRAME_SIZE / 26122);
    s_filled |= s_waiting > s_buffer / 2;
    if (s_filled)
    {
        s_gaps += s_waiting > 0 && n > s_waiting;
        s_least = n > s_waiting ? 0 : s_waiting - n < (size_t)s_least ? (int)(s_waiting - n)
                                                                      : s_least;
    }
    consume(n);
    s_time_us = s_heard_until = until;
}

static void consume(size_t n)
{
    n = n < s_waiting ? n : s_waiting;
    s_waiting -= n;
    s_pcm += (uint32_t)(n * FRAME_PCM / FRAME_SIZE);
    s_time_us += (int64_t)n * 26122 / FRAME_SIZE;
}

static size_t cb_send(void *ctx, const uint8_t *data, size_t len)
{
    s_sends++;
    if (s_hook)
        s_hook();
    if (cb_stop(ctx))
        return 0;
    CHECK(len <= 512);
    pass_time();
    if (s_waiting + len > s_buffer)
    {
        consume(s_waiting + len - s_buffer);
        s_heard_until = s_time_us;
    }
    if (s_logged + len > s_log_size)
    {
        s_log_size = s_log_size * 2 + 65536;
        s_log = realloc(s_log, s_log_size);
    }
    memcpy(s_log + s_logged, data, len);
    s_logged += len;
    s_waiting += len;
    return len;
}

static size_t cb_waiting(void *ctx)
{
    pass_time();
    return s_waiting;
}

static void cb_drain(void *ctx)
{
    pass_time();
    if (s_drain_hook)
        s_drain_hook();
    if (!s_stop)
        consume(s_waiting);
}

static uint32_t cb_played(void *ctx)
{
    return s_pcm;
}

static void wake(void)
{
}

// Begins a request like the network task does: what is waiting in the buffer is never heard.
static bool play(void)
{
    s_logged -= s_waiting;
    s_waiting = 0;
    s_pcm = 0;
    s_stop = false;
    s_cb = (player_cb_t){ ++s_cb.id, cb_send, cb_stop, cb_waiting, cb_drain, cb_played, s_buffer / 2, NULL };
    return player_run(&s_cb);
}

static void idle(void)
{
    s_stop = false;
    s_cb = (player_cb_t){ ++s_cb.id, cb_send, cb_stop, cb_waiting, cb_drain, cb_played, s_buffer / 2, NULL };
    for (int i = 0; player_service(&s_cb); i++)
        CHECK(i < 10000, "endlos");
}

static player_status_t status(void)
{
    static player_status_t st;
    player_get_status(&st, s_cb.id);
    return st;
}

/**
 * @brief Section of a title that has been heard without interruption
 */
typedef struct
{
    int title, first, last;
} heard_t;

static heard_t s_heard[NODES_MAX];
static int s_heard_count;

static void evaluate_log(void)
{
    s_heard_count = 0;
    for (size_t i = 0; i + 10 <= s_logged - s_waiting; i++)
    {
        const uint8_t *p = s_log + i;
        if (p[0] != 0xFF || p[1] != 0xFB || p[4] != 'T' || p[9] != 0x11)
            continue;
        const int title = p[5] << 8 | p[6], frame = p[7] << 8 | p[8];
        heard_t *h = s_heard_count > 0 ? &s_heard[s_heard_count - 1] : NULL;
        if (h && h->title == title && h->last + 1 == frame)
            h->last = frame;
        else if (s_heard_count < NODES_MAX)
            s_heard[s_heard_count++] = (heard_t){ title, frame, frame };
    }
}

static void new_player(void)
{
    // A card without titles makes the player forget everything, like switching the radio on
    player_browse(false);
    s_hook = s_drain_hook = s_read_hook = NULL;
    s_logged = s_waiting = 0;
    s_stop_asks = NEVER;
    s_reads_left = NEVER;
    s_heap_left = NEVER;
    s_bad_first = s_bad_last = 0;
}

// Checks the list against the card.
static void check_list(int parent, int line)
{
    static int list[NODES_MAX];
    player_list_t l;
    player_row_t r;
    const int n = children(parent, list);
    player_get_list(&l);
    CHECK(l.state == LIST_READY, "Zeile %d: %d", line, l.state);
    CHECK(l.count == n, "Zeile %d: %d statt %d", line, l.count, n);
    CHECK(l.root == (parent == 0));
    CHECK(strncmp(l.folder, s_nodes[parent].e.name, strlen(l.folder)) == 0, "Zeile %d: '%s'", line, l.folder);
    CHECK(l.first >= 0 && (l.first == 0 || l.first + PLAYER_ROWS <= n), "Zeile %d: %d", line, l.first);
    for (int i = 0; i < PLAYER_ROWS; i++)
    {
        player_get_row(i, &r);
        if (l.first + i >= n)
        {
            CHECK(!r.name[0], "Zeile %d: %d", line, i);
            continue;
        }
        const entry_t *e = &s_nodes[list[l.first + i]].e;
        CHECK(r.name[0] && strstr(e->name, r.name) && r.folder == e->folder, "Zeile %d: Reihe %d '%s' statt '%s'", line, i, r.name, e->name);
        CHECK(!r.chosen || l.chosen == l.first + i, "Zeile %d", line);
    }
}

#define CHECK_LIST(parent) check_list(parent, __LINE__)

static bool s_whole; ///< touch() plays the folder it reaches instead of opening it

// Goes to a folder by touching rows, as at the device. Returns false if it is not in the present folder.
static bool touch_row(int parent, int node, bool whole)
{
    static int list[NODES_MAX];
    player_list_t l;
    const int n = children(parent, list);
    int at = 0;
    while (at < n && list[at] != node)
        at++;
    if (at == n)
        return false;
    for (int i = 0; i < 1000; i++)
    {
        player_get_list(&l);
        if (at >= l.first && at < l.first + PLAYER_ROWS)
            break;
        player_turn(at < l.first ? -1 : 1);
        idle();
        CHECK_LIST(parent);
    }
    if (whole)
    {
        CHECK(player_pick_folder(at - l.first) == s_nodes[node].e.folder);
        return true;
    }
    CHECK(s_nodes[node].e.folder || !player_pick_folder(at - l.first), "Titel als Ordner gespielt");
    const bool title = player_pick(at - l.first);
    CHECK(title == !s_nodes[node].e.folder);
    return true;
}

static int find_node(const char *name)
{
    for (int i = 1; i < s_node_count; i++)
    {
        if (strcmp(s_nodes[i].e.name, name) == 0)
        {
            return i;
        }
    }
    CHECK(false, "%s", name);
    return 0;
}

// Touches folders one after the other until the entry is reached, and the entry itself.
static void touch(int node)
{
    int path[64], n = 0;
    player_browse(true);
    idle();
    player_list_t l;
    for (player_get_list(&l); l.state == LIST_READY && !l.root; player_get_list(&l))
    {
        player_leave_folder();
        idle();
    }
    CHECK_LIST(0);
    for (int i = node; i > 0; i = s_nodes[i].parent)
        path[n++] = i;
    for (int i = n - 1; i >= 0; i--)
    {
        CHECK(touch_row(s_nodes[path[i]].parent, path[i], s_whole && i == 0));
        if (i > 0)
        {
            idle();
            CHECK_LIST(path[i]);
        }
    }
}

// Has a folder played as a whole.
static void touch_folder(int node)
{
    s_whole = true;
    touch(node);
    s_whole = false;
    player_shuffle(false);
    player_browse(false);
}

static void test_list(void)
{
    static int list[NODES_MAX];
    player_list_t l;
    make_card(600);
    new_player();
    player_browse(true);
    player_get_list(&l);
    CHECK(l.state == LIST_READING);
    idle();
    CHECK_LIST(0);
    player_get_list(&l);
    CHECK(l.first == 0 && l.chosen == -1);
    // Up and down through the root and through the large folder
    for (int round = 0; round < 2; round++)
    {
        const int parent = round ? find_node("Übungen") : 0, n = children(parent, list);
        int pages = 0;
        if (round)
        {
            CHECK(touch_row(0, parent, false));
            idle();
        }
        CHECK_LIST(parent);
        int longest = 0;
        for (player_get_list(&l); l.first + PLAYER_ROWS < n; player_get_list(&l), pages++)
        {
            const int64_t start = s_time_us;
            player_turn(1);
            idle();
            CHECK_LIST(parent);
            longest = (int)(s_time_us - start) > longest ? (int)(s_time_us - start) : longest;
        }
        CHECK(pages == (n - 1) / PLAYER_ROWS, "%d Seiten für %d Einträge", pages, n);
        player_turn(1);
        idle();
        CHECK_LIST(parent);
        for (player_get_list(&l); l.first > 0; player_get_list(&l))
        {
            player_turn(-1);
            idle();
            CHECK_LIST(parent);
        }
        player_turn(-1);
        idle();
        CHECK_LIST(parent);
        // Several quick touches
        for (int i = 0; i < 4; i++)
            player_turn(1);
        idle();
        CHECK_LIST(parent);
        player_get_list(&l);
        CHECK(l.first == (n - PLAYER_ROWS < 20 ? n - PLAYER_ROWS : 20), "%d", l.first);
        printf("  %d Einträge: eine Seite liest %d Sektoren\n", n, longest / 400);
    }
    // Back up with the previous folder in the middle
    player_leave_folder();
    idle();
    CHECK_LIST(0);
    int at = 0;
    for (const int n = children(0, list); at < n && list[at] != find_node("Übungen"); at++)
    {
    }
    player_get_list(&l);
    CHECK(at >= l.first && at < l.first + PLAYER_ROWS);
    // At the root, the key does nothing
    player_leave_folder();
    idle();
    CHECK_LIST(0);
    // Deep folders and empty ones
    touch(find_node("Ebene 16 mit einem längeren Namen"));
    idle();
    CHECK_LIST(find_node("Ebene 16 mit einem längeren Namen"));
    for (int i = find_node("Ebene 16 mit einem längeren Namen"); i > 0;)
    {
        i = s_nodes[i].parent;
        player_leave_folder();
        idle();
        CHECK_LIST(i);
    }
    touch(find_node("auch leer"));
    idle();
    CHECK_LIST(find_node("auch leer"));
    player_get_list(&l);
    CHECK(l.count == 0);
    CHECK(!player_pick(0));
    player_turn(1);
    idle();
    CHECK_LIST(find_node("auch leer"));
    player_browse(false);
    idle();
    CHECK(s_mounts == 0);
}

static void test_rows(void)
{
    static const struct
    {
        const char *file, *name;
        int number;
    } cases[] = {
        { "01 - Anfang.mp3", "Anfang", 1 }, { "2. Mitte.mp3", "Mitte", 2 }, { "003.mp3", "003", -1 }, { "12_Ende.mp3", "Ende", 12 }, { "Ohne Nummer.mp3", "Ohne Nummer", -1 }
    };

    player_row_t r;
    begin_tree();
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
        add_title(0, cases[i].file, 1);
    end_card();
    new_player();
    player_browse(true);
    idle();
    for (int row = 0; row < PLAYER_ROWS; row++)
    {
        bool known = false;
        player_get_row(row, &r);
        for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
            known |= strcmp(r.name, cases[i].name) == 0 && r.number == cases[i].number;
        CHECK(known, "'%s' %d", r.name, r.number);
    }
    player_browse(false);
    idle();
}

// Two bytes per letter: names in the list and the line with performer and title end with a whole character at every size.
static void test_cyrillic(void)
{
    static const char performer[] = "Большой оркестр народных инструментов города Примерска";
    static const char title[] = "Вечерняя песня о лете, запись из большого зала";
    char file[256], whole[256], line[256], copy[256];
    player_list_t l;
    player_row_t r;
    begin_tree();
    const int parent = add_folder(0, "Сборник летних песен и танцев из города Примерска");
    snprintf(file, sizeof file, "07 - %s - %s.mp3", performer, title);
    const int node = add_title(parent, file, 1);
    end_card();
    new_player();
    touch(node);
    player_get_list(&l);
    player_get_row(0, &r);
    CHECK(strcmp(l.folder, "Сборник летних песен и танцев из г") == 0, "'%s'", l.folder);
    CHECK(strcmp(r.name, "Большой оркестр народных инструментов города Приме") == 0 && r.number == 7, "'%s' %d", r.name, r.number);
    player_browse(false);
    CHECK(play());
    CHECK(strcmp(status().tags.performer, "Большой оркестр народных инструментов города Приме") == 0, "'%s'", status().tags.performer);
    CHECK(strcmp(status().tags.title, title) == 0, "'%s'", status().tags.title);
    player_line(whole, sizeof whole);
    for (size_t size = 1; size <= sizeof line; size++)
    {
        player_line(line, size);
        utf8_copy(copy, sizeof copy, line);
        CHECK(strlen(line) < size && strncmp(line, whole, strlen(line)) == 0 && strcmp(copy, line) == 0, "%zu: '%s'", size, line);
    }
    idle();
}

// Plays the whole card from its first title.
static void test_order_of_titles(void)
{
    static int list[NODES_MAX];
    int expected = 0;
    make_card(150);
    new_player();
    const int n = play_order(0, list, 0);
    touch(list[0]);
    player_browse(false);
    s_logged = s_waiting = 0;
    CHECK(play());
    CHECK(status().message == PLAYER_END);
    evaluate_log();
    for (int i = 0; i < n; i++)
    {
        if (!s_nodes[list[i]].title)
            continue;
        const heard_t *h = &s_heard[expected++];
        CHECK(expected <= s_heard_count && h->title == s_nodes[list[i]].title && h->first == 0, "%d: Titel %d ab %d statt %d", expected, h->title, h->first, s_nodes[list[i]].title);
    }
    CHECK(expected == s_heard_count, "%d statt %d", s_heard_count, expected);
    // The end: next stays there, previous goes back, playing again repeats the last title
    player_step(1);
    CHECK(play() && status().message == PLAYER_END);
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    evaluate_log();
    CHECK(s_heard_count == 1 && s_heard[0].title == s_nodes[list[n - 1]].title);
    player_step(-1);
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    evaluate_log();
    CHECK(s_heard_count == 2 && s_heard[0].title == s_nodes[list[n - 2]].title, "%d", s_heard_count);
    idle();
    CHECK(s_mounts == 0);
}

// Plays until the end and compares what has been heard with the titles of a list from the given one on.
static void check_heard(const int *list, int n, int from, player_message_t message, int line)
{
    int expected = 0;
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == message, "Zeile %d: Meldung %d", line, status().message);
    evaluate_log();
    for (int i = from; i < n; i++)
    {
        const node_t *t = &s_nodes[list[i]];
        if (!t->title)
            continue;
        const heard_t *h = &s_heard[expected++];
        CHECK(expected <= s_heard_count && h->title == t->title && h->first == 0 && h->last == t->frames - 1, "Zeile %d: Titel %d statt '%s'", line, h->title, t->e.name);
    }
    CHECK(expected == s_heard_count, "Zeile %d: %d Titel statt %d", line, s_heard_count, expected);
}

#define CHECK_HEARD(list, n, from, message) check_heard(list, n, from, message, __LINE__)

static int s_hook_at;

static void stop_hook(void)
{
    if (s_sends >= s_hook_at)
        s_stop = true;
}

static void test_steps(void)
{
    static int list[NODES_MAX];
    make_card(20);
    new_player();
    const int n = play_order(0, list, 0);
    touch(list[0]);
    player_browse(false);
    s_hook = stop_hook;
    // Every title in turn, then all the way back. Titles without sound are passed over in the direction of the last key
    for (int dir = 1; dir >= -1; dir -= 2)
    {
        for (int i = dir > 0 ? 0 : n - 1; i >= 0 && i < n; i += dir)
        {
            if (!s_nodes[list[i]].title)
                continue;
            s_logged = s_waiting = 0;
            s_sends = 0;
            s_hook_at = 2;
            const bool ended = play();
            evaluate_log();
            CHECK(!ended && s_waiting > 0);
            const uint8_t *p = s_log;
            CHECK(p[4] == 'T' && (p[5] << 8 | p[6]) == s_nodes[list[i]].title, "%d: Titel %d statt %d", i, p[5] << 8 | p[6], s_nodes[list[i]].title);
            if (i + dir >= 0 && i + dir < n)
                player_step(dir);
        }
    }
    // Previous at the first title starts it again, several keys at once count
    player_step(-1);
    s_logged = s_waiting = 0;
    s_sends = 0;
    CHECK(!play());
    CHECK((s_log[5] << 8 | s_log[6]) == s_nodes[list[0]].title);
    player_step(1);
    player_step(1);
    player_step(1);
    player_step(-1);
    s_logged = s_waiting = 0;
    s_sends = 0;
    CHECK(!play());
    CHECK((s_log[5] << 8 | s_log[6]) == s_nodes[list[2]].title);
    // Without playback, the selection moves as well and the card is released afterwards
    player_step(1);
    idle();
    CHECK(s_mounts == 0);
    s_logged = s_waiting = 0;
    s_sends = 0;
    CHECK(!play());
    CHECK((s_log[5] << 8 | s_log[6]) == s_nodes[list[3]].title);
    s_hook = NULL;
    idle();
}

// A card whose titles all cannot be played, and one where only the first ones cannot.
static void test_unplayable(void)
{
    begin_tree();
    for (int i = 0; i < 8; i++)
    {
        char name[32];
        snprintf(name, sizeof name, "Kaputt %d.mp3", i);
        add_title(0, name, 0);
    }
    end_card();
    new_player();
    touch(1);
    const int64_t start = s_time_us;
    CHECK(play() && status().message == PLAYER_END);
    CHECK(s_logged == 0 && s_time_us - start > 15000000, "%d ms", (int)((s_time_us - start) / 1000));
    begin_tree();
    add_title(0, "1.mp3", 0);
    add_title(0, "2.mp3", 0);
    const int good = add_title(0, "3.mp3", 200);
    end_card();
    new_player();
    touch(good);
    player_step(-1);
    s_hook = stop_hook;
    s_hook_at = 0;
    CHECK(!play());
    s_hook = NULL;
    // Backwards over 2 and 1, then forwards again to 3
    CHECK(play() && status().message == PLAYER_END);
    evaluate_log();
    CHECK(s_heard_count == 1 && s_heard[0].title == s_nodes[good].title && s_heard[0].first == 0);
}

static void test_pause(void)
{
    begin_tree();
    const int one = add_title(0, "Lang.mp3", 1200);
    add_title(0, "Nach dem langen.mp3", 5);
    end_card();
    new_player();
    touch(one);
    player_browse(false);
    s_hook = stop_hook;
    int stops = 0;
    uint32_t pcm = 0; // decoded in all the pieces of the title
    bool ended = false;
    while (!ended && stops < 1000)
    {
        s_sends = 0;
        s_hook_at = 1 + stops * 7 % 25 * (int)(s_buffer / 4096) / 2; // some of them before the first sound leaves the buffer
        ended = play();
        const int seconds = status().seconds;
        pcm += s_pcm;
        CHECK(strcmp(status().tags.title, "Lang") != 0 || abs(seconds - (int)(pcm / 44100)) <= 1, "%d statt %d nach %d Unterbrechungen", seconds, (int)(pcm / 44100), stops);
        if (stops % 3 == 0)
        {
            idle(); // releases the card
            CHECK(s_mounts == 0);
        }
        CHECK(status().seconds == seconds);
        stops++;
    }
    evaluate_log();
    int lost = 0, twice = 0;
    CHECK(s_heard[0].title == s_nodes[one].title && s_heard[0].first == 0);
    for (int i = 1; i < s_heard_count - 1; i++)
    {
        const int gap = s_heard[i].first - s_heard[i - 1].last - 1;
        CHECK(gap >= -1 && gap <= 1, "%d Rahmen bei %d", gap, s_heard[i].first);
        lost += gap > 0;
        twice += gap < 0;
    }
    CHECK(s_heard[s_heard_count - 1].title == s_nodes[one].title + 1);
    printf("  %d Unterbrechungen: %d Rahmen verloren, %d doppelt\n", stops, lost, twice);
    // Without interruption, the time is right
    new_player();
    touch(one);
    player_browse(false);
    s_hook = stop_hook;
    s_sends = 0;
    s_hook_at = 900;
    CHECK(!play());
    const int expected = (int)((s_logged - s_waiting) / FRAME_SIZE * FRAME_PCM / 44100);
    CHECK(abs(status().seconds - expected) <= 1, "%d statt %d", status().seconds, expected);
    s_hook = NULL;
    idle();
}

// The list is used while a title plays.
static int s_ui_parent, s_ui_step;

static void list_hook(void)
{
    static unsigned generation;
    player_list_t l;
    if (s_sends % 10)
        return;
    CHECK(s_ui_step == 0 || player_generation() != generation, "keine Antwort nach 10 Übertragungen");
    generation = player_generation();
    player_get_list(&l);
    if (l.state != LIST_READY)
        return;
    CHECK_LIST(s_ui_parent);
    if (s_ui_step % 5 < 3)
    {
        player_turn(s_ui_step % 2 ? -1 : 1);
    }
    else if (s_ui_step % 5 == 3 && s_ui_parent)
    {
        player_leave_folder();
        s_ui_parent = s_nodes[s_ui_parent].parent;
    }
    else
    {
        static int list[NODES_MAX];
        children(s_ui_parent, list);
        if (l.count && s_nodes[list[l.first]].e.folder)
        {
            CHECK(!player_pick(0));
            s_ui_parent = list[l.first];
        }
        else
        {
            player_turn(1);
            player_turn(-1);
        }
    }
    s_ui_step++;
}

static void test_list_while_playing(void)
{
    make_card(300);
    new_player();
    touch(find_node("Titel.mp3"));
    s_ui_parent = 0;
    s_ui_step = 0;
    s_hook = list_hook;
    player_browse(true);
    CHECK(play());
    CHECK(status().message == PLAYER_END && s_ui_step > 20, "%d Schritte", s_ui_step);
    s_hook = NULL;
    // The row of the current title follows
    player_browse(true);
    idle();
    player_list_t l;
    player_get_list(&l);
    CHECK(l.chosen >= 0);
    player_browse(false);
    idle();
}

// Removes the card after every possible number of sectors and inserts it again.
static void test_pulled(void)
{
    begin_tree();
    const int sub = add_folder(0, "Ordner");
    const int one = add_title(sub, "Eins.mp3", 60);
    add_title(sub, "Zwei.mp3", 60);
    end_card();
    int ends = 0, titles = 0;
    uint8_t *keep = s_disk;
    for (int reads = 0; ends == 0; reads++)
    {
        CHECK(reads < 2000);
        new_player();
        touch(one);
        player_browse(reads % 2);
        s_reads_left = reads;
        CHECK(play());
        player_message_t m = status().message;
        ends += m == PLAYER_END;
        CHECK(m == PLAYER_END || m == PLAYER_NO_CARD || m == PLAYER_UNREADABLE, "nach %d Sektoren: %d", reads, m);
        if (m == PLAYER_END)
            break;
        // Without a card the same again
        s_disk = NULL;
        CHECK(play() && status().message == PLAYER_NO_CARD);
        idle();
        player_list_t l;
        player_get_list(&l);
        CHECK(!(reads % 2) || l.state == LIST_NO_CARD, "%d", l.state);
        // Back again: the title continues, the list appears by itself
        s_disk = keep;
        s_reads_left = NEVER;
        s_time_us += 3000000;
        idle();
        player_get_list(&l);
        CHECK(!(reads % 2) || l.state == LIST_READY, "%d", l.state);
        CHECK(play() && status().message == PLAYER_END);
        evaluate_log();
        titles += s_heard[s_heard_count - 1].last == 59;
        CHECK(s_heard_count >= 1 && s_heard[s_heard_count - 1].title == 2, "nach %d Sektoren: %d", reads, s_heard[s_heard_count - 1].title);
        player_browse(false);
        idle();
        CHECK(s_mounts == 0);
    }
    printf("  %d Zeitpunkte für das Herausziehen\n", titles);
}

static void test_no_card(void)
{
    player_list_t l;
    begin_tree();
    add_title(0, "Eins.mp3", 5);
    end_card();
    uint8_t *keep = s_disk;
    new_player();
    s_disk = NULL;
    player_browse(true);
    idle();
    player_get_list(&l);
    CHECK(l.state == LIST_NO_CARD);
    // One attempt every two seconds
    const int before = s_opened;
    for (int i = 0; i < 100; i++)
    {
        s_time_us += 100000;
        idle();
    }
    CHECK(s_opened - before >= 4 && s_opened - before <= 6, "%d Versuche", s_opened - before);
    s_disk = keep;
    s_formatted = false;
    s_time_us += 3000000;
    idle();
    player_get_list(&l);
    CHECK(l.state == LIST_UNREADABLE);
    s_formatted = true;
    s_time_us += 3000000;
    idle();
    CHECK_LIST(0);
    // Not enough memory
    player_browse(false);
    idle();
    s_heap_left = 0;
    player_browse(true);
    idle();
    player_get_list(&l);
    CHECK(l.state == LIST_NO_MEMORY);
    s_heap_left = NEVER;
    player_browse(false);
    idle();
}

// ===================================================================
// Random order
// ===================================================================

// The calculation alone: every title once, there and back, without a recognisable pattern, and picked titles in between.
static void test_shuffle(void)
{
    static const int sizes[] = { 1, 2, 3, 4, 5, 6, 7, 10, 31, 100, 882, 5000, SHUFFLE_TITLES_MAX };
    static bool seen[SHUFFLE_TITLES_MAX];
    static int order[SHUFFLE_TITLES_MAX], spread[10][10];
    shuffle_place_t to;
    int left;
    for (size_t k = 0; k < sizeof sizes / sizeof *sizes; k++)
    {
        const int n = sizes[k];
        for (int round = 0; round < (n > 1000 ? 2 : 50); round++)
        {
            shuffle_begin(esp_random(), n, false);
            CHECK(shuffle_current() == SHUFFLE_NONE && shuffle_look(-1, &to, &left) == SHUFFLE_NONE && left == -1);
            memset(seen, 0, sizeof seen);
            int near = 0, same_step = 0;
            for (int i = 0; i < n; i++)
            {
                order[i] = shuffle_look(1, &to, &left);
                CHECK(order[i] >= 0 && order[i] < n && !seen[order[i]] && left == 0, "%d von %d: %d", i, n, order[i]);
                seen[order[i]] = true;
                shuffle_go(to);
                near += i > 0 && abs(order[i] - order[i - 1]) == 1;
                same_step += i > 1 && order[i] - order[i - 1] == order[i - 1] - order[i - 2];
            }
            // In a random order, two neighbours and one repeated distance are to be expected
            CHECK(n < 100 || (near < 12 && same_step < 8), "%d: %d Nachbarn, %d gleiche Schritte", n, near, same_step);
            CHECK(shuffle_look(1, &to, &left) == SHUFFLE_NONE && left == 1);
            for (int i = n - 2; i >= 0; i--)
            {
                CHECK(shuffle_look(-1, &to, &left) == order[i]);
                shuffle_go(to);
            }
            CHECK(shuffle_look(-1, &to, &left) == SHUFFLE_NONE);
            CHECK(shuffle_look(n + 5, &to, &left) == (n > 1 ? order[n - 1] : SHUFFLE_NONE) && left == 6, "%d", left);
            // Another pass, which does not begin with the last title
            while (shuffle_look(1, &to, &left) != SHUFFLE_NONE)
                shuffle_go(to);
            shuffle_restart(esp_random());
            CHECK(shuffle_current() == SHUFFLE_NONE && !shuffle_over());
            CHECK(n == 1 || shuffle_look(1, &to, &left) != order[n - 1]);
        }
    }
    // Each title comes to each position equally often
    for (int i = 0; i < 20000; i++)
    {
        shuffle_begin((uint32_t)i, 10, false);
        for (int at = 0; at < 10; at++)
        {
            spread[at][shuffle_look(1, &to, &left)]++;
            shuffle_go(to);
        }
    }
    double chi = 0;
    for (int i = 0; i < 100; i++)
        chi += (spread[i / 10][i % 10] - 2000.0) * (spread[i / 10][i % 10] - 2000.0) / 2000;
    CHECK(chi < 140, "Chi-Quadrat %.0f statt um 81", chi);
    printf("  Verteilung auf die Plätze: Chi-Quadrat %.0f, zu erwarten 81\n", chi);
}

/**
 * @brief Expected course of a pass: what has been played, and what is known to follow after going back
 */
typedef struct
{
    int titles[NODES_MAX];
    bool picked[NODES_MAX];
    int count, at, picks;
} course_t;

static course_t s_course;

static bool in_course(int title)
{
    for (int i = 0; i < s_course.count; i++)
    {
        if (s_course.titles[i] == title)
        {
            return true;
        }
    }
    return false;
}

static void remove_at(int i)
{
    s_course.count--;
    memmove(&s_course.titles[i], &s_course.titles[i + 1], sizeof *s_course.titles * (size_t)(s_course.count - i));
    memmove(&s_course.picked[i], &s_course.picked[i + 1], sizeof *s_course.picked * (size_t)(s_course.count - i));
}

static void course_begin(int title)
{
    s_course = (course_t){ .titles = { title }, .picked = { true }, .count = 1, .picks = 1 };
}

static void course_pick(int title)
{
    if (s_course.titles[s_course.at] == title)
        return;
    for (int i = s_course.count - 1; i > s_course.at; i--)
    {
        if (s_course.titles[i] == title && !s_course.picked[i])
            remove_at(i);
    }
    s_course.at++;
    memmove(&s_course.titles[s_course.at + 1], &s_course.titles[s_course.at], sizeof *s_course.titles * (size_t)(s_course.count - s_course.at));
    memmove(&s_course.picked[s_course.at + 1], &s_course.picked[s_course.at], sizeof *s_course.picked * (size_t)(s_course.count - s_course.at));
    s_course.titles[s_course.at] = title;
    s_course.picked[s_course.at] = true;
    s_course.count++;
    s_course.picks++;
}

// Compares a title with the expected course after moving by `steps`. A new one must not have been played before.
static void course_step(int steps, int title, int line)
{
    int target = s_course.at + steps;
    target = target < 0 ? 0 : target;
    if (target < s_course.count)
    {
        CHECK(title == s_course.titles[target], "Zeile %d: Platz %d: Titel %d statt %d", line, target, title, s_course.titles[target]);
    }
    else
    {
        CHECK(target == s_course.count && !in_course(title), "Zeile %d: Titel %d schon gespielt", line, title);
        s_course.titles[s_course.count] = title;
        s_course.picked[s_course.count++] = false;
    }
    s_course.at = target;
}

#define COURSE_STEP(steps, title) course_step(steps, title, __LINE__)

// Plays the beginning of the selected title like after a key. Returns its number, -1 at the end of the pass.
static int begin_title(void)
{
    s_hook = stop_hook;
    s_logged = s_waiting = 0;
    s_sends = 0;
    s_hook_at = 2;
    const bool ended = play();
    s_hook = NULL;
    CHECK(!ended || status().message == PLAYER_END || status().message == PLAYER_FOLDER_END, "%d", status().message);
    return ended ? -1 : s_log[5] << 8 | s_log[6];
}

// Checks what has been heard since the pass began: every title that can be played once and completely.
static void check_pass(int line)
{
    static int times[NODES_MAX + 1];
    memset(times, 0, sizeof times);
    evaluate_log();
    for (int i = 0; i < s_heard_count; i++)
        times[s_heard[i].title]++;
    for (int i = 1; i < s_node_count; i++)
    {
        if (s_nodes[i].title)
            CHECK(times[s_nodes[i].title] == on_tour(i), "Zeile %d: '%s' %d-mal", line, s_nodes[i].e.name, times[s_nodes[i].title]);
    }
    for (int i = 0; i < s_heard_count; i++)
    {
        int n = 1;
        while (s_nodes[n].title != s_heard[i].title)
            n++;
        CHECK(s_heard[i].first == 0 && s_heard[i].last == s_nodes[n].frames - 1, "Zeile %d: Titel %d von %d bis %d", line, s_heard[i].title, s_heard[i].first, s_heard[i].last);
    }
}

#define CHECK_PASS() check_pass(__LINE__)

// Folders with very different numbers of titles, some of them empty.
static void make_uneven_card(int big, int frames)
{
    char name[64];
    begin_tree();
    const int full = add_folder(0, "Voll");
    const int one = add_folder(0, "Einzeln");
    add_folder(0, "Leer");
    for (int i = 0; i < big; i++)
    {
        snprintf(name, sizeof name, "%d - Stück.mp3", i + 1);
        add_title(full, name, frames + i % 5);
        if (i % 40 == 0)
        {
            snprintf(name, sizeof name, "Fach %d", i);
            const int box = add_folder(add_folder(full, name), "Innen");
            add_title(box, "Eins.mp3", frames + 5);
            if (i % 80 == 0)
                add_title(box, "Zwei.mp3", frames + 6);
        }
    }
    add_title(one, "Allein.mp3", frames + 7);
    add_title(0, "Oben.mp3", frames + 8);
    end_card();
}

// Plays whole cards, with and without the number of titles being known beforehand.
static void test_shuffled_card(void)
{
    static int first[NODES_MAX];
    int ordered = 0;
    player_shuffle(true);
    for (int kind = 0; kind < 6; kind++)
    {
        if (kind < 2)
        {
            begin_tree();
            for (int i = 0; i <= kind; i++)
                add_title(0, i ? "Zwei.mp3" : "Eins.mp3", 5);
            end_card();
        }
        else if (kind < 4)
        {
            make_uneven_card(kind == 2 ? 3 : 600, 3);
        }
        else
        {
            make_card(150);
        }
        int titles = 0;
        for (int i = 1; i < s_node_count; i++)
            titles += on_tour(i);
        s_known_titles = kind % 2 ? titles : 0;
        new_player();
        const int start = kind < 2 ? 1 : find_node(kind < 4 ? "Oben.mp3" : "Titel.mp3");
        touch(start);
        player_browse(false);
        for (int pass = 0; pass < 3; pass++)
        {
            s_logged = s_waiting = 0;
            CHECK(play() && status().message == PLAYER_END);
            CHECK_PASS();
            // The first pass begins with the picked title, the others with another one than the last title of the previous pass
            CHECK(pass > 0 || s_heard[0].title == s_nodes[start].title);
            CHECK(pass == 0 || s_heard_count < 2 || s_heard[0].title != first[s_heard_count - 1]);
            int same = 0;
            for (int i = 0; i < s_heard_count; i++)
            {
                same += pass > 0 && s_heard[i].title == first[i];
                first[i] = s_heard[i].title;
                ordered += i > 0 && titles > 500 && s_heard[i].title == s_heard[i - 1].title + 1;
            }
            CHECK(titles < 100 || same < 12, "%d Titel am selben Platz", same);
            idle();
            CHECK(s_mounts == 0);
        }
    }
    CHECK(ordered < 40, "%d", ordered);
    // An empty card
    begin_tree();
    add_folder(0, "Leer");
    end_card();
    new_player();
    CHECK(play() && status().message == PLAYER_NO_TITLE);
    player_step(1);
    CHECK(play() && status().message == PLAYER_NO_TITLE);
    player_browse(true);
    idle();
    CHECK_LIST(0);
    player_browse(false);
    idle();
}

// Keys and picked titles in random order, compared with the course that is expected.
static void test_shuffled_steps(void)
{
    int longest = 0, kinds[4] = { 0 };
    make_uneven_card(30, 120);
    new_player();
    const int count = s_titles;
    player_shuffle(true);
    for (int round = 0; round < 40; round++)
    {
        s_known_titles = round % 2 ? count : 0;
        // Switching off and on begins a new pass with the current title
        if (round > 0)
        {
            player_shuffle(false);
            CHECK(begin_title() >= 0);
            player_shuffle(true);
        }
        int pick = 1 + rand() % (s_node_count - 1);
        while (!s_nodes[pick].title)
            pick = 1 + rand() % (s_node_count - 1);
        touch(pick);
        CHECK(begin_title() == s_nodes[pick].title);
        course_begin(s_nodes[pick].title);
        for (int i = 0; i < 120; i++)
        {
            const int kind = rand() % 10;
            if (kind == 0 && s_course.picks < 16)
            {
                pick = 1 + rand() % (s_node_count - 1);
                if (!s_nodes[pick].title)
                    continue;
                // The current title plays until the search has given it its number
                s_sends = 0;
                s_hook_at = 40;
                s_hook = stop_hook;
                CHECK(!play());
                s_hook = NULL;
                touch(pick);
                course_pick(s_nodes[pick].title);
                CHECK(begin_title() == s_nodes[pick].title);
                kinds[0]++;
                continue;
            }
            // In every other round there are more keys forwards, so that the pass comes to its end
            const int steps = kind < 6 + round % 2 * 3 ? 1 : kind < 8 ? -1
                                                                      : -(1 + rand() % 5);
            for (int k = 0; k < abs(steps); k++)
                player_step(steps > 0 ? 1 : -1);
            const int title = begin_title();
            if (title < 0)
            {
                CHECK(steps > 0 && s_course.at == s_course.count - 1);
                for (int k = 1; k <= count; k++)
                    CHECK(in_course(k), "Titel %d fehlt", k);
                kinds[3]++;
                break;
            }
            COURSE_STEP(steps, title);
            kinds[steps > 0 ? 1 : 2]++;
        }
        longest = s_course.count > longest ? s_course.count : longest;
        if (shuffle_over())
            continue;
        // Several titles forwards at once, back again and forwards over known ones
        const int before = s_course.titles[s_course.at];
        for (int k = 0; k < 3; k++)
            player_step(1);
        const int far = begin_title();
        if (far < 0)
            continue;
        for (int k = 0; k < 3; k++)
            player_step(-1);
        CHECK(begin_title() == before);
        for (int k = 0; k < 3; k++)
            player_step(1);
        CHECK(begin_title() == far);
    }
    printf("  %d Titel, %d angetippt, %d-mal vor, %d-mal zurück, %d-mal am Ende, längster Verlauf %d\n", count, kinds[0], kinds[1], kinds[2], kinds[3], longest);
    // A card that is not mounted meanwhile does not change the course
    player_shuffle(false);
    begin_title();
    player_shuffle(true);
    touch(find_node("Oben.mp3"));
    player_browse(false);
    const int first = begin_title();
    player_step(1);
    const int second = begin_title();
    idle();
    CHECK(s_mounts == 0);
    player_step(-1);
    CHECK(begin_title() == first);
    idle();
    player_step(1);
    CHECK(begin_title() == second);
    // Twice back from the second title: the first one starts again
    player_step(-1);
    player_step(-1);
    CHECK(begin_title() == first);
    evaluate_log();
    CHECK(s_heard[0].first == 0);
}

static bool s_switch_to;
static int s_switch_at;

static void switch_hook(void)
{
    if (s_sends == s_switch_at)
        player_shuffle(s_switch_to);
}

// The order is changed in the middle of a title.
static void test_switching(void)
{
    static int list[NODES_MAX];
    make_uneven_card(60, 40);
    new_player();
    const int n = play_order(0, list, 0);
    for (int at = 1; at < 400; at += 13)
    {
        // On: the title plays to its end, all others follow once
        player_shuffle(false);
        touch(find_node("Oben.mp3"));
        player_browse(false);
        s_logged = s_waiting = 0;
        s_sends = 0;
        s_switch_at = at;
        s_switch_to = true;
        s_hook = switch_hook;
        CHECK(play() && status().message == PLAYER_END);
        evaluate_log();
        int k = 0; // titles until then in the order of the names, the first random one may also be the next one
        while (s_heard[k].title == s_nodes[list[k]].title)
            k++;
        for (int i = 0; i < s_heard_count; i++)
            CHECK(s_heard[i].first == 0 && s_heard[i].last >= 39, "%d: Titel %d von %d bis %d", at, i, s_heard[i].first, s_heard[i].last);
        CHECK(k > 0 && (s_heard_count == k - 1 + n || s_heard_count == k - 2 + n), "%d: %d und %d Titel", at, k, s_heard_count);
        // Off: the titles behind the current one follow in the order of the names
        player_shuffle(true);
        touch(find_node("Oben.mp3"));
        player_browse(false);
        s_logged = s_waiting = 0;
        s_sends = 0;
        s_switch_to = false;
        CHECK(play() && status().message == PLAYER_END);
        evaluate_log();
        int from = n - 1;
        for (k = s_heard_count - 1; k > 0 && from > 0 && s_heard[k].title == s_nodes[list[from]].title && s_heard[k - 1].title == s_nodes[list[from - 1]].title; k--)
            from--;
        CHECK(s_heard[s_heard_count - 1].title == s_nodes[list[n - 1]].title && k <= at / 30 + 2, "%d: ab %d von %d", at, k, s_heard_count);
        for (int i = 0; i < s_heard_count; i++)
            CHECK(s_heard[i].first == 0 && s_heard[i].last >= 39);
    }
    s_hook = NULL;
    // Playing on behind the end of the names begins with the last title and goes on at random
    player_shuffle(true);
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    CHECK_PASS();
    CHECK(s_heard[0].title == s_nodes[list[n - 1]].title);
    // Previous behind the end leads back into the same pass
    const int last = s_heard[s_heard_count - 1].title, before = s_heard[s_heard_count - 2].title;
    player_step(-1);
    CHECK(begin_title() == before);
    player_step(1);
    CHECK(begin_title() == last);
    player_step(1);
    CHECK(begin_title() == -1);
    player_step(1);
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    CHECK_PASS();
}

// Most titles contain no sound. They are named and left out, in both directions.
static void test_shuffled_unplayable(void)
{
    char name[32];
    begin_tree();
    for (int i = 0; i < 30; i++)
    {
        snprintf(name, sizeof name, "Ordner %d", i);
        const int parent = i % 3 ? add_folder(0, name) : 0;
        snprintf(name, sizeof name, "%d.mp3", i);
        add_title(parent, name, i % 5 ? 0 : 30);
    }
    end_card();
    new_player();
    player_shuffle(true);
    touch(find_node("1.mp3"));
    player_browse(false);
    s_logged = s_waiting = 0;
    const int64_t start = s_time_us;
    CHECK(play() && status().message == PLAYER_END);
    CHECK_PASS();
    CHECK(s_heard_count == 6 && s_time_us - start > 24 * 2000000, "%d Titel in %d ms", s_heard_count, (int)((s_time_us - start) / 1000));
    int titles[6];
    for (int i = 0; i < 6; i++)
        titles[i] = s_heard[i].title;
    // Others that cannot be played may follow the last one of these
    player_step(-1);
    int at = begin_title() == titles[5] ? 5 : 4;
    while (at-- > 0)
    {
        player_step(-1);
        CHECK(begin_title() == titles[at], "%d", at);
    }
    // In front of the first one that can be played, there is nothing but others or nothing at all. It comes again
    player_step(-1);
    CHECK(begin_title() == titles[0]);
    // Nothing can be played
    begin_tree();
    for (int i = 0; i < 8; i++)
    {
        snprintf(name, sizeof name, "Kaputt %d.mp3", i);
        add_title(0, name, 0);
    }
    end_card();
    new_player();
    touch(3);
    s_logged = 0;
    CHECK(play() && status().message == PLAYER_END && s_logged == 0);
    CHECK(play() && status().message == PLAYER_END && s_logged == 0);
}

static void busy_hook(void)
{
    if (s_sends % 25)
        return;
    switch (rand() % 4)
    {
    case 0: player_leave_folder(); break;
    case 1: player_turn(-1); break;
    case 2: player_turn(1); break;
    default:
    {
        player_row_t r;
        const int row = rand() % PLAYER_ROWS;
        player_get_row(row, &r);
        if (r.folder)
            player_pick(row);
        break;
    }
    }
}

// The next title is found while the current one plays: no gap in between, whatever the size of the card. The list is used meanwhile.
static void test_shuffled_gaps(void)
{
    for (int kind = 0; kind < 3; kind++)
    {
        make_uneven_card(kind ? 250 : 80, 300);
        s_known_titles = kind ? s_titles : 0;
        new_player();
        player_shuffle(true);
        touch(find_node("Oben.mp3"));
        player_browse(kind == 1);
        s_logged = s_waiting = 0;
        s_real_time = true;
        s_sector_us = 2000;
        s_filled = false;
        s_gaps = 0;
        s_heard_until = s_time_us;
        if (kind == 1)
            s_hook = busy_hook;
        CHECK(play() && status().message == PLAYER_END);
        s_hook = NULL;
        s_real_time = false;
        s_sector_us = 400;
        CHECK_PASS();
        CHECK(s_gaps == 0, "%d Lücken bei %d Übergängen", s_gaps, s_heard_count - 1);
        printf("  %d Übergänge, %d Lücken, wenigstens %d von %d Byte im Puffer\n", s_heard_count - 1, s_gaps, s_least, (int)s_buffer);
        s_least = NEVER;
        idle();
    }
}

// The number of titles is wrong, another card is inserted, or the card is pulled during the search.
static void test_shuffled_other_card(void)
{
    make_uneven_card(50, 30);
    s_known_titles = s_titles + 40;
    new_player();
    player_shuffle(true);
    touch(find_node("Oben.mp3"));
    player_browse(false);
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    CHECK_PASS();
    // The same title on a card with other ones begins a new pass
    player_step(-1);
    CHECK(begin_title() > 0);
    touch(find_node("Oben.mp3"));
    CHECK(begin_title() > 0);
    player_browse(false);
    idle();
    make_uneven_card(20, 30);
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    CHECK_PASS();
    CHECK(s_heard[0].title == s_nodes[find_node("Oben.mp3")].title);
    // A card without it: the message, then the pass begins with what is picked
    idle();
    begin_tree();
    for (int i = 0; i < 9; i++)
    {
        char name[32];
        snprintf(name, sizeof name, "Neu %d.mp3", i);
        add_title(0, name, 60);
    }
    end_card();
    CHECK(play() && status().message == PLAYER_NO_TITLE);
    touch(5);
    player_browse(false);
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    CHECK_PASS();
    // Pulled after every possible number of sectors. The pass goes on once the card is back
    uint8_t *disk = s_disk;
    for (int reads = 1; reads < 150; reads++)
    {
        touch(1 + reads % 9);
        player_browse(false);
        s_logged = s_waiting = 0;
        s_reads_left = reads;
        const bool ended = play();
        CHECK(ended && status().message != PLAYER_NO_TITLE, "%d: %d", reads, status().message);
        s_disk = disk;
        s_reads_left = NEVER;
        if (status().message != PLAYER_END)
            CHECK(play() && status().message == PLAYER_END);
        s_logged -= s_waiting;
        s_waiting = 0;
        evaluate_log();
        int seen = 0;
        for (int i = 0; i < s_heard_count; i++)
            seen |= 1 << s_heard[i].title;
        CHECK(seen == 0x3FE, "%d: %x", reads, seen);
        idle();
    }
}

// Another card that does not contain the current title, or another file with its name.
static void test_other_card(void)
{
    begin_tree();
    const int sub = add_folder(0, "Ordner");
    const int one = add_title(sub, "Eins.mp3", 60);
    end_card();
    new_player();
    touch(one);
    player_browse(false);
    s_hook = stop_hook;
    s_sends = 0;
    s_hook_at = 40;
    CHECK(!play());
    s_hook = NULL;
    idle();
    begin_tree();
    add_folder(0, "Ordner");
    s_titles = 6;
    add_title(1, "Eins.mp3", 70);
    end_card();
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    evaluate_log();
    CHECK(s_heard_count == 1 && s_heard[0].title == 7 && s_heard[0].first == 0);
    idle();
    begin_tree();
    add_title(0, "Etwas anderes.mp3", 5);
    end_card();
    CHECK(play() && status().message == PLAYER_NO_TITLE);
    CHECK(!status().chosen);
    player_browse(true);
    idle();
    CHECK_LIST(0);
    CHECK(play() && status().message == PLAYER_NO_TITLE);
    player_browse(false);
    idle();
}

static LBA_t find_sector(const void *data, size_t n)
{
    for (LBA_t i = 0; i < CARD_SECTORS; i++)
    {
        if (memmem(s_disk + (size_t)i * SECTOR, SECTOR, data, n))
        {
            return i;
        }
    }
    CHECK(false, "nicht gefunden");
    return 0;
}

static void test_bad_sectors(void)
{
    static const uint8_t middle[] = { 0xFF, 0xFB, 0x90, 0x00, 'T', 0, 2, 0, 30 };
    begin_tree();
    const int one = add_title(0, "Eins.mp3", 60);
    add_title(0, "Zwei.mp3", 60);
    add_title(0, "Drei.mp3", 60);
    const int sub = add_folder(0, "Ordner");
    add_title(sub, "Vier.mp3", 60);
    end_card();
    // In the middle of a title: it is left out, the others play. Order: Drei, Eins, Zwei, Vier
    new_player();
    touch(one);
    s_logged = s_waiting = 0;
    s_bad_first = s_bad_last = find_sector(middle, sizeof middle);
    CHECK(play() && status().message == PLAYER_END, "%d", status().message);
    evaluate_log();
    CHECK(s_heard_count == 3 && s_heard[0].last == 59 && s_heard[1].title == 2 && s_heard[1].last < 31 && s_heard[2].title == 4 && s_heard[2].last == 59, "%d", s_heard_count);
    player_browse(false);
    idle();
    // In the folder itself: the playback ends with a message, the list goes back to the root
    new_player();
    touch(one);
    s_bad_first = s_bad_last = find_sector("VIER    MP3", 11);
    CHECK(play() && status().message == PLAYER_UNREADABLE, "%d", status().message);
    player_browse(true);
    idle();
    CHECK_LIST(0);
    CHECK(touch_row(0, sub, false));
    idle();
    CHECK_LIST(0);
    // The root itself, once it is no longer in memory
    player_browse(false);
    idle();
    s_bad_first = s_bad_last = find_sector("EINS    MP3", 11);
    player_browse(true);
    idle();
    player_list_t l;
    player_get_list(&l);
    CHECK(l.state == LIST_UNREADABLE);
    CHECK(play() && status().message == PLAYER_UNREADABLE, "%d", status().message);
    player_browse(false);
    idle();
    CHECK(s_mounts == 0);
}

// Every allocation fails once.
static void test_memory(void)
{
    begin_tree();
    const int one = add_title(0, "Eins mit langem Namen.mp3", 10);
    add_title(0, "Zwei mit langem Namen.mp3", 10);
    end_card();
    for (int left = 0;; left++)
    {
        new_player();
        touch(one);
        player_browse(false);
        idle();
        s_heap_left = left;
        CHECK(play());
        if (status().message == PLAYER_END)
            break;
        CHECK(status().message == PLAYER_NO_MEMORY || status().message == PLAYER_UNREADABLE, "%d: %d", left, status().message);
        CHECK(left < 100);
        idle();
        CHECK(s_mounts == 0);
        s_heap_left = NEVER;
        CHECK(play() && status().message == PLAYER_END);
    }
    s_heap_left = NEVER;
    idle();
}

/**
 * @brief Folders of a card that tests the playback of a whole folder
 */
typedef struct
{
    int album;  ///< with titles, further folders and a neighbour whose name begins alike
    int first;  ///< its first title
    int disc;   ///< folder in it
    int second; ///< the neighbour
    int empty;  ///< contains nothing
    int hollow; ///< contains only folders without titles
} folders_t;

static folders_t make_folders(void)
{
    folders_t f;
    begin_tree();
    add_title(0, "Ganz oben.mp3", 12);
    add_title(add_folder(0, "Abend"), "Davor.mp3", 12);
    f.album = add_folder(0, "Album");
    f.second = add_folder(0, "Album 2");
    add_title(f.second, "1 Fremd.mp3", 12);
    add_title(f.second, "2 Fremd.mp3", 12);
    f.first = add_title(f.album, "1 Anfang.mp3", 200);
    add_title(f.album, "2 Mitte.mp3", 12);
    add_title(f.album, "3 Ohne Ton.mp3", 0);
    add_folder(f.album, "Bilder");
    f.disc = add_folder(f.album, "CD 2");
    add_title(add_folder(f.album, "CD 1"), "Eins.mp3", 12);
    add_title(f.disc, "Zwei.mp3", 12);
    add_title(add_folder(f.disc, "Zugabe"), "Drei.mp3", 30);
    f.empty = add_folder(0, "Leer");
    f.hollow = add_folder(0, "Nur Ordner");
    add_folder(add_folder(f.hollow, "Innen"), "Ganz innen");
    add_title(add_folder(0, "Zuletzt"), "Danach.mp3", 12);
    end_card();
    return f;
}

static int title_of(int node)
{
    return s_nodes[node].title;
}

// Returns the position of a node in a list that contains it.
static int position_of(const int *list, int node)
{
    int i = 0;
    while (list[i] != node)
        i++;
    return i;
}

static void test_folder(void)
{
    static int list[NODES_MAX], all[NODES_MAX];
    const folders_t f = make_folders();
    const int total = play_order(0, all, 0);
    int n = play_order(f.album, list, 0);
    CHECK(n == 6);
    new_player();
    // The whole folder with those below it and nothing of its neighbours. Playing again begins it again
    touch_folder(f.album);
    CHECK_HEARD(list, n, 0, PLAYER_FOLDER_END);
    CHECK_HEARD(list, n, 0, PLAYER_FOLDER_END);
    idle();
    CHECK(s_mounts == 0);
    CHECK_HEARD(list, n, 0, PLAYER_FOLDER_END);
    // Behind the last title there is nothing, in front of it is the last but one
    player_step(1);
    CHECK_HEARD(list, 0, 0, PLAYER_FOLDER_END);
    player_step(-1);
    CHECK_HEARD(list, n, n - 2, PLAYER_FOLDER_END);
    // At the first title, previous begins it again. Several keys at once end at the borders
    touch_folder(f.album);
    CHECK(begin_title() == title_of(f.first));
    player_step(-1);
    CHECK(begin_title() == title_of(f.first));
    for (int i = 0; i < 3; i++)
        player_step(-1);
    CHECK(begin_title() == title_of(f.first));
    for (int i = 0; i < n - 1; i++)
        player_step(1);
    CHECK(begin_title() == title_of(list[n - 1]));
    player_step(1);
    CHECK(begin_title() == -1 && status().message == PLAYER_FOLDER_END);
    CHECK(begin_title() == title_of(f.first));
    for (int i = 0; i < 20; i++)
        player_step(1);
    CHECK(begin_title() == -1 && status().message == PLAYER_FOLDER_END);
    // "Album" is only the beginning of "Album 2". A folder inside of another one ends as well
    const int others[] = { f.second, f.disc };
    for (int i = 0; i < 2; i++)
    {
        n = play_order(others[i], list, 0);
        touch_folder(others[i]);
        CHECK_HEARD(list, n, 0, PLAYER_FOLDER_END);
        touch_folder(others[i]);
        CHECK(begin_title() == title_of(list[0]));
        player_step(-1);
        CHECK_HEARD(list, n, 0, PLAYER_FOLDER_END);
    }
    // A title that is picked ends the restriction
    touch_folder(f.album);
    begin_title();
    touch(f.first);
    player_browse(false);
    CHECK_HEARD(all, total, position_of(all, f.first), PLAYER_END);
}

// The random order lifts the restriction, also if it is switched off again before the player notices.
static void test_folder_shuffled(void)
{
    static int all[NODES_MAX];
    const folders_t f = make_folders();
    const int total = play_order(0, all, 0), first = position_of(all, f.first);
    new_player();
    for (int noticed = 0; noticed < 2; noticed++)
    {
        player_shuffle(true);
        touch_folder(f.album);
        CHECK(begin_title() == title_of(f.first));
        player_shuffle(true);
        if (noticed)
            begin_title();
        player_shuffle(false);
        touch(f.first);
        player_browse(false);
        CHECK_HEARD(all, total, first, PLAYER_END);
    }
    // In the random order, every title of the card follows once
    touch_folder(f.album);
    CHECK(begin_title() == title_of(f.first));
    player_shuffle(true);
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END);
    evaluate_log();
    CHECK(s_heard_count == s_titles, "%d von %d Titeln", s_heard_count, s_titles);
    // The folder is picked and the random order switched on before the player gets to it
    player_shuffle(false);
    touch_folder(f.album);
    player_shuffle(true);
    player_shuffle(false);
    CHECK_HEARD(all, total, first, PLAYER_END);
}

// A folder without music is reported and leaves everything as it was.
static void test_folder_empty(void)
{
    static int list[NODES_MAX];
    begin_tree();
    end_card();
    new_player();
    CHECK(play() && status().message == PLAYER_NO_TITLE);
    CHECK(!status().chosen);
    const folders_t f = make_folders();
    const int n = play_order(f.album, list, 0), folders[] = { f.empty, f.hollow, find_node("Bilder"), find_node("Ganz innen") };
    for (int chosen = 0; chosen < 2; chosen++)
    {
        for (int i = 0; i < 8; i++)
        {
            touch_folder(folders[i / 2]);
            // The player may look at the folder before it is to play, if the output is not ready yet
            if (i % 2)
                idle();
            CHECK_HEARD(list, 0, 0, PLAYER_NO_MUSIC);
            CHECK(status().chosen == chosen);
            idle();
            CHECK(s_mounts == 0);
        }
        if (chosen)
            break;
        CHECK(play() && status().message == PLAYER_NO_TITLE);
        touch_folder(f.album);
        CHECK(begin_title() == title_of(f.first));
    }
    // The previous title continues where it was, in its folder
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_FOLDER_END);
    evaluate_log();
    CHECK(s_heard[0].title == title_of(f.first) && s_heard[0].last == 199 && s_heard_count == n - 1, "%d Titel", s_heard_count);
}

// A new request arrives at every possible moment while the first title of a folder is being looked for. The next one continues.
static void test_folder_interrupted(void)
{
    static int list[NODES_MAX];
    const folders_t f = make_folders();
    const int n = play_order(f.album, list, 0);
    int stops = 0;
    new_player();
    for (int again = 0; again < 2; again++)
    {
        for (int asks = 0; asks < 40; asks++)
        {
            touch_folder(f.album);
            if (again)
                CHECK_HEARD(list, n, 0, PLAYER_FOLDER_END);
            s_stop_asks = asks;
            s_logged = s_waiting = 0;
            const bool ended = play();
            s_stop_asks = NEVER;
            CHECK(!ended);
            if (s_logged > 0)
                break;
            stops++;
            if (asks % 2)
                idle();
            CHECK_HEARD(list, n, 0, PLAYER_FOLDER_END);
        }
    }
    CHECK(stops > 4);
    printf("  %d Unterbrechungen der Suche\n", stops);
}

// ===================================================================
// Which title of how many
// ===================================================================

// The place that is calculated is the one that results from going through the whole pass.
static void test_position(void)
{
    int known = 0;
    for (int i = 0; i < 500; i++)
    {
        const int titles = 1 + rand() % 40, far = 1000;
        shuffle_begin(esp_random(), titles, rand() % 2);
        for (int k = 0; k < 60; k++)
        {
            shuffle_place_t to;
            int left, number = 0, all = 0;
            const int dir = rand() % 3 ? 1 : -1;
            if (shuffle_current() == SHUFFLE_UNKNOWN)
            {
                CHECK(!shuffle_position(&number, &all));
                shuffle_set_number(rand() % 10 ? rand() % titles : SHUFFLE_LOST);
            }
            else if (rand() % 4 == 0)
            {
                shuffle_pick();
            }
            else if (shuffle_look(dir, &to, &left) != SHUFFLE_NONE)
            {
                shuffle_go(to);
            }
            const int current = shuffle_current();
            const bool ok = shuffle_position(&number, &all);
            CHECK(ok == (current != SHUFFLE_NONE && current != SHUFFLE_UNKNOWN && current != SHUFFLE_LOST));
            if (!ok)
                continue;
            shuffle_look(-far, &to, &left);
            const int before = far + left;
            shuffle_look(far, &to, &left);
            const int behind = far - left;
            CHECK(number == before + 1 && all == before + 1 + behind, "%d von %d statt %d von %d", number, all, before + 1, before + 1 + behind);
            known++;
        }
    }
    shuffle_begin(1, 0, true);
    int number, all;
    CHECK(!shuffle_position(&number, &all));
    CHECK(known > 10000);
}

static bool s_known_place[NODES_MAX]; ///< titles whose place has been shown
static int s_in_pass;                 ///< titles in the pass of the random order, 0 for the order of the names
static int s_last_title, s_nth;       ///< title that was playing at the previous transfer, and which one of the pass it is
static int s_gaps_between;            ///< gaps up to the latest transfer. The search behind the last title does not count, nothing follows it

// Compares the place with the card whenever it is known. The titles must have different names.
static void place_hook(void)
{
    static int list[NODES_MAX];
    const player_status_t st = status();
    const size_t len = strlen(st.tags.title);
    int node = 1;
    s_gaps_between = s_gaps;
    while (node < s_node_count && (s_nodes[node].e.folder || strncmp(s_nodes[node].e.name, st.tags.title, len) != 0 || s_nodes[node].e.name[len] != '.'))
        node++;
    CHECK(node < s_node_count, "'%s'", st.tags.title);
    if (node != s_last_title)
        s_nth++;
    s_last_title = node;
    if (st.number == 0)
    {
        CHECK(st.titles == 0);
        return;
    }
    int number = s_nth, titles = s_in_pass;
    if (!s_in_pass)
    {
        const int n = children(s_nodes[node].parent, list);
        number = titles = 0;
        for (int i = 0; i < n; i++)
        {
            titles += !s_nodes[list[i]].e.folder;
            if (list[i] == node)
                number = titles;
        }
    }
    CHECK(st.number == number && st.titles == titles, "'%s': %d von %d statt %d von %d", st.tags.title, st.number, st.titles, number, titles);
    s_known_place[node] = true;
}

static void begin_places(int in_pass)
{
    memset(s_known_place, 0, sizeof s_known_place);
    s_in_pass = in_pass;
    s_last_title = s_nth = 0;
    s_logged = s_waiting = 0;
    s_hook = place_hook;
}

// Plays to the end as fast as the sound is heard. The place of every title must have been shown, without a gap in the sound.
static void check_places(const int *list, int n, int in_pass, player_message_t message, int line)
{
    begin_places(in_pass);
    s_real_time = true;
    s_sector_us = 1000;
    s_filled = false;
    s_gaps = 0;
    s_heard_until = s_time_us;
    CHECK(play() && status().message == message, "Zeile %d: %d", line, status().message);
    s_hook = NULL;
    s_real_time = false;
    s_sector_us = 400;
    for (int i = 0; i < n; i++)
        CHECK(s_known_place[list[i]], "Zeile %d: '%s' ohne Zählung", line, s_nodes[list[i]].e.name);
    CHECK(s_gaps_between == 0, "Zeile %d: %d Lücken", line, s_gaps_between);
}

#define CHECK_PLACES(list, n, in_pass, message) check_places(list, n, in_pass, message, __LINE__)

// A folder with many titles, a small one and one with another folder in it. Every name exists only once.
static void make_counted_card(int *full, int *few, int *nested)
{
    char name[64];
    begin_tree();
    *full = add_folder(0, "Voll");
    *few = add_folder(0, "Wenige");
    *nested = add_folder(0, "Mit Fach");
    for (int i = 0; i < 300; i++)
    {
        snprintf(name, sizeof name, i % 3 ? "Text %d.txt" : "Voll %d.mp3", i + 1);
        if (i % 3)
            add_other(*full, name, false, 0);
        else
            add_title(*full, name, 250);
        snprintf(name, sizeof name, "Bild %d.jpg", i + 1);
        add_other(*full, name, false, 0);
        if (i % 40 == 0)
        {
            snprintf(name, sizeof name, "Fach %d", i);
            add_folder(*full, name);
        }
    }
    for (int i = 0; i < 3; i++)
    {
        snprintf(name, sizeof name, "Wenig %d.mp3", i + 1);
        add_title(*few, name, 250);
        snprintf(name, sizeof name, "Außen %d.mp3", i + 1);
        add_title(*nested, name, 250);
    }
    add_other(*few, "Versteckt.mp3", false, AM_HID);
    add_title(add_folder(*nested, "Innen"), "Im Fach.mp3", 250);
    end_card();
}

static void test_count(void)
{
    static int list[NODES_MAX];
    int full, few, nested;
    make_counted_card(&full, &few, &nested);
    new_player();
    // The end of a folder shows the number of its titles, unless a folder in it has contributed as well
    const int folders[] = { few, nested, full };
    for (int i = 0; i < 3; i++)
    {
        const int n = play_order(folders[i], list, 0), shown = i == 1 ? 0 : n;
        touch_folder(folders[i]);
        CHECK_PLACES(list, n, 0, PLAYER_FOLDER_END);
        CHECK(status().number == 0 && status().titles == shown, "%d von %d", status().number, status().titles);
        player_step(1);
        CHECK(play() && status().number == 0 && status().titles == shown, "%d von %d", status().number, status().titles);
        idle();
        CHECK(status().titles == shown);
    }
    // In the random order, the place in the pass over the whole card, whether the number of titles is known or not
    const int n = play_order(0, list, 0);
    for (int counted = 0; counted < 2; counted++)
    {
        new_player();
        make_counted_card(&full, &few, &nested);
        s_known_titles = counted ? n : 0;
        player_shuffle(true);
        touch(find_node("Wenig 2.mp3"));
        player_browse(false);
        CHECK_PLACES(list, n, n, PLAYER_END);
        CHECK(s_nth == n);
    }
    player_shuffle(false);
}

// Stops once the place of the title is known.
static void known_hook(void)
{
    if (status().number > 0)
        s_stop = true;
}

static player_status_t play_until_known(void)
{
    s_hook = known_hook;
    CHECK(!play());
    s_hook = NULL;
    return status();
}

// The place stays while the title is paused. It is never shown for the other order.
static void test_count_switched(void)
{
    static int list[NODES_MAX];
    int full, few, nested;
    make_counted_card(&full, &few, &nested);
    const int n = play_order(0, list, 0);
    new_player();
    player_shuffle(false);
    touch(find_node("Wenig 2.mp3"));
    player_browse(false);
    CHECK(status().number == 0);
    player_status_t st = play_until_known();
    CHECK(st.number == 2 && st.titles == 3, "%d von %d", st.number, st.titles);
    idle();
    CHECK(s_mounts == 0 && status().number == 2 && status().titles == 3);
    for (int i = 0; i < 2; i++)
    {
        player_shuffle(true);
        CHECK(status().number == 0 && status().titles == 0);
        player_shuffle(false);
        CHECK(status().number == 2 && status().titles == 3);
        player_shuffle(true);
        st = play_until_known();
        CHECK(st.number == 1 && st.titles == n, "%d von %d", st.number, st.titles);
        if (i)
            idle();
        player_shuffle(false);
        CHECK(status().number == 0 && status().titles == 0);
        st = play_until_known();
        CHECK(st.number == 2 && st.titles == 3, "%d von %d", st.number, st.titles);
    }
    // Another card with the same title: the count begins again
    begin_tree();
    add_title(add_folder(0, "Wenige"), "Wenig 2.mp3", 250);
    end_card();
    st = play_until_known();
    CHECK(st.number == 1 && st.titles == 1, "%d von %d", st.number, st.titles);
    idle();
}

// ===================================================================
// Jumps
// ===================================================================

#define VARYING_FRAMES 3000 ///< frames of the file with a varying data rate, not counting the one with the overview

// Writes frames with 128 kbit/s in the first half and 320 kbit/s in the second one, behind one with an overview. Returns the size and in at[] the position of every frame.
static size_t make_varying(uint8_t *dst, int at[VARYING_FRAMES + 1], int flags, bool broken)
{
    uint8_t *p = dst + FRAME_SIZE;
    make_sound(dst, 1, 1);
    for (int i = 0; i < VARYING_FRAMES; i++)
    {
        const bool high = i >= VARYING_FRAMES / 2;
        const int size = high ? 1044 : FRAME_SIZE;
        at[i] = (int)(p - dst);
        memset(p, 0x11, (size_t)size);
        p[0] = 0xFF;
        p[1] = 0xFB;
        p[2] = high ? 0xE0 : 0x90;
        p[3] = 0;
        p += size;
    }
    const size_t n = (size_t)(p - dst);
    at[VARYING_FRAMES] = (int)n;
    uint8_t *o = dst + 36;
    memcpy(o, "Xing", 4);
    put_size(o + 4, (size_t)flags, 8);
    o += 8;
    if (flags & 1)
    {
        put_size(o, VARYING_FRAMES, 8);
        o += 4;
    }
    if (flags & 2)
    {
        put_size(o, n, 8);
        o += 4;
    }
    for (int i = 0; (flags & 4) && i < 100; i++)
        o[i] = broken ? (uint8_t)(i == 50 ? 0 : i) : (uint8_t)((uint64_t)at[VARYING_FRAMES * i / 100] * 256 / n);
    return n;
}

// Compares the place in the file with the frame that is played at this moment.
static void test_locate(void)
{
    static uint8_t file[3000000];
    static int at[VARYING_FRAMES + 1];
    static FATFS fs;
    static _Alignas(4) uint8_t buf[TAGS_BUFFER_SIZE];
    begin_card();
    put("/fest.mp3", file, make_sound(file, 1, 2000));
    put("/tabelle.mp3", file, make_varying(file, at, 7, false));
    put("/ohne.mp3", file, make_varying(file, at, 1, false));
    put("/falsch.mp3", file, make_varying(file, at, 7, true));
    end_card();
    CHECK(f_mount(&fs, "", 1) == FR_OK);

    static const struct
    {
        const char *path;
        int frames; ///< expected number of frames
        int off;    ///< bytes by which the place may be wrong, -1 for the average over the whole file
    } files[] = { { "/fest.mp3", 2000, 1 }, { "/tabelle.mp3", VARYING_FRAMES, 2 * 1044 + 3000000 / 256 }, { "/ohne.mp3", VARYING_FRAMES, -1 }, { "/falsch.mp3", VARYING_FRAMES, -1 } };

    for (size_t k = 0; k < sizeof files / sizeof *files; k++)
    {
        FIL f;
        uint32_t length;
        CHECK(f_open(&f, files[k].path, FA_READ) == FR_OK);
        CHECK(tags_length(&f, 0, buf, &length) == FR_OK && abs((int)length - (int)(k ? files[k].frames * 1152LL * 1000 / 44100 : files[k].frames * FRAME_SIZE / 16)) <= 1, "%s: %u ms", files[k].path, (unsigned)length);
        const int size = (int)f_size(&f);
        FSIZE_t before = 0;
        for (uint32_t ms = 0; ms <= length + 5000; ms += 97)
        {
            FSIZE_t pos, frame = 0;
            bool found;
            const uint32_t t = ms < length ? ms : length;
            CHECK(tags_locate(&f, 0, buf, ms, length, &pos) == FR_OK && pos <= f_size(&f) && pos >= before);
            before = pos;
            const double exact = (double)t / length * files[k].frames;
            const double place = files[k].off < 0 ? (double)size * t / length : k == 0 ? exact * FRAME_SIZE
                                                                                       : at[(int)exact];
            CHECK(fabs((double)pos - place) <= (files[k].off < 0 ? 1 : files[k].off), "%s bei %u ms: %d statt %.0f", files[k].path, (unsigned)ms, (int)pos, place);
            CHECK(tags_find_sound(&f, pos, buf, &frame, &found) == FR_OK && (!found || (frame >= pos && frame - pos <= 1044)) && (found || size - (int)pos <= 2 * 1044));
        }
        f_close(&f);
    }
    f_mount(NULL, "", 0);
}

static int s_jump = -1;     ///< moment to which jump_hook() moves the title, -1 for none
static int s_jump_at;       ///< transfer at which it does so
static int s_jump_stops_at; ///< transfer at which the new request follows
static bool s_jump_done;

static void jump_hook(void)
{
    if (!s_jump_done && s_sends >= s_jump_at)
    {
        CHECK(player_seek(s_jump));
        s_jump_done = true;
    }
    // The new time stays while the old sound goes on
    CHECK(!s_jump_done || status().seconds == s_jump, "%d", status().seconds);
    if (s_sends >= s_jump_stops_at)
        s_stop = true;
}

// Plays, jumps at a transfer and lets the new request follow some transfers later.
static void play_and_jump(int seconds, int at, int later)
{
    s_jump = seconds;
    s_jump_at = at;
    s_jump_stops_at = at + later;
    s_jump_done = false;
    s_sends = 0;
    s_hook = jump_hook;
    CHECK(!play());
    s_hook = NULL;
}

// Returns the frame at a moment. The frames of the test are all a little shorter than those with 128 kbit/s on average.
static int frame_at(int seconds)
{
    return seconds * (128000 / 8) / FRAME_SIZE;
}

static void time_hook(void)
{
    if (s_sends == s_hook_at)
        s_stop = true;
}

static void test_seek(void)
{
    begin_tree();
    const int one = add_title(0, "Lang.mp3", 2000);
    const int two = add_title(0, "Nach dem langen.mp3", 60);
    end_card();
    const int length = 2000 * FRAME_SIZE / (128000 / 8), moments[] = { 0, 1, 20, 40, length - 1, length };
    new_player();
    touch(one);
    player_browse(false);
    for (size_t i = 0; i < sizeof moments / sizeof *moments; i++)
    {
        for (int kind = 0; kind < 4; kind++)
        {
            const int to = moments[i];
            touch(one);
            player_browse(false);
            s_logged = s_waiting = 0;
            // While it plays, right at the beginning and later, at once and after a moment. Then while it is paused
            play_and_jump(kind == 3 ? 5 : to, kind == 1 ? 1 : 200, kind == 2 ? 25 : 0);
            if (kind == 3)
            {
                idle();
                CHECK(s_mounts == 0 && player_seek(33) && player_seek(to) && status().seconds == to);
                idle();
                CHECK(s_mounts == 0 && status().seconds == to && status().length == length);
            }
            const size_t before = s_logged - s_waiting;
            CHECK(play() && status().message == PLAYER_END);
            // From the jump on, nothing else is heard than the title from this place on and the next one
            memmove(s_log, s_log + before, s_logged - before);
            s_logged -= before;
            evaluate_log();
            const heard_t *h = s_heard;
            const bool rest = frame_at(to) < 1998;
            CHECK(!rest || (h->title == s_nodes[one].title && h->first >= frame_at(to) && h->first <= frame_at(to) + 2 && h->last == 1999), "Sprung zu %d, Art %d: Titel %d, Rahmen %d bis %d", to, kind, h->title, h->first, h->last);
            CHECK(to > 0 || h->first == 0);
            h += rest;
            CHECK(s_heard_count == rest + 1 && h->title == s_nodes[two].title && h->first == 0 && h->last == 59, "Sprung zu %d, Art %d: %d Teile", to, kind, s_heard_count);
            idle();
        }
    }
    // The time goes on from the new place and never beyond the end
    touch(one);
    player_browse(false);
    play_and_jump(30, 100, 0);
    s_sends = 0;
    s_hook_at = 400;
    s_hook = time_hook;
    CHECK(!play());
    s_hook = NULL;
    const int expected = 30 + (int)(s_pcm / 44100);
    CHECK(s_pcm > 3 * 44100 && abs(status().seconds - expected) <= 1, "%d statt %d", status().seconds, expected);
    idle();
}

// A moment belongs to the title that was shown. Another title always starts at its beginning.
static void leave_hook(void)
{
    player_seek(1);
}

static void test_seek_and_leave(void)
{
    begin_tree();
    const int one = add_title(0, "A.mp3", 200), two = add_title(0, "B.mp3", 200), three = add_title(0, "C.mp3", 200);
    end_card();
    const int list[] = { one, two, three };
    new_player();
    for (int step = -1; step <= 1; step++)
    {
        touch(two);
        player_browse(false);
        play_and_jump(3, 60, 0);
        player_step(step);
        CHECK(step == 0 || !player_seek(2));
        if (step == 0)
            touch(three);
        player_browse(false);
        CHECK_HEARD(list, 3, step < 0 ? 0 : 2, PLAYER_END);
        idle();
    }
    // Back at the first title begins it again
    touch(one);
    player_browse(false);
    play_and_jump(3, 60, 0);
    player_step(-1);
    CHECK_HEARD(list, 3, 0, PLAYER_END);
    // The same while paused
    touch(one);
    player_browse(false);
    idle();
    CHECK(player_seek(3));
    player_step(-1);
    idle();
    CHECK(status().seconds == 0);
    CHECK_HEARD(list, 3, 0, PLAYER_END);
    // While the next title is looked for and loaded, a jump leads nowhere or is dropped with the previous title
    touch(one);
    player_browse(false);
    idle();
    s_read_hook = leave_hook;
    s_logged = s_waiting = 0;
    player_step(1);
    idle();
    CHECK(status().seconds == 0 && strcmp(status().tags.title, "B") == 0);
    s_read_hook = NULL;
    CHECK_HEARD(list, 3, 1, PLAYER_END);
    idle();
}

static int s_drains;

static void drain_hook(void)
{
    if (s_drains++ == 0)
        CHECK(player_seek(1));
}

static void drain_stop_hook(void)
{
    drain_hook();
    s_stop = true;
}

// The finger reaches the bar while the end of the last title is still playing: this title goes on, nothing begins again.
static void test_seek_at_end(void)
{
    begin_tree();
    const int album = add_folder(0, "Album");
    add_title(album, "A.mp3", 200);
    add_title(album, "B.mp3", 200);
    add_title(0, "Z.mp3", 200);
    end_card();
    static int list[NODES_MAX];
    for (int kind = 0; kind < 3; kind++)
    {
        for (int stop = 0; stop < 2; stop++)
        {
            new_player();
            player_shuffle(kind == 2);
            const int n = play_order(kind == 0 ? album : 0, list, 0);
            if (kind == 0)
                touch_folder(album);
            else
                touch(list[n - 1]);
            player_browse(false);
            s_logged = s_waiting = 0;
            s_drains = 0;
            s_drain_hook = stop ? drain_stop_hook : drain_hook;
            const bool ended = play();
            s_drain_hook = NULL;
            CHECK(ended == !stop);
            if (stop)
                CHECK(s_drains == 1 && play());
            CHECK(status().message == (kind == 0 ? PLAYER_FOLDER_END : PLAYER_END), "%d", status().message);
            evaluate_log();
            const heard_t *h = &s_heard[s_heard_count - 1];
            CHECK(s_heard_count >= 2 && h->title == h[-1].title && h[-1].first == 0 && h->first > 0 && h->first <= frame_at(1) + 2, "Art %d: Titel %d nach %d, ab Rahmen %d", kind, h->title, h[-1].title, h->first);
            idle();
        }
    }
    player_shuffle(false);
}

// Without a known length, before anything has been chosen and at a damaged place.
static void test_seek_refused(void)
{
    static uint8_t file[60 * FRAME_SIZE];
    static const uint8_t damaged[] = { 0xFF, 0xFB, 0x90, 0x00, 'T', 0, 1, 1, 0 };
    begin_tree();
    const int one = add_title(0, "Lang.mp3", 600);
    const int short_one = add_title(0, "Sehr kurz.mp3", 30);
    const int odd = add(0, "Unbekannt.mp3", false);
    make_sound(file, 77, 60);
    memcpy(file + 36, "Xing\0\0\0\0", 8);
    put("/Unbekannt.mp3", file, sizeof file);
    end_card();
    new_player();
    const int without[] = { odd, short_one };
    for (int i = 0; i < 2; i++)
    {
        touch(without[i]);
        player_browse(false);
        idle();
        CHECK(status().length == 0 && !player_seek(0) && status().seconds == 0);
        s_logged = s_waiting = 0;
        CHECK(play() && status().message == PLAYER_END);
    }
    // The title is left out if the card cannot be read at the new place
    touch(one);
    player_browse(false);
    play_and_jump(256 * FRAME_PCM / 44100, 20, 0);
    s_bad_first = s_bad_last = find_sector(damaged, sizeof damaged);
    s_bad_first -= 40;
    s_bad_last += 3;
    s_logged = s_waiting = 0;
    CHECK(play() && status().message == PLAYER_END, "%d", status().message);
    evaluate_log();
    CHECK(s_heard_count == 2 && s_heard[0].title == s_nodes[short_one].title && s_heard[0].first == 0, "%d", s_heard_count);
    s_bad_first = s_bad_last = 0;
    idle();
}

// Random keys at random times, with the card being pulled now and then. Afterwards everything has to work as before.
static uint8_t *s_keep;

static void random_key(void)
{
    switch (rand() % 16)
    {
    case 0: player_browse(true); break;
    case 1: player_browse(false); break;
    case 2:
    case 3: player_turn(rand() % 2 ? 1 : -1); break;
    case 4: player_leave_folder(); break;
    case 5:
    case 6:
    case 7:
        if (player_pick(rand() % PLAYER_ROWS))
            s_stop = true;
        break;
    case 8:
        player_step(rand() % 2 ? 1 : -1);
        s_stop = true;
        break;
    case 9: s_stop = true; break;
    case 10:
        if (rand() % 4 == 0)
            s_reads_left = rand() % 40;
        break;
    case 11: player_shuffle(rand() % 2); break;
    case 12:
        if (player_pick_folder(rand() % PLAYER_ROWS))
        {
            player_shuffle(false);
            s_stop = true;
        }
        break;
    case 13:
        if (player_seek(rand() % (status().length + 1)) && rand() % 2)
            s_stop = true;
        break;
    default:
        s_disk = s_keep;
        s_reads_left = NEVER;
        break;
    }
}

static void random_hook(void)
{
    if (rand() % 20 == 0)
        random_key();
}

static void test_random(void)
{
    int ends[PLAYER_NO_MEMORY + 1] = { 0 };
    make_card(60);
    s_keep = s_disk;
    new_player();
    for (int i = 0; i < 20000; i++)
    {
        random_key();
        s_hook = s_drain_hook = random_hook;
        s_stop_asks = rand() % 3 ? NEVER : rand() % 300;
        if (rand() % 2)
        {
            if (play())
                ends[status().message]++;
        }
        s_stop_asks = NEVER;
        if (rand() % 2)
            idle();
        s_logged = s_waiting = 0;
        s_time_us += rand() % 3000000;
    }
    s_hook = s_drain_hook = NULL;
    s_disk = s_keep;
    s_reads_left = NEVER;
    s_time_us += 3000000;
    idle();
    touch(find_node("Titel 2.mp3"));
    player_browse(true);
    idle();
    CHECK_LIST(0);
    player_browse(false);
    CHECK(play() && status().message == PLAYER_END);
    evaluate_log();
    CHECK(s_heard[0].title == s_nodes[find_node("Titel 2.mp3")].title);
    idle();
    CHECK(s_mounts == 0);
    printf("  20000 zufällige Bedienfolgen, beendet mit Kartenende %d, ohne Karte %d, nicht lesbar %d, Titel fehlt %d\n", ends[PLAYER_END], ends[PLAYER_NO_CARD], ends[PLAYER_UNREADABLE], ends[PLAYER_NO_TITLE]);
}

int main(int argc, char **argv)
{
    static const struct
    {
        const char *name;
        void (*run)(void);
    } tests[] = {
        { "Sortierung", test_order },
        { "Texte übernehmen", test_copy },
        { "Titelangaben", test_tags },
        { "Lange Titelangaben", test_long_tags },
        { "Besondere Titelangaben", test_special_tags },
        { "ID3v1", test_old_tags },
        { "Dateinamen", test_names },
        { "Beschädigte Titelangaben", test_damaged_tags },
        { "Dateien ohne Ton", test_no_sound },
        { "Länge der Titel", test_length },
        { "Rundgang über die Karte", test_tour },
        { "Reihenfolge über Ordner hinweg", test_walk },
        { "Liste", test_list },
        { "Zeilen der Liste", test_rows },
        { "Kyrillische Namen", test_cyrillic },
        { "Ganze Karte spielen", test_order_of_titles },
        { "Vor und zurück", test_steps },
        { "Nicht spielbare Titel", test_unplayable },
        { "Anhalten und fortsetzen", test_pause },
        { "Liste während der Wiedergabe", test_list_while_playing },
        { "Ganzer Ordner", test_folder },
        { "Ganzer Ordner und Zufall", test_folder_shuffled },
        { "Ordner ohne Musik", test_folder_empty },
        { "Ordner und neue Wünsche", test_folder_interrupted },
        { "Stelle im Zufallsdurchgang", test_position },
        { "Titel zählen", test_count },
        { "Titel zählen und umschalten", test_count_switched },
        { "Stelle in der Datei", test_locate },
        { "Springen im Titel", test_seek },
        { "Springen und Titelwechsel", test_seek_and_leave },
        { "Springen am Ende", test_seek_at_end },
        { "Springen ohne Ziel", test_seek_refused },
        { "Karte herausziehen", test_pulled },
        { "Keine Karte", test_no_card },
        { "Zufallsreihenfolge", test_shuffle },
        { "Ganze Karte zufällig", test_shuffled_card },
        { "Zufällig vor und zurück", test_shuffled_steps },
        { "Reihenfolge umschalten", test_switching },
        { "Nicht spielbare Titel zufällig", test_shuffled_unplayable },
        { "Zufällig ohne Lücken", test_shuffled_gaps },
        { "Andere Karte zufällig", test_shuffled_other_card },
        { "Andere Karte", test_other_card },
        { "Defekte Stellen", test_bad_sectors },
        { "Speicher fehlt", test_memory },
        { "Zufällige Bedienung", test_random },
    };

    if (argc < 2)
    {
        for (size_t i = 0; i < sizeof tests / sizeof *tests; i++)
            printf("%s\n", tests[i].name);
        return 0;
    }
    if (argc > 2)
        s_buffer = strtoul(argv[2], NULL, 10);
    srand(1);
    player_init(wake);
    for (size_t i = 0; i < sizeof tests / sizeof *tests; i++)
    {
        if (strcmp(tests[i].name, argv[1]) == 0)
            tests[i].run();
    }
    free(s_disk);
    free(s_log);
    printf("  %d Prüfungen, %d Fehler\n", s_checks, s_failed);
    return s_failed > 0;
}
