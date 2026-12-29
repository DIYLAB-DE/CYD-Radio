// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "stations.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

// The partition has two banks. The first sector of a bank contains the header and the journal of the favourites, the others contain the entries. A bank is valid once its header is stored, which happens after everything else.
#define PARTITION_NAME "stations"  ///< name in partitions.csv
#define BANKS          2           ///< number of banks
#define BANK_SIZE      0x8000      ///< bytes per bank
#define SECTOR_SIZE    0x1000      ///< smallest area that can be erased
#define RECORD_SIZE    352         ///< bytes per entry
#define JOURNAL_AT     32          ///< start of the journal in the bank
#define MAGIC          0x53445943u ///< identifier of a header
#define LAYOUT         1           ///< version of the layout
#define MARK_BYTES     12          ///< bytes for one bit per slot, rounded up to whole words
#define ERASED         0xFF        ///< content of an erased byte

/**
 * @brief Header of a bank
 */
typedef struct
{
    uint32_t magic;       ///< MAGIC
    uint16_t layout;      ///< LAYOUT
    uint16_t slots;       ///< STATIONS_SLOTS
    uint32_t sequence;    ///< the valid bank with the higher number applies
    uint32_t records_crc; ///< checksum of all entries
    uint32_t crc;         ///< checksum of the fields above
} header_t;

/**
 * @brief One bit per slot
 */
typedef struct
{
    uint8_t bits[MARK_BYTES]; ///< slot 0 is the lowest bit of the first byte
} marks_t;

/**
 * @brief Entry of the journal, the last undamaged one contains the present favourites
 */
typedef struct
{
    marks_t marks; ///< favourites
    uint32_t crc;  ///< checksum of the marks
} journal_t;

/**
 * @brief An entry as it is stored
 */
typedef struct
{
    station_t station;                               ///< content
    uint8_t unused[RECORD_SIZE - sizeof(station_t)]; ///< 0
} record_t;

#define JOURNAL_MAX ((SECTOR_SIZE - JOURNAL_AT) / (int)sizeof(journal_t)) ///< entries of the journal

_Static_assert(sizeof(record_t) == RECORD_SIZE, "entries have no padding");
_Static_assert(SECTOR_SIZE + STATIONS_SLOTS * RECORD_SIZE <= BANK_SIZE, "all entries fit into a bank");
_Static_assert(STATIONS_SLOTS <= 8 * MARK_BYTES, "every slot has a bit");

static const char *TAG = "stations";
static const esp_partition_t *s_part;
static SemaphoreHandle_t s_lock;     ///< protects everything below
static int s_bank;                   ///< bank that applies
static uint32_t s_sequence;          ///< its number
static int s_journal;                ///< next free entry of its journal
static marks_t s_used, s_favourites; ///< occupied slots and favourites
static volatile unsigned s_generation;

static bool s_replacing;     ///< the other bank is being written
static marks_t s_new_used;   ///< occupied slots of the new list
static marks_t s_new_marks;  ///< favourites of the new list
static marks_t s_new_stored; ///< slots of the new list that have been stored

