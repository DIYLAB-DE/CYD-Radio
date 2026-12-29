// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdint.h>
#include <string.h>

#include "tags.h"
#include "utf8.h"

#define HEADER_SIZE   10            ///< header of the ID3v2 information, also size of its footer and of a frame header from version 2.3 on
#define TEXT_MAX      258           ///< bytes read from a text, enough for TAGS_TITLE_SIZE in UTF-16
#define FRAMES_MAX    200           ///< frames looked at per file, damaged information cannot hold up the radio
#define UNSYNC_MAX    4096          ///< longest frame that is skipped byte by byte, longer ones end the search
#define SEARCH_MAX    (1024 * 1024) ///< tags_find_sound() gives up after this many bytes
#define ID3V1_SIZE    128           ///< size of the ID3v1 information at the end of the file
#define SEPARATOR     " - "         ///< separates performer, number and title in the name of a file
#define NUMBER_DIGITS 3             ///< longest number of a title, a longer one belongs to the name
#define OVERVIEW_SIZE 160           ///< bytes at the beginning of the first frame that can contain an overview of the sound
#define VBRI_START    36            ///< position of a VBRI overview in the first frame
#define FRAME_MIN     24            ///< length of the shortest MP3 frame

// Flags in the header of the ID3v2 information
#define FLAG_UNSYNC   0x80 ///< a zero byte has been inserted behind every 0xFF
#define FLAG_EXTENDED 0x40 ///< a further header follows, in version 2.2: compressed
#define FLAG_FOOTER   0x10 ///< a footer follows

// Flags of a Xing overview: what it contains, in this order
#define OVERVIEW_FRAMES 0x01 ///< number of frames
#define OVERVIEW_BYTES  0x02 ///< number of bytes
#define OVERVIEW_TABLE  0x04 ///< position of every percent of the time in 1/256 of the bytes
#define TABLE_SIZE      100  ///< entries of this table

// ===================================================================
// Reading
// ===================================================================

/**
 * @brief Position in the ID3v2 information of a file
 */
typedef struct
{
    FIL *f;        ///< file
    FSIZE_t end;   ///< end of the information
    int version;   ///< 2 to 4
    bool unsync;   ///< zero bytes behind 0xFF are left out while reading, sizes do not count them
    bool all;      ///< every text contains such zero bytes, sizes count them
    bool last_ff;  ///< the last byte read was 0xFF
    FRESULT error; ///< first error of the card
} reader_t;

/**
 * @brief Header of a frame, a part of the information
 */
typedef struct
{
    char id[5];    ///< name
    uint32_t size; ///< bytes that follow
    int skip;      ///< bytes in front of the content, -1 if the content cannot be read
    bool unsync;   ///< zero bytes behind 0xFF have to be left out
} frame_t;

// Reads exactly n bytes. Returns false at the end of the information and after an error.
static bool get_plain(reader_t *r, uint8_t *dst, UINT n)
{
    UINT got = 0;
    if (r->error != FR_OK || f_tell(r->f) + n > r->end)
        return false;
    r->error = f_read(r->f, dst, n, &got);
    return r->error == FR_OK && got == n;
}

static bool get(reader_t *r, uint8_t *dst, UINT n)
{
    if (!r->unsync)
        return get_plain(r, dst, n);
    while (n > 0)
    {
        uint8_t b;
        if (!get_plain(r, &b, 1))
            return false;
        const bool inserted = r->last_ff && b == 0;
        r->last_ff = b == 0xFF;
        if (inserted)
            continue;
        *dst++ = b;
        n--;
    }
    return true;
}

static bool skip(reader_t *r, uint32_t n)
{
    uint8_t b;
    if (!r->unsync)
    {
        if (r->error != FR_OK || n > r->end - f_tell(r->f))
            return false;
        r->error = f_lseek(r->f, f_tell(r->f) + n);
        return r->error == FR_OK;
    }
    if (n > UNSYNC_MAX)
        return false;
    while (n > 0 && get(r, &b, 1))
        n--;
    return n == 0;
}

