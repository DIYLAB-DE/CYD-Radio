// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <ctype.h>
#include <string.h>

#include "exchange.h"
#include "json.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define VERSION  "1" ///< only version of the format

// Identifiers that are accepted, the export writes the first one
static const char *const s_formats[] = { "RetroRadioTab5-Sender", "RetroRadio-Crow-Sender", "RetroRadio-Crow10-Sender" };

/**
 * @brief Fields of the file, followed by the fields of an entry
 */
typedef enum
{
    KEY_FORMAT,
    KEY_VERSION,
    KEY_STATIONS,
    KEY_SLOT,
    KEY_SHORT_NAME,
    KEY_NAME,
    KEY_URL,
    KEY_PRESET,
    KEYS
} field_t;

static const char *const s_keys[KEYS] = { "format", "version", "stations", "slot", "shortName", "name", "url", "preset" }; // the order corresponds to field_t

#define FILE_KEYS KEY_SLOT                          ///< number of fields of the file
#define FILE_ALL  ((1 << FILE_KEYS) - 1)            ///< all of them
#define ENTRY_ALL (((1 << (KEYS - FILE_KEYS)) - 1)) ///< all fields of an entry

// ===================================================================
// Export
// ===================================================================

void export_begin(export_t *ex)
{
    *ex = (export_t){ .slot = -1, .generation = stations_generation() };
}

static void write_entry(json_t *j, int slot, const station_t *s)
{
    json_add(j, "%s\n{\"slot\":%d,\"shortName\":", slot ? "," : "", slot + 1);
    json_string(j, s->short_name);
    json_add(j, ",\"name\":");
    json_string(j, s->name);
    json_add(j, ",\"url\":");
    json_string(j, s->url);
    json_add(j, ",\"preset\":%s}", s->preset ? "true" : "false");
}

int export_read(export_t *ex, char *out, size_t size)
{
    station_t s;
    json_t j;
    json_begin(&j, out, size);
    if (ex->slot < 0)
    {
        json_add(&j, "{\"format\":\"%s\",\"version\":" VERSION ",\"stations\":[", s_formats[0]);
        ex->slot = 0;
    }
    while (ex->slot < STATIONS_SLOTS && size - j.len > EXPORT_ENTRY_MAX)
    {
        if (!stations_read(ex->slot, &s))
            return -1;
        write_entry(&j, ex->slot++, &s);
    }
    if (ex->slot == STATIONS_SLOTS && size - j.len > EXPORT_ENTRY_MAX)
    {
        json_add(&j, "\n]}\n");
        ex->slot++;
    }
    return j.full || stations_generation() != ex->generation ? -1 : (int)j.len;
}

// ===================================================================
// Import
// ===================================================================

/**
 * @brief Part of the text being read
 */
typedef enum
{
    TOKEN_NONE,   ///< between two parts
    TOKEN_STRING, ///< string
    TOKEN_ESCAPE, ///< behind a backslash
    TOKEN_HEX,    ///< digits behind \u
    TOKEN_PAIR,   ///< the backslash of the second half of a surrogate pair has to follow
    TOKEN_PAIR_U, ///< its u has to follow
    TOKEN_WORD    ///< number, true or false
} token_t;

/**
 * @brief What may follow between two parts, besides spaces
 */
typedef enum
{
    EXPECT_FILE,        ///< start of the file
    EXPECT_FIRST_KEY,   ///< first field of an object or its end
    EXPECT_KEY,         ///< another field
    EXPECT_COLON,       ///< colon
    EXPECT_VALUE,       ///< value of a field
    EXPECT_NEXT_KEY,    ///< comma or end of the object
    EXPECT_FIRST_ENTRY, ///< first entry or end of the list
    EXPECT_ENTRY,       ///< another entry
    EXPECT_NEXT_ENTRY,  ///< comma or end of the list
    EXPECT_NOTHING      ///< the file is complete
} expect_t;

static void fail(import_t *im, import_error_t error, const char *field)
{
    im->result.error = error;
    im->result.field = field;
}

// Reports an error about the current field.
static void fail_field(import_t *im, import_error_t error)
{
    fail(im, error, s_keys[im->key]);
}

static bool get_bit(const uint8_t *bits, int i)
{
    return bits[i / 8] >> i % 8 & 1;
}

static void set_bit(uint8_t *bits, int i)
{
    bits[i / 8] |= (uint8_t)(1 << i % 8);
}