// The built-in list. The short name is NULL if the name is short enough for both.
static const struct
{
    const char *name;       ///< name of the station
    const char *short_name; ///< short name
    const char *url;        ///< address of the stream or of a playlist
} s_builtin[] = {
    { "Antenne Brandenburg", NULL, "http://www.antennebrandenburg.de/livemp3" },
    { "Fritz", NULL, "http://www.fritz.de/livemp3" },
    { "rbb24 Inforadio", NULL, "http://www.inforadio.de/livemp3" },
    { "radio3", NULL, "http://www.rbbkultur.de/livemp3" },
    { "rbb 88.8", NULL, "http://www.rbb888.de/livemp3" },
    { "radioeins", NULL, "http://radioeins.de/livemp3" },
    { "BB RADIO", NULL, "http://streambbr.ir-media-tec.com/live/mp3-192/web/play.m3u" },
    { "Berliner Rundfunk", NULL, "http://stream.berliner-rundfunk.de/brf/mp3-192" },
    { "105'5 Spreeradio", NULL, "http://stream.spreeradio.de/spree/mp3-192" },
    { "Energy Berlin", NULL, "http://nrj.de/digital" },
    { "pure fm - berlins dance radio", "pure fm berlin", "http://s4.radionetz.de/purefm-bln.mp3" },
    { "JazzRadio 106.8", NULL, "https://stream.jazzradio.net/s/0b114127-f311-4cd5-a820-72ab7a2543ae/radio.mp3" },
    { "Metropol", NULL, "http://streams.metropolfm.de/MetropolFM/stream.mp3" },
    { "Klassik Radio", NULL, "http://live.streams.klassikradio.de/klassikradio-deutschland/stream/mp3" },
    { "Schlager Radio Berlin-Brandenburg", "Schlager Radio", "http://addrad.io/4454rnz" },
    { "Radio Teddy", NULL, "http://streamtdy.ir-media-tec.com/live/mp3-128/web/play.mp3" },
    { "94,3 rs2", NULL, "http://stream.rs2.de/rs2/mp3-192" },
    { "104.6 RTL Hot Country", NULL, "http://stream.104.6rtl.com/hotcountry/mp3-192/" },
    { "Kiss Fm", NULL, "http://stream.kissfm.de/kissfm/mp3-192/internetradio" },
    { "Star Fm 87.9", NULL, "http://stream.starfm.de/berlin/mp3-192/iradio" },
    { "DEFJAY", NULL, "http://icepool.silvacast.com/DEFJAY.mp3" },
    { "Radio Paloma", NULL, "http://www3.radiopaloma.de/RP-Hauptkanal.pls" },
    { "Radio Paradiso Berlin", NULL, "http://streams.paradiso.de/Berlin/mp3-192/radiode/" },
    { "JAM FM Berlin", NULL, "http://stream.jam.fm/jamfm-nmr/mp3-128" },
    { "Cosmo", NULL, "http://dispatcher.rndfnk.com/wdr/cosmo/live/mp3/128/stream.mp3" },
    { "Deutschlandfunk", NULL, "http://st01.sslstream.dlf.de/dlf/01/128/mp3/stream.mp3" },
    { "Deutschlandfunk Kultur", NULL, "http://st02.sslstream.dlf.de/dlf/02/128/mp3/stream.mp3" },
    { "Deutschlandfunk Nova", NULL, "http://st03.sslstream.dlf.de/dlf/03/128/mp3/stream.mp3" },
    { "detector.fm", NULL, "http://streams.detektor.fm/wort/mp3-256/website/" },
    { "SomaFM", NULL, "http://ice1.somafm.com/groovesalad-128-mp3" },
    { "SWR3", NULL, "http://liveradio.swr.de/sw282p3/swr3/play.mp3" },
    { "KEXP", NULL, "http://live-mp3-128.kexp.org/kexp128.mp3" },
    { "FIP", NULL, "http://direct.fipradio.fr/live/fip-midfi.mp3" },
    { "Radio Paradise Main Mix", NULL, "http://stream.radioparadise.com/mp3-192" },
    { "Radio Paradise Mellow Mix", "Paradise Mellow Mix", "http://stream.radioparadise.com/mellow-192" },
    { "Radio Paradise Rock Mix", NULL, "http://stream.radioparadise.com/rock-192" },
    { "Radio Paradise Global Mix", "Paradise Global Mix", "http://stream.radioparadise.com/global-192" },
    { "Radio Paradise radio 2050", "Paradise radio 2050", "http://stream.radioparadise.com/radio2050-192" },
    { "FluxFM", NULL, "http://streams.fluxfm.de/live/mp3-320/audio/" },
    { "Flux 60s", NULL, "http://streams.fluxfm.de/60er/mp3-320/streams.fluxfm.de/" },
    { "Flux 70s", NULL, "http://streams.fluxfm.de/70er/mp3-320/audio/" },
    { "Flux 80s", NULL, "http://streams.fluxfm.de/80er/mp3-320/streams.fluxfm.de/" },
    { "Flux 90s", NULL, "http://channels.fluxfm.de/90s/stream.mp3" },
    { "Flux 2000er", NULL, "http://channels.fluxfm.de/2000er/stream.mp3" },
    { "Flux Klubradio", NULL, "http://streams.fluxfm.de/klubradio/mp3-320/audio/" },
    { "Flux BoomFM", NULL, "http://channels.fluxfm.de/boom-fm-classics/stream.mp3" },
    { "Flux MetalFM", NULL, "http://streams.fluxfm.de/metalfm/mp3-320/radiode/" },
    { "FluxLounge", NULL, "http://streams.fluxfm.de/lounge/mp3-320/audio/" },
    { "Flux neoFM", NULL, "http://streams.fluxfm.de/neofm/mp3-320/radiode/" },
    { "FluxKompensator", NULL, "http://streams.fluxfm.de/fluxkompensator/mp3-320/audio/" },
    { "Clubsandwich", NULL, "http://streams.fluxfm.de/clubsandwich/mp3-320/audio/" },
    { "Sound Of Berlin", NULL, "http://streams.fluxfm.de/soundofberlin/mp3-320/audio/" },
    { "MiniFlux", NULL, "http://streams.fluxfm.de/kinder1/mp3-320/streams.fluxfm.de/" },
    { "ElektroFlux", NULL, "http://streams.fluxfm.de/elektro/mp3-320/audio/" },
    { "Yoga Sounds", NULL, "http://streams.fluxfm.de/yogasounds/mp3-320/streams.fluxfm.de/" },
    { "Indie Disco", NULL, "http://channels.fluxfm.de/indiedisco/stream.mp3" },
    { "Chillout Radio", NULL, "http://streams.fluxfm.de/chillout/mp3-320/streams.fluxfm.de/" },
    { "Absolut Hot", NULL, "http://absolut-hot.live-sm.absolutradio.de/absolut-hot/stream/mp3" },
    { "Absolut Germany", NULL, "http://absolut-germany.live-sm.absolutradio.de/absolut-germany/stream/mp3" },
    { "Absolut Top", NULL, "http://absolut-top.live-sm.absolutradio.de/absolut-top/stream/mp3" },
    { "Absolut Relax", NULL, "http://absolut-relax.live-sm.absolutradio.de/absolut-relax/stream/mp3" },
    { "Absolut Bella", NULL, "http://absolut-bella.live-sm.absolutradio.de/absolut-bella/stream/mp3" },
    { "Absolut Oldie Classics", NULL, "http://absolut-oldieclassics.live-sm.absolutradio.de/absolut-oldieclassics/stream/mp3" },
    { "Absolut Top Clubnight", NULL, "http://absolut-clubnight.live-sm.absolutradio.de/absolut-clubnight/stream/mp3" },
    { "Absolut 80er", NULL, "http://absolut-80er.live-sm.absolutradio.de/absolut-80er/stream/mp3" },
    { "Absolut Lovesongs", NULL, "http://absolut-lovesongs.live-sm.absolutradio.de/absolut-lovesongs/stream/mp3" },
    { "Absolut MusicXL", NULL, "http://absolut-musicxl.live-sm.absolutradio.de/absolut-musicxl/stream/mp3" },
    { "Absolut Coffeemusic", NULL, "http://absolut-coffeemusic.live-sm.absolutradio.de/absolut-coffeemusic/stream/mp3" },
    { "Absolut ROCK", NULL, "http://absolut-rock.live-sm.absolutradio.de/absolut-rock/stream/mp3" },
    { "Absolut Radio AI", NULL, "http://absolut-ai.live-sm.absolutradio.de/absolut-ai/stream/mp3" },
};