static uint32_t big_endian(const uint8_t *p, int n)
{
    uint32_t v = 0;
    while (n-- > 0)
        v = v << 8 | *p++;
    return v;
}

// Four bytes with 7 bits each. Returns false if one of them uses its highest bit.
static bool seven_bits(const uint8_t *p, uint32_t *v)
{
    *v = (uint32_t)p[0] << 21 | (uint32_t)p[1] << 14 | (uint32_t)p[2] << 7 | p[3];
    return ((p[0] | p[1] | p[2] | p[3]) & 0x80) == 0;
}

// ===================================================================
// Texts
// ===================================================================

static size_t remove_inserted(uint8_t *s, size_t n)
{
    size_t kept = 0;
    bool ff = false;
    for (size_t i = 0; i < n; i++)
    {
        const uint8_t b = s[i];
        if (!(ff && b == 0))
            s[kept++] = b;
        ff = b == 0xFF;
    }
    return kept;
}

static void from_utf16(char *dst, size_t size, const uint8_t *s, size_t n, bool big)
{
    size_t used = 0;
    if (n >= 2 && ((s[0] == 0xFE && s[1] == 0xFF) || (s[0] == 0xFF && s[1] == 0xFE)))
    {
        big = s[0] == 0xFE;
        s += 2;
        n -= 2;
    }
    uint32_t high = 0; // first half of a character that consists of two
    for (; n >= 2; s += 2, n -= 2)
    {
        uint32_t c = big ? (uint32_t)s[0] << 8 | s[1] : (uint32_t)s[1] << 8 | s[0];
        if (c == 0)
            break;
        if (c >= 0xD800 && c < 0xDC00)
        {
            high = c;
            continue;
        }
        if (c >= 0xDC00 && c < 0xE000)
        {
            if (!high)
                continue;
            c = 0x10000 + ((high - 0xD800) << 10) + (c - 0xDC00);
        }
        high = 0;
        const size_t put = utf8_put(dst + used, size - used, c);
        if (put == 0)
            break;
        used += put;
    }
    dst[used] = 0;
}

// Turns control characters into spaces and removes spaces at both ends.
static void tidy(char *s)
{
    size_t n = strlen(s), first = 0;
    for (size_t i = 0; i < n; i++)
    {
        if ((unsigned char)s[i] < ' ' || s[i] == 0x7F)
        {
            s[i] = ' ';
        }
    }
    while (n > 0 && s[n - 1] == ' ')
        n--;
    while (first < n && s[first] == ' ')
        first++;
    memmove(s, s + first, n - first);
    s[n - first] = 0;
}

// Decodes the content of a text frame: a byte with the encoding and the text. If there are several texts, the first one applies. buf has room for one more byte.
static void decode_text(char *dst, size_t size, uint8_t *buf, size_t n)
{
    if (n == 0)
        return;
    buf[n] = 0;
    const uint8_t encoding = buf[0];
    if (encoding == 1 || encoding == 2)
    {
        // Without a mark for the byte order, the zero byte of the first character reveals it
        from_utf16(dst, size, buf + 1, n - 1, encoding == 2 || (n > 2 && buf[1] == 0));
    }
    else
    {
        // Some programs leave the encoding out
        utf8_copy(dst, size, (const char *)buf + (encoding < ' '));
    }
    tidy(dst);
}

// ===================================================================
// ID3v2 in front of the sound
// ===================================================================

static bool is_id(const uint8_t *p, int n)
{
    for (int i = 0; i < n; i++)
    {
        if (!((p[i] >= 'A' && p[i] <= 'Z') || (p[i] >= '0' && p[i] <= '9')))
        {
            return false;
        }
    }
    return true;
}

// Returns whether a frame, the padding or the end of the information begins n bytes further on. Keeps the position.
static bool fits(reader_t *r, uint32_t n)
{
    const FSIZE_t here = f_tell(r->f);
    uint8_t id[4];
    if (n > r->end - here)
        return false;
    if (r->end - here - n < HEADER_SIZE)
        return true;
    bool ok = skip(r, n) && get_plain(r, id, sizeof id) && (is_id(id, sizeof id) || big_endian(id, sizeof id) == 0);
    if (r->error == FR_OK)
        r->error = f_lseek(r->f, here);
    return ok && r->error == FR_OK;
}