import_error_t import_check_error(station_check_t check, const char **field)
{
    *field = check == STATION_SHORT_CHARS ? s_keys[KEY_SHORT_NAME] : check == STATION_NAME_CHARS ? s_keys[KEY_NAME]
                                                                 : check == STATION_URL_CHARS    ? s_keys[KEY_URL]
                                                                                                 : NULL;
    switch (check)
    {
    case STATION_OK: return IMPORT_OK;
    case STATION_ADDRESS: return IMPORT_ADDRESS;
    case STATION_NAMELESS: return IMPORT_NAMELESS;
    case STATION_NO_ADDRESS: return IMPORT_NO_ADDRESS;
    default: return IMPORT_CHARS;
    }
}

// Returns whether an entry differs from the one in the present list.
static bool __attribute__((noinline)) differs(int slot, const station_t *s)
{
    station_t old;
    stations_read(slot, &old);
    return strcmp(old.short_name, s->short_name) != 0 || strcmp(old.name, s->name) != 0 || strcmp(old.url, s->url) != 0 || old.preset != s->preset;
}

static void store_entry(import_t *im)
{
    const int slot = im->result.slot - 1;
    const char *field;
    const import_error_t error = import_check_error(stations_check(&im->station), &field);
    if (error != IMPORT_OK)
    {
        fail(im, error, field);
        return;
    }
    if (!im->started)
        im->started = stations_replace_begin();
    if (!im->started || !stations_replace_put(slot, &im->station))
    {
        fail(im, IMPORT_STORAGE, NULL);
        return;
    }
    if (differs(slot, &im->station))
        set_bit(im->result.changed, slot);
    set_bit(im->slots, slot);
    im->result.used += im->station.url[0] != 0;
    im->result.favourites += im->station.preset;
    im->count++;
    im->result.entry = im->result.slot = 0;
}

static void begin_entry(import_t *im)
{
    if (im->count == STATIONS_SLOTS)
    {
        fail(im, IMPORT_COUNT, NULL);
        return;
    }
    memset(&im->station, 0, sizeof im->station);
    im->result.entry = im->count + 1;
    im->seen_entry = 0;
    im->in_entry = true;
    im->expect = EXPECT_FIRST_KEY;
}

static void end_object(import_t *im)
{
    const int first = im->in_entry ? FILE_KEYS : 0;
    const int seen = im->in_entry ? im->seen_entry : im->seen_file;
    if (seen != (im->in_entry ? ENTRY_ALL : FILE_ALL))
    {
        int missing = 0;
        while (seen >> missing & 1)
            missing++;
        fail(im, IMPORT_MISSING, s_keys[first + missing]);
        return;
    }
    im->expect = im->in_entry ? EXPECT_NEXT_ENTRY : EXPECT_NOTHING;
    if (im->in_entry)
        store_entry(im);
    im->in_entry = false;
}

static void end_list(import_t *im)
{
    if (im->count != STATIONS_SLOTS)
        fail(im, IMPORT_COUNT, NULL);
    im->expect = EXPECT_NEXT_KEY;
}

static void begin_string(import_t *im, bool key)
{
    im->token = TOKEN_STRING;
    im->in_key = key;
    im->len = 0;
    im->high = 0;
}

static bool in_word(int c)
{
    return isalnum(c) || c == '-' || c == '+' || c == '.';
}

static void begin_value(import_t *im, int c)
{
    switch (im->key)
    {
    case KEY_FORMAT:
    case KEY_SHORT_NAME:
    case KEY_NAME:
    case KEY_URL:
        if (c == '"')
            begin_string(im, false);
        else
            fail_field(im, IMPORT_VALUE);
        break;
    case KEY_STATIONS:
        if (c == '[')
            im->expect = EXPECT_FIRST_ENTRY;
        else
            fail_field(im, IMPORT_VALUE);
        break;
    default:
        if (in_word(c))
        {
            im->token = TOKEN_WORD;
            im->word[0] = (char)c;
            im->len = 1;
        }
        else
        {
            fail_field(im, IMPORT_VALUE);
        }
    }
}