static bool valid_slot(int slot)
{
    return slot >= 0 && slot < STATIONS_SLOTS;
}

static bool get_mark(const marks_t *m, int slot)
{
    return valid_slot(slot) && (m->bits[slot / 8] >> slot % 8 & 1);
}

static void set_mark(marks_t *m, int slot, bool on)
{
    if (on)
        m->bits[slot / 8] |= (uint8_t)(1 << slot % 8);
    else
        m->bits[slot / 8] &= (uint8_t)~(1 << slot % 8);
}

static uint32_t checksum(uint32_t crc, const void *data, size_t len)
{
    return esp_rom_crc32_le(crc, data, (uint32_t)len);
}

// ===================================================================
// Banks
// ===================================================================

static size_t bank_at(int bank)
{
    return (size_t)bank * BANK_SIZE;
}

static size_t record_at(int bank, int slot)
{
    return bank_at(bank) + SECTOR_SIZE + (size_t)slot * RECORD_SIZE;
}

static bool part_read(size_t at, void *data, size_t len)
{
    return s_part && esp_partition_read(s_part, at, data, len) == ESP_OK;
}

static bool part_write(size_t at, const void *data, size_t len)
{
    return s_part && esp_partition_write(s_part, at, data, len) == ESP_OK;
}

// Calculates the checksum of all entries of a bank and collects its marks.
static bool scan_records(int bank, uint32_t *crc, marks_t *used, marks_t *favourites)
{
    record_t r;
    *crc = 0;
    memset(used, 0, sizeof *used);
    memset(favourites, 0, sizeof *favourites);
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        if (!part_read(record_at(bank, i), &r, sizeof r))
            return false;
        *crc = checksum(*crc, &r, sizeof r);
        set_mark(used, i, r.station.url[0] != 0);
        set_mark(favourites, i, r.station.preset);
    }
    return true;
}