// Reads the header of the next frame. Returns false at the end of the frames.
static bool next_frame(reader_t *r, frame_t *fr)
{
    uint8_t h[HEADER_SIZE];
    const int id = r->version == 2 ? 3 : 4;
    if (!get(r, h, r->version == 2 ? 6 : HEADER_SIZE) || !is_id(h, id))
        return false;
    memcpy(fr->id, h, (size_t)id);
    fr->id[id] = 0;
    fr->skip = 0;
    fr->unsync = r->all;
    if (r->version == 2)
    {
        fr->size = big_endian(h + 3, 3);
        return true;
    }
    fr->size = big_endian(h + 4, 4);
    const uint8_t flags = h[9];
    if (r->version == 3)
    {
        fr->skip = flags & 0xC0 ? -1 : flags & 0x20 ? 1
                                                    : 0;
        return true;
    }
    // Some programs write the size of version 2.3 into version 2.4
    uint32_t size;
    if (seven_bits(h + 4, &size) && (size == fr->size || fits(r, size) || !fits(r, fr->size)))
        fr->size = size;
    fr->skip = flags & 0x0C ? -1 : (flags & 0x40 ? 1 : 0) + (flags & 0x01 ? 4 : 0);
    fr->unsync |= flags & 0x02;
    return true;
}

// Returns where the text of a frame belongs, NULL if it is not needed. The names of version 2.2 have three letters.
static char *destination(tags_t *t, const char *id, size_t *size)
{
    if (strcmp(id, "TIT2") == 0 || strcmp(id, "TT2") == 0)
    {
        *size = sizeof t->title;
        return t->title;
    }
    if (strcmp(id, "TPE1") == 0 || strcmp(id, "TP1") == 0)
    {
        *size = sizeof t->performer;
        return t->performer;
    }
    if (strcmp(id, "TALB") == 0 || strcmp(id, "TAL") == 0)
    {
        *size = sizeof t->album;
        return t->album;
    }
    return NULL;
}

static void read_frames(reader_t *r, tags_t *t)
{
    uint8_t buf[TEXT_MAX + 1];
    frame_t fr;
    for (int i = 0; i < FRAMES_MAX && !(t->title[0] && t->performer[0] && t->album[0]) && next_frame(r, &fr); i++)
    {
        size_t size = 0;
        char *dst = destination(t, fr.id, &size);
        if (dst && !dst[0] && fr.skip >= 0 && fr.size > (uint32_t)fr.skip)
        {
            const uint32_t length = fr.size - (uint32_t)fr.skip;
            const UINT n = length < TEXT_MAX ? length : TEXT_MAX;
            if (!skip(r, (uint32_t)fr.skip) || !get(r, buf, n))
                return;
            decode_text(dst, size, buf, fr.unsync ? remove_inserted(buf, n) : n);
            fr.size = length - n;
        }
        if (!skip(r, fr.size))
            return;
    }
}

static void skip_extended_header(reader_t *r)
{
    uint8_t h[4];
    uint32_t size;
    if (!get(r, h, sizeof h))
        return;
    if (r->version == 3)
        skip(r, big_endian(h, sizeof h));
    else if (seven_bits(h, &size) && size > sizeof h)
        skip(r, size - (uint32_t)sizeof h);
}