// Handles a character between two parts.
static void punctuation(import_t *im, int c)
{
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
        return;
    switch ((expect_t)im->expect)
    {
    case EXPECT_FILE:
        if (c == '{')
            im->expect = EXPECT_FIRST_KEY;
        else if (im->total > 3 || c != (uint8_t)"\xEF\xBB\xBF"[im->total - 1]) // byte order mark, some editors write one
            fail(im, IMPORT_NO_LIST, NULL);
        return;
    case EXPECT_FIRST_KEY:
    case EXPECT_NEXT_KEY:
        if (c == '}')
        {
            end_object(im);
            return;
        }
        if (im->expect == EXPECT_NEXT_KEY && c == ',')
        {
            im->expect = EXPECT_KEY;
            return;
        }
        if (im->expect == EXPECT_NEXT_KEY)
            break;
        // fall through
    case EXPECT_KEY:
        if (c != '"')
            break;
        begin_string(im, true);
        return;
    case EXPECT_COLON:
        if (c != ':')
            break;
        im->expect = EXPECT_VALUE;
        return;
    case EXPECT_VALUE: begin_value(im, c); return;
    case EXPECT_FIRST_ENTRY:
    case EXPECT_ENTRY:
        if (c == '{')
        {
            begin_entry(im);
            return;
        }
        if (im->expect == EXPECT_ENTRY || c != ']')
            break;
        end_list(im);
        return;
    case EXPECT_NEXT_ENTRY:
        if (c != ',' && c != ']')
            break;
        if (c == ',')
            im->expect = EXPECT_ENTRY;
        else
            end_list(im);
        return;
    case EXPECT_NOTHING: break;
    }
    fail(im, IMPORT_DAMAGED, NULL);
}

static void end_key(import_t *im)
{
    const int first = im->in_entry ? FILE_KEYS : 0, last = im->in_entry ? KEYS : FILE_KEYS;
    uint8_t *seen = im->in_entry ? &im->seen_entry : &im->seen_file;
    int key = first;
    while (key < last && strcmp(im->word, s_keys[key]) != 0)
        key++;
    if (key == last || get_bit(seen, key - first))
    {
        fail(im, IMPORT_EXTRA, NULL);
        return;
    }
    set_bit(seen, key - first);
    im->key = (uint8_t)key;
    im->expect = EXPECT_COLON;
}

static bool known_format(const char *s)
{
    for (int i = 0; i < COUNT(s_formats); i++)
    {
        if (strcmp(s, s_formats[i]) == 0)
        {
            return true;
        }
    }
    return false;
}

// Returns the buffer for the string being read.
static char *string_buffer(import_t *im, size_t *size)
{
    if (im->in_key || im->key == KEY_FORMAT)
    {
        *size = sizeof im->word;
        return im->word;
    }
    *size = im->key == KEY_SHORT_NAME ? sizeof im->station.short_name : im->key == KEY_NAME ? sizeof im->station.name
                                                                                            : sizeof im->station.url;
    return im->key == KEY_SHORT_NAME ? im->station.short_name : im->key == KEY_NAME ? im->station.name
                                                                                    : im->station.url;
}

static void append(import_t *im, int c)
{
    size_t size;
    char *buf = string_buffer(im, &size);
    if (im->len + 1 < size)
        buf[im->len++] = (char)c;
    else if (im->in_key)
        fail(im, IMPORT_EXTRA, NULL);
    else if (im->key == KEY_FORMAT)
        fail(im, IMPORT_NO_LIST, NULL);
    else
        fail_field(im, IMPORT_LONG);
}

// Reports a character that is not allowed in the string being read.
static void bad_character(import_t *im)
{
    if (im->in_key)
        fail(im, IMPORT_DAMAGED, NULL);
    else
        fail_field(im, IMPORT_CHARS);
}

static void append_code_point(import_t *im, unsigned cp)
{
    if (cp < 0x20)
    {
        bad_character(im);
        return;
    }
    if (cp < 0x80)
    {
        append(im, (int)cp);
        return;
    }
    const int more = cp < 0x800 ? 1 : cp < 0x10000 ? 2
                                                   : 3;
    static const uint8_t lead[] = { 0, 0xC0, 0xE0, 0xF0 };
    append(im, lead[more] | (int)(cp >> 6 * more));
    for (int i = more - 1; i >= 0 && !im->result.error; i--)
        append(im, 0x80 | (int)(cp >> 6 * i & 0x3F));
}

static void end_string(import_t *im)
{
    size_t size;
    im->token = TOKEN_NONE;
    string_buffer(im, &size)[im->len] = 0;
    if (im->in_key)
    {
        end_key(im);
        return;
    }
    if (im->key == KEY_FORMAT && !known_format(im->word))
        fail(im, IMPORT_NO_LIST, NULL);
    im->expect = EXPECT_NEXT_KEY;
}

static void escape(import_t *im, int c)
{
    im->token = TOKEN_STRING;
    if (c == 'u')
    {
        im->token = TOKEN_HEX;
        im->digits = 0;
        im->code = 0;
    }
    else if (c == '"' || c == '\\' || c == '/')
    {
        append(im, c);
    }
    else if (c && strchr("bfnrt", c))
    {
        bad_character(im);
    }
    else
    {
        fail(im, IMPORT_DAMAGED, NULL);
    }
}