// Reads a header, returns false if the bank is not valid.
static bool load_header(int bank, header_t *h)
{
    uint32_t crc;
    marks_t used, favourites;
    if (!part_read(bank_at(bank), h, sizeof *h) || h->magic != MAGIC || h->layout != LAYOUT || h->slots != STATIONS_SLOTS || h->crc != checksum(0, h, offsetof(header_t, crc)))
        return false;
    return scan_records(bank, &crc, &used, &favourites) && crc == h->records_crc;
}

// Takes the favourites from the last undamaged entry of the journal and finds the next free one. An entry interrupted by a power failure stays behind damaged and is skipped.
static void load_journal(void)
{
    journal_t j;
    s_journal = 0;
    for (int i = 0; i < JOURNAL_MAX; i++)
    {
        if (!part_read(bank_at(s_bank) + JOURNAL_AT + (size_t)i * sizeof j, &j, sizeof j))
            return;
        const uint8_t *raw = (const uint8_t *)&j;
        size_t n = 0;
        while (n < sizeof j && raw[n] == ERASED)
            n++;
        if (n == sizeof j)
            continue;
        s_journal = i + 1;
        if (j.crc == checksum(0, &j.marks, sizeof j.marks))
        {
            s_favourites = j.marks;
        }
    }
}

// Finds the bank that applies and loads its marks.
static bool load(void)
{
    bool found = false;
    for (int i = 0; i < BANKS; i++)
    {
        header_t h;
        if (!load_header(i, &h) || (found && (int32_t)(h.sequence - s_sequence) < 0))
            continue;
        found = true;
        s_bank = i;
        s_sequence = h.sequence;
    }
    uint32_t crc;
    if (!found || !scan_records(s_bank, &crc, &s_used, &s_favourites))
        return false;
    load_journal();
    return true;
}

// ===================================================================
// Replacing the list, the caller holds the lock
// ===================================================================

static bool all_stored(void)
{
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        if (!get_mark(&s_new_stored, i))
        {
            return false;
        }
    }
    return true;
}

// Takes over from a replacement that is complete and only waits for its commit.
static bool begin(void)
{
    if (!s_part || (s_replacing && !all_stored()))
        return false;
    s_replacing = true;
    memset(&s_new_used, 0, sizeof s_new_used);
    memset(&s_new_marks, 0, sizeof s_new_marks);
    memset(&s_new_stored, 0, sizeof s_new_stored);
    return true;
}

// Does not need the lock, only the one who has called begin() uses the other bank.
static bool erase(void)
{
    const esp_err_t e = esp_partition_erase_range(s_part, bank_at(1 - s_bank), BANK_SIZE);
    if (e != ESP_OK)
        ESP_LOGE(TAG, "Löschen fehlgeschlagen: %s", esp_err_to_name(e));
    return e == ESP_OK;
}

static bool put(int slot, const station_t *s)
{
    record_t r = { 0 };
    if (!s_replacing || !valid_slot(slot) || get_mark(&s_new_stored, slot) || stations_check(s) != STATION_OK)
        return false;
    // Copied text by text, so that nothing behind the terminators is stored
    snprintf(r.station.short_name, sizeof r.station.short_name, "%s", s->short_name);
    snprintf(r.station.name, sizeof r.station.name, "%s", s->name);
    snprintf(r.station.url, sizeof r.station.url, "%s", s->url);
    r.station.preset = s->preset;
    set_mark(&s_new_stored, slot, true);
    set_mark(&s_new_used, slot, s->url[0] != 0);
    set_mark(&s_new_marks, slot, s->preset);
    return part_write(record_at(1 - s_bank, slot), &r, sizeof r);
}

static bool commit(void)
{
    marks_t used, favourites;
    header_t h = { .magic = MAGIC, .layout = LAYOUT, .slots = STATIONS_SLOTS, .sequence = s_sequence + 1 };
    if (!s_replacing)
        return false;
    s_replacing = false;
    if (!all_stored())
        return false;
    const int bank = 1 - s_bank;
    if (!scan_records(bank, &h.records_crc, &used, &favourites) || memcmp(&used, &s_new_used, sizeof used) != 0 || memcmp(&favourites, &s_new_marks, sizeof favourites) != 0)
    {
        ESP_LOGE(TAG, "Die neue Liste ist beschädigt gespeichert");
        return false;
    }
    h.crc = checksum(0, &h, offsetof(header_t, crc));
    if (!part_write(bank_at(bank), &h, sizeof h) || !load_header(bank, &h))
    {
        ESP_LOGE(TAG, "Umschalten auf die neue Liste fehlgeschlagen");
        return false;
    }
    s_bank = bank;
    s_sequence = h.sequence;
    s_journal = 0;
    s_used = used;
    s_favourites = favourites;
    s_generation = s_generation + 1;
    return true;
}