// Reads the information that begins at `start`. Returns its end, `start` if there is none or its length is wrong.
static FSIZE_t read_id3v2(FIL *f, FSIZE_t start, tags_t *t, FRESULT *error)
{
    uint8_t h[HEADER_SIZE];
    uint32_t size;
    reader_t r = { .f = f, .end = f_size(f) };
    *error = f_lseek(f, start);
    if (*error != FR_OK)
        return start;
    const bool header = get_plain(&r, h, sizeof h) && memcmp(h, "ID3", 3) == 0 && h[3] != 0xFF && seven_bits(h + 6, &size);
    *error = r.error;
    if (!header)
        return start;
    const FSIZE_t end = start + HEADER_SIZE + size;
    const uint8_t flags = h[5];
    const bool whole = end <= f_size(f);
    r.version = h[3];
    r.unsync = r.version < 4 && (flags & FLAG_UNSYNC);
    r.all = r.version == 4 && (flags & FLAG_UNSYNC);
    // The texts in front of the damage remain readable if the file ends early
    if (whole)
        r.end = end;
    if (r.version >= 2 && r.version <= 4 && !(r.version == 2 && (flags & FLAG_EXTENDED)))
    {
        if (r.version > 2 && (flags & FLAG_EXTENDED))
            skip_extended_header(&r);
        read_frames(&r, t);
    }
    *error = r.error;
    return whole ? end + (r.version == 4 && (flags & FLAG_FOOTER) ? HEADER_SIZE : 0) : start;
}

// ===================================================================
// ID3v1 at the end of the file
// ===================================================================

static void id3v1_text(char *dst, size_t size, const uint8_t *field)
{
    char s[31];
    if (dst[0])
        return;
    memcpy(s, field, sizeof s - 1);
    s[sizeof s - 1] = 0;
    utf8_copy(dst, size, s);
    tidy(dst);
}

static FRESULT read_id3v1(FIL *f, tags_t *t)
{
    uint8_t h[ID3V1_SIZE];
    UINT got = 0;
    if (f_size(f) < sizeof h)
        return FR_OK;
    FRESULT e = f_lseek(f, f_size(f) - sizeof h);
    if (e == FR_OK)
        e = f_read(f, h, sizeof h, &got);
    if (e != FR_OK || got != sizeof h || memcmp(h, "TAG", 3) != 0)
        return e;
    id3v1_text(t->title, sizeof t->title, h + 3);
    id3v1_text(t->performer, sizeof t->performer, h + 33);
    id3v1_text(t->album, sizeof t->album, h + 63);
    return FR_OK;
}

FRESULT tags_read(FIL *f, tags_t *t, FSIZE_t *end)
{
    FRESULT e;
    memset(t, 0, sizeof *t);
    *end = 0;
    // Some programs put new information in front of the old one
    for (int i = 0; i < 4; i++)
    {
        const FSIZE_t next = read_id3v2(f, *end, t, &e);
        if (e != FR_OK)
            return e;
        if (next == *end)
            break;
        *end = next;
    }
    return t->title[0] && t->performer[0] && t->album[0] ? FR_OK : read_id3v1(f, t);
}

// ===================================================================
// Name of the file
// ===================================================================

size_t tags_number(const char *name, int *digits)
{
    size_t n = strspn(name, "0123456789");
    *digits = 0;
    if (n == 0 || n > NUMBER_DIGITS)
        return 0;
    const size_t rest = n + strspn(name + n, " .-_)");
    // "3-2-1" and "10.000" are names. Something must separate the number, "2nd" is a name as well
    const bool number = rest > n && name[rest] && (strchr(" _)", name[rest - 1]) || strspn(name + rest, "0123456789") == 0);
    if (!number)
        return 0;
    *digits = (int)n;
    return rest;
}

void tags_complete(tags_t *t, const char *name)
{
    char s[TAGS_PERFORMER_SIZE + TAGS_TITLE_SIZE];
    int digits;
    if (t->title[0])
        return;
    utf8_copy(s, sizeof s, name);
    char *dot = strrchr(s, '.');
    if (dot && dot > s)
        *dot = 0;
    if (!strchr(s, ' '))
    {
        for (char *p = s; *p; p++)
        {
            if (*p == '_')
            {
                *p = ' ';
            }
        }
    }
    char *title = s + tags_number(s, &digits), *separator = strstr(title, SEPARATOR);
    if (separator && separator > title && separator[strlen(SEPARATOR)])
    {
        *separator = 0;
        if (!t->performer[0])
        {
            utf8_copy(t->performer, sizeof t->performer, title);
            tidy(t->performer);
        }
        title = separator + strlen(SEPARATOR);
        title += tags_number(title, &digits);
    }
    utf8_copy(t->title, sizeof t->title, title);
    tidy(t->title);
}

// ===================================================================
// Beginning of the sound
// ===================================================================