static void hex_digit(import_t *im, int c)
{
    if (!isxdigit(c))
    {
        fail(im, IMPORT_DAMAGED, NULL);
        return;
    }
    im->code = (uint16_t)(im->code << 4 | (c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10));
    if (++im->digits < 4)
        return;
    const bool first = im->code >= 0xD800 && im->code < 0xDC00, second = im->code >= 0xDC00 && im->code < 0xE000;
    im->token = TOKEN_STRING;
    if (second != (im->high != 0))
    {
        bad_character(im);
    }
    else if (first)
    {
        im->high = im->code;
        im->token = TOKEN_PAIR;
    }
    else
    {
        append_code_point(im, second ? 0x10000u + ((im->high - 0xD800u) << 10) + (im->code - 0xDC00u) : im->code);
        im->high = 0;
    }
}

static void end_word(import_t *im)
{
    im->token = TOKEN_NONE;
    im->word[im->len] = 0;
    im->expect = EXPECT_NEXT_KEY;
    const char *w = im->word;
    if (im->key == KEY_VERSION && strcmp(w, VERSION) != 0)
        fail_field(im, IMPORT_VERSION);
    if (im->key == KEY_PRESET)
    {
        im->station.preset = strcmp(w, "true") == 0;
        if (!im->station.preset && strcmp(w, "false") != 0)
            fail_field(im, IMPORT_VALUE);
    }
    if (im->key == KEY_SLOT)
    {
        const bool number = w[0] >= '1' && w[0] <= '9' && (!w[1] || (isdigit((unsigned char)w[1]) && !w[2]));
        const int slot = !number ? 0 : w[1] ? (w[0] - '0') * 10 + w[1] - '0'
                                            : w[0] - '0';
        if (slot < 1 || slot > STATIONS_SLOTS)
        {
            fail_field(im, IMPORT_VALUE);
            return;
        }
        im->result.slot = slot;
        if (get_bit(im->slots, slot - 1))
            fail(im, IMPORT_TWICE, NULL);
    }
}

static void character(import_t *im, int c)
{
    switch ((token_t)im->token)
    {
    case TOKEN_NONE: punctuation(im, c); break;
    case TOKEN_STRING:
        if (c == '"')
            end_string(im);
        else if (c == '\\')
            im->token = TOKEN_ESCAPE;
        else if (c < 0x20)
            bad_character(im);
        else
            append(im, c);
        break;
    case TOKEN_ESCAPE: escape(im, c); break;
    case TOKEN_HEX: hex_digit(im, c); break;
    case TOKEN_PAIR:
    case TOKEN_PAIR_U:
        if (c == (im->token == TOKEN_PAIR ? '\\' : 'u'))
        {
            im->token = im->token == TOKEN_PAIR ? TOKEN_PAIR_U : TOKEN_HEX;
            im->digits = 0;
            im->code = 0;
        }
        else
        {
            bad_character(im);
        }
        break;
    case TOKEN_WORD:
        if (!in_word(c))
        {
            end_word(im);
            if (!im->result.error)
                punctuation(im, c);
        }
        else if (im->len + 1 < sizeof im->word)
        {
            im->word[im->len++] = (char)c;
        }
        else
        {
            fail_field(im, im->key == KEY_VERSION ? IMPORT_VERSION : IMPORT_VALUE);
        }
        break;
    }
}

void import_begin(import_t *im)
{
    memset(im, 0, sizeof *im);
}

void import_cancel(import_t *im)
{
    if (im->started)
        stations_replace_cancel();
    im->started = false;
}

bool import_feed(import_t *im, const char *data, size_t len)
{
    for (size_t i = 0; i < len && !im->result.error; i++)
    {
        if (++im->total > EXCHANGE_MAX)
            fail(im, IMPORT_LARGE, NULL);
        else
            character(im, (unsigned char)data[i]);
    }
    if (im->result.error)
        import_cancel(im);
    return !im->result.error;
}

bool import_end(import_t *im)
{
    if (!im->result.error && im->expect != EXPECT_NOTHING)
        fail(im, IMPORT_INCOMPLETE, NULL);
    if (im->result.error)
        import_cancel(im);
    return !im->result.error;
}

const char *import_error_name(import_error_t error)
{
    static const char *const names[] = { "ok", "large", "noList", "damaged", "incomplete", "version", "extra", "missing", "value", "long", "chars", "twice", "count", "address", "nameless", "noAddress", "storage" }; // the order corresponds to import_error_t
    return names[error];
}