// Writes the list into the other bank, its journal is empty afterwards. `order` contains the present slot of every new entry, NULL keeps the order. The new entry `slot` gets the content `s`, NULL changes none.
static bool rewrite(const uint8_t *order, int slot, const station_t *s)
{
    record_t r;
    if (!begin())
        return false;
    bool ok = erase();
    for (int i = 0; ok && i < STATIONS_SLOTS; i++)
    {
        const int from = order ? order[i] : i;
        const bool replaced = s && i == slot;
        ok = replaced || part_read(record_at(s_bank, from), &r, sizeof r);
        r.station.preset = get_mark(&s_favourites, from);
        ok = ok && put(i, replaced ? s : &r.station);
    }
    if (!ok)
        s_replacing = false;
    return ok && commit();
}

// ===================================================================
// Interface
// ===================================================================

static void lock(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(s_lock);
}

// Returns the length of the UTF-8 character at the beginning of a text, 0 if it is not valid. A terminator ends every character early.
static int character(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    if (p[0] < 0x80)
        return 1;
    const int n = p[0] >= 0xF0 ? 4 : p[0] >= 0xE0 ? 3
                                                  : 2;
    if (p[0] < 0xC2 || p[0] > 0xF4)
        return 0;
    for (int i = 1; i < n; i++)
    {
        if ((p[i] & 0xC0) != 0x80)
        {
            return 0;
        }
    }
    // Longer forms than necessary, surrogates and values above U+10FFFF
    if ((p[0] == 0xE0 && p[1] < 0xA0) || (p[0] == 0xED && p[1] > 0x9F) || (p[0] == 0xF0 && p[1] < 0x90) || (p[0] == 0xF4 && p[1] > 0x8F))
        return 0;
    return n;
}

static bool text_valid(const char *s, size_t size)
{
    const char *const end = memchr(s, 0, size);
    while (end && s < end)
    {
        const int n = character(s);
        if (n == 0 || (unsigned char)*s < 0x20 || *s == 0x7F)
            return false;
        s += n;
    }
    return end;
}

station_check_t stations_check(const station_t *s)
{
    if (!text_valid(s->short_name, sizeof s->short_name))
        return STATION_SHORT_CHARS;
    if (!text_valid(s->name, sizeof s->name))
        return STATION_NAME_CHARS;
    if (!text_valid(s->url, sizeof s->url))
        return STATION_URL_CHARS;
    const bool named = s->short_name[0] || s->name[0];
    if (!s->url[0])
        return named || s->preset ? STATION_NO_ADDRESS : STATION_OK;
    const char *rest = strncmp(s->url, "http://", 7) == 0 ? s->url + 7 : strncmp(s->url, "https://", 8) == 0 ? s->url + 8
                                                                                                             : "";
    if (!rest[0])
        return STATION_ADDRESS;
    return named ? STATION_OK : STATION_NAMELESS;
}

bool stations_read(int slot, station_t *s)
{
    lock();
    const bool ok = valid_slot(slot) && part_read(record_at(s_bank, slot), s, sizeof *s);
    if (ok)
        s->preset = get_mark(&s_favourites, slot);
    unlock();
    if (!ok)
        memset(s, 0, sizeof *s);
    return ok;
}

void stations_name(int slot, char *name, char *short_name)
{
    struct
    {
        char short_name[STATION_SHORT_SIZE];
        char name[STATION_NAME_SIZE];
    } n = { 0 };

    _Static_assert(offsetof(station_t, name) == STATION_SHORT_SIZE, "both names are at the beginning of an entry");
    lock();
    if (!valid_slot(slot) || !part_read(record_at(s_bank, slot), &n, sizeof n))
        memset(&n, 0, sizeof n);
    unlock();
    strcpy(name, n.name[0] ? n.name : n.short_name);
    if (short_name)
        strcpy(short_name, n.short_name);
}

bool stations_used(int slot)
{
    return get_mark(&s_used, slot);
}

bool stations_favourite(int slot)
{
    return get_mark(&s_favourites, slot);
}