/**
 * @brief What the header of an MP3 frame says
 */
typedef struct
{
    uint32_t kbps;    ///< data rate in kbit/s
    uint32_t hz;      ///< sample rate
    uint32_t samples; ///< stereo pairs in the frame
    uint32_t length;  ///< bytes including the header
} mp3_header_t;

// Returns false if it is no frame the decoder can play.
static bool read_header(const uint8_t h[4], mp3_header_t *m)
{
    static const uint16_t rates[2][15] = {
        { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 }, // MPEG 1
        { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 }      // MPEG 2 and 2.5
    };
    static const uint16_t samples[] = { 44100, 48000, 32000 };
    const int version = h[1] >> 3 & 3, rate = h[2] >> 4, sample = h[2] >> 2 & 3; // version: 0 for MPEG 2.5, 2 for MPEG 2, 3 for MPEG 1
    if (h[0] != 0xFF || (h[1] & 0xE6) != 0xE2 || version == 1 || rate == 0 || rate == 15 || sample == 3)
        return false;
    m->kbps = rates[version != 3][rate];
    m->hz = samples[sample] >> (version == 3 ? 0 : version == 2 ? 1
                                                                : 2);
    m->samples = version == 3 ? 1152 : 576;
    m->length = m->samples / 8 * m->kbps * 1000 / m->hz + (h[2] >> 1 & 1);
    return true;
}

// Returns the length of the MP3 frame a header belongs to, 0 if it is none.
static uint32_t frame_length(const uint8_t h[4])
{
    mp3_header_t m;
    return read_header(h, &m) ? m.length : 0;
}

// Returns whether a frame begins at pos and is followed by another one of the same kind.
static FRESULT check_frame(FIL *f, FSIZE_t pos, bool *ok)
{
    uint8_t a[4], b[4];
    UINT got = 0;
    *ok = false;
    FRESULT e = f_lseek(f, pos);
    if (e == FR_OK)
        e = f_read(f, a, sizeof a, &got);
    const uint32_t length = e == FR_OK && got == sizeof a ? frame_length(a) : 0;
    if (length == 0 || pos + length + sizeof b > f_size(f))
        return e;
    e = f_lseek(f, pos + length);
    if (e == FR_OK)
        e = f_read(f, b, sizeof b, &got);
    // The version, the layer and the sample rate stay the same within a file
    *ok = e == FR_OK && got == sizeof b && frame_length(b) > 0 && ((a[1] ^ b[1]) & 0xFE) == 0 && ((a[2] ^ b[2]) & 0x0C) == 0;
    return e;
}

FRESULT tags_find_sound(FIL *f, FSIZE_t from, unsigned char *buf, FSIZE_t *sound, bool *found)
{
    bool ff = false; // the last byte of the previous block may be the first one of a frame
    FSIZE_t pos = from;
    *found = false;
    while (pos < f_size(f) && pos - from < SEARCH_MAX)
    {
        UINT n = 0;
        FRESULT e = f_lseek(f, pos);
        if (e == FR_OK)
            e = f_read(f, buf, TAGS_BUFFER_SIZE - pos % TAGS_BUFFER_SIZE, &n);
        if (e != FR_OK || n == 0)
            return e;
        for (UINT i = 0; i < n; i++)
        {
            const bool candidate = ff && (buf[i] & 0xE6) == 0xE2;
            ff = buf[i] == 0xFF;
            if (!candidate)
                continue;
            e = check_frame(f, pos + i - 1, found);
            if (e != FR_OK)
                return e;
            if (*found)
            {
                *sound = pos + i - 1;
                return FR_OK;
            }
        }
        pos += n;
    }
    return FR_OK;
}

// ===================================================================
// Length of the sound
// ===================================================================

/**
 * @brief What the first frame reveals about the whole sound
 */
typedef struct
{
    mp3_header_t header;  ///< its header
    uint32_t frames;      ///< number of frames, 0 if unknown
    uint32_t bytes;       ///< length of the sound in the file, 0 if unknown
    const uint8_t *table; ///< position of every percent of the time in 1/256 of the bytes, lies in the buffer. NULL if there is none that can be used
    bool varies;          ///< the data rate changes from frame to frame
} overview_t;

// Returns whether the positions rise as they should.
static bool rises(const uint8_t table[TABLE_SIZE])
{
    for (int i = 1; i < TABLE_SIZE; i++)
    {
        if (table[i] < table[i - 1])
        {
            return false;
        }
    }
    return table[TABLE_SIZE - 1] > 0;
}

// Reads the first frame. Encoders store the overview where otherwise the sound of this frame would be.
static FRESULT read_overview(FIL *f, FSIZE_t sound, uint8_t *buf, overview_t *o)
{
    UINT got = 0;
    memset(buf, 0, OVERVIEW_SIZE);
    memset(o, 0, sizeof *o);
    FRESULT e = f_lseek(f, sound);
    if (e == FR_OK)
        e = f_read(f, buf, OVERVIEW_SIZE, &got);
    if (e != FR_OK || !read_header(buf, &o->header))
        return e;
    const bool mono = buf[3] >> 6 == 3, checksum = !(buf[1] & 1);
    const int side = o->header.samples == 1152 ? (mono ? 17 : 32) : (mono ? 9 : 17); // bytes of the frame in front of its sound
    const uint8_t *p = buf + sizeof(uint32_t) + side;
    if (checksum && memcmp(p, "Xing", 4) != 0 && memcmp(p, "Info", 4) != 0)
        p += 2;
    if (memcmp(p, "Xing", 4) == 0 || memcmp(p, "Info", 4) == 0)
    {
        const uint8_t flags = p[7];
        o->varies = p[0] == 'X';
        p += 8;
        if (flags & OVERVIEW_FRAMES)
        {
            o->frames = big_endian(p, 4);
            p += 4;
        }
        if (flags & OVERVIEW_BYTES)
        {
            o->bytes = big_endian(p, 4);
            p += 4;
        }
        if ((flags & OVERVIEW_TABLE) && rises(p))
            o->table = p;
    }
    else if (memcmp(buf + VBRI_START, "VBRI", 4) == 0)
    {
        o->varies = true;
        o->frames = big_endian(buf + VBRI_START + 14, 4);
    }
    // More frames than the file has room for
    if (o->frames > (f_size(f) - sound) / FRAME_MIN)
        o->frames = 0;
    return FR_OK;
}

FRESULT tags_length(FIL *f, FSIZE_t sound, unsigned char *buf, uint32_t *ms)
{
    overview_t o;
    uint64_t length = 0;
    const FRESULT e = read_overview(f, sound, buf, &o);
    *ms = 0;
    if (e != FR_OK || o.header.hz == 0)
        return e;
    if (o.frames > 0)
        length = (uint64_t)o.frames * o.header.samples * 1000 / o.header.hz;
    else if (!o.varies)
        length = (uint64_t)(f_size(f) - sound) * 8 / o.header.kbps;
    if (length <= UINT32_MAX)
        *ms = (uint32_t)length;
    return FR_OK;
}

FRESULT tags_locate(FIL *f, FSIZE_t sound, unsigned char *buf, uint32_t ms, uint32_t length, FSIZE_t *pos)
{
    overview_t o;
    const FRESULT e = read_overview(f, sound, buf, &o);
    *pos = sound;
    if (e != FR_OK)
        return e;
    const FSIZE_t rest = f_size(f) - sound;
    const uint64_t bytes = o.bytes > 0 && o.bytes < rest ? o.bytes : rest;
    if (ms > length)
        ms = length;
    if (o.varies && o.table && ms < length)
    {
        // Between two entries, the position follows a straight line
        const uint32_t percent = (uint32_t)((uint64_t)ms * TABLE_SIZE * 256 / length), i = percent / 256;
        const uint32_t from = o.table[i], to = i + 1 < TABLE_SIZE ? o.table[i + 1] : 256;
        *pos += (FSIZE_t)(bytes * (from * 256 + (to - from) * (percent % 256)) >> 16);
        return FR_OK;
    }
    *pos += (FSIZE_t)(bytes * ms / length);
    return FR_OK;
}