bool stations_set_favourite(int slot, bool on)
{
    lock();
    bool ok = get_mark(&s_used, slot);
    if (ok && get_mark(&s_favourites, slot) != on)
    {
        journal_t j = { .marks = s_favourites };
        set_mark(&j.marks, slot, on);
        j.crc = checksum(0, &j.marks, sizeof j.marks);
        ok = s_journal < JOURNAL_MAX || rewrite(NULL, 0, NULL);
        if (ok)
        {
            ok = part_write(bank_at(s_bank) + JOURNAL_AT + (size_t)s_journal * sizeof j, &j, sizeof j);
            s_journal++;
        }
        if (ok)
        {
            s_favourites = j.marks;
            s_generation = s_generation + 1;
        }
    }
    unlock();
    return ok;
}

int stations_count(bool favourites)
{
    int n = 0;
    for (int i = 0; i < STATIONS_SLOTS; i++)
        n += get_mark(favourites ? &s_favourites : &s_used, i);
    return n;
}

int stations_at(int index, bool favourites)
{
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        if (get_mark(favourites ? &s_favourites : &s_used, i) && index-- == 0)
        {
            return i;
        }
    }
    return -1;
}

int stations_index(int slot, bool favourites)
{
    const marks_t *m = favourites ? &s_favourites : &s_used;
    int n = 0;
    if (!get_mark(m, slot))
        return -1;
    for (int i = 0; i < slot; i++)
        n += get_mark(m, i);
    return n;
}

int stations_step(int slot, int dir)
{
    for (int i = 1; i <= STATIONS_SLOTS; i++)
    {
        const int next = (slot + i * dir + i * STATIONS_SLOTS) % STATIONS_SLOTS;
        if (get_mark(&s_used, next))
        {
            return next;
        }
    }
    return slot;
}

unsigned stations_generation(void)
{
    return s_generation;
}

bool stations_write(int slot, const station_t *s)
{
    if (!valid_slot(slot))
        return false;
    lock();
    const bool ok = rewrite(NULL, slot, s);
    unlock();
    return ok;
}

bool stations_reorder(const uint8_t order[STATIONS_SLOTS])
{
    marks_t seen = { 0 };
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        if (!valid_slot(order[i]) || get_mark(&seen, order[i]))
            return false;
        set_mark(&seen, order[i], true);
    }
    lock();
    const bool ok = rewrite(order, 0, NULL);
    unlock();
    return ok;
}

bool stations_replace_begin(void)
{
    lock();
    bool ok = begin();
    unlock();
    if (!ok)
        return false;
    ok = erase();
    if (!ok)
        stations_replace_cancel();
    return ok;
}

bool stations_replace_put(int slot, const station_t *s)
{
    lock();
    const bool ok = put(slot, s);
    unlock();
    return ok;
}

bool stations_replace_commit(void)
{
    lock();
    const bool ok = commit();
    unlock();
    return ok;
}

void stations_replace_cancel(void)
{
    lock();
    s_replacing = false;
    unlock();
}

static bool store_builtin(void)
{
    station_t s;
    if (!stations_replace_begin())
        return false;
    bool ok = true;
    for (int i = 0; ok && i < STATIONS_SLOTS; i++)
    {
        memset(&s, 0, sizeof s);
        if (i < COUNT(s_builtin))
        {
            snprintf(s.name, sizeof s.name, "%s", s_builtin[i].name);
            snprintf(s.short_name, sizeof s.short_name, "%s", s_builtin[i].short_name ? s_builtin[i].short_name : s_builtin[i].name);
            snprintf(s.url, sizeof s.url, "%s", s_builtin[i].url);
        }
        ok = stations_replace_put(i, &s);
    }
    if (!ok)
        stations_replace_cancel();
    return ok && stations_replace_commit();
}

void stations_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(s_lock ? ESP_OK : ESP_ERR_NO_MEM);
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, PARTITION_NAME);
    if (!s_part || s_part->size < BANKS * BANK_SIZE)
    {
        ESP_LOGE(TAG, "Partition %s fehlt", PARTITION_NAME);
        s_part = NULL;
        return;
    }
    if (load())
    {
        ESP_LOGI(TAG, "Senderliste: Stand %u, %d Sender, %d Favoriten", (unsigned)s_sequence, stations_count(false), stations_count(true));
        return;
    }
    ESP_LOGI(TAG, "Keine Senderliste gespeichert, die eingebaute wird eingerichtet");
    if (!store_builtin())
        ESP_LOGE(TAG, "Die eingebaute Senderliste ist nicht gespeichert");
}
