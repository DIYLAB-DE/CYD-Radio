// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "stations.h"

#include "flash.h"

// Tests the storage of the station list. Every start of the firmware is a process of its own, only the flash is shared between them.

#define CHECK(x)   ((x) ? (void)0 : fail(__LINE__, #x))
#define POWER_OFF  77                    ///< exit code after a simulated power failure
#define TOGGLES    600                   ///< changes of favourites, more than two journals hold
#define FAVOURITES 12                    ///< favourites of the test list
#define UMLAUTS    "Äther ÄÖÜ äöü ß é ñ" ///< 26 bytes

static const char *s_test; ///< name of the present test

static void fail(int line, const char *what)
{
    printf("FEHLER in %s, Zeile %d: %s\n", s_test, line, what);
    fflush(stdout);
    _exit(1);
}

static void power_off(void)
{
    _exit(POWER_OFF);
}

// Runs a function in a freshly started firmware, returns true if the power has failed meanwhile.
static bool boot(void (*fn)(long), long arg)
{
    fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0)
    {
        fn(arg);
        fflush(stdout);
        _exit(0);
    }
    int status;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) == POWER_OFF)
        return true;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
    {
        printf("Abbruch in %s mit %ld\n", s_test, arg);
        exit(1);
    }
    return false;
}

// Entry of a test list: umlauts, gaps, https, twelve favourites and texts of the greatest length.
static station_t sample(int list, int slot)
{
    station_t s = { 0 };
    if (slot % 7 == 3 || slot == 0 || slot == STATIONS_SLOTS - 1)
        return s;
    snprintf(s.short_name, sizeof s.short_name, "Säge %d.%d", list, slot);
    snprintf(s.name, sizeof s.name, "%s %d.%d", UMLAUTS, list, slot);
    snprintf(s.url, sizeof s.url, "%s://example.com/%d/%d?ü=%%20&a=\"b\"", slot % 2 ? "https" : "http", list, slot);
    if (slot % 7 == 5)
    {
        memset(s.short_name, 'k', sizeof s.short_name - 1);
        memset(s.name, 'n', sizeof s.name - 1);
        for (size_t i = strlen(s.url); i < sizeof s.url - 1; i++)
            s.url[i] = (char)('a' + (i + (size_t)slot) % 26);
    }
    if (slot % 7 == 6)
        memset(s.short_name, 0, sizeof s.short_name);
    if (slot % 7 == 1)
        memset(s.name, 0, sizeof s.name);
    s.preset = (slot % 5 == 1 || slot % 17 == 2) && list % 2;
    return s;
}

static void write_list(int list)
{
    CHECK(stations_replace_begin());
    for (int i = STATIONS_SLOTS - 1; i >= 0; i--)
    {
        const station_t s = sample(list, i);
        CHECK(stations_replace_put(i, &s));
    }
    CHECK(stations_replace_commit());
}

static bool is_list(int list)
{
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        const station_t want = sample(list, i);
        station_t s;
        CHECK(stations_read(i, &s));
        if (memcmp(&s, &want, sizeof s) != 0 || stations_used(i) != (want.url[0] != 0) || stations_favourite(i) != want.preset)
            return false;
    }
    return true;
}

static void builtin(long arg)
{
    station_t s;
    stations_init();
    CHECK(stations_count(false) == STATIONS_SLOTS && stations_count(true) == 0);
    for (int i = 0; i < STATIONS_SLOTS; i++)
        CHECK(stations_read(i, &s) && stations_check(&s) == STATION_OK && s.name[0] && s.short_name[0]);
    CHECK(!stations_read(-1, &s) && !stations_read(STATIONS_SLOTS, &s) && !s.url[0]);
}

static void store(long list)
{
    stations_init();
    write_list((int)list);
    CHECK(is_list((int)list));
}

static void compare(long list)
{
    stations_init();
    CHECK(is_list((int)list));
}

static void navigate(long list)
{
    char name[STATION_NAME_SIZE], short_name[STATION_SHORT_SIZE];
    stations_init();
    const int n = stations_count(false), f = stations_count(true);
    CHECK(f > FAVOURITES - 1);
    printf("  %d belegte Plätze, %d Favoriten\n", n, f);
    for (int fav = 0; fav < 2; fav++)
    {
        int last = -1;
        for (int i = 0; i < stations_count(fav); i++)
        {
            const int slot = stations_at(i, fav);
            CHECK(slot > last && stations_index(slot, fav) == i && stations_used(slot) && (!fav || stations_favourite(slot)));
            last = slot;
        }
        CHECK(stations_at(stations_count(fav), fav) == -1 && stations_at(-1, fav) == -1);
    }
    CHECK(stations_index(0, false) == -1 && stations_index(-1, false) == -1 && stations_index(STATIONS_SLOTS, false) == -1);
    int slot = stations_at(0, false);
    for (int i = 0; i < n; i++)
    {
        const int next = stations_step(slot, 1);
        CHECK(stations_index(next, false) == (i + 1) % n && stations_step(next, -1) == slot);
        slot = next;
    }
    CHECK(stations_step(0, 1) == stations_at(0, false) && stations_step(0, -1) == stations_at(n - 1, false));
    stations_name(6, name, short_name);
    CHECK(!short_name[0] && strncmp(name, UMLAUTS, strlen(UMLAUTS)) == 0);
    stations_name(8, name, short_name);
    CHECK(strcmp(name, short_name) == 0 && name[0]);
    stations_name(3, name, NULL);
    CHECK(!name[0]);
}

static void refuse(long list)
{
    station_t s = sample(1, 5);
    stations_init();
    CHECK(stations_check(&s) == STATION_OK);
    s.name[3] = '\n';
    CHECK(stations_check(&s) != STATION_OK);
    s = sample(1, 5);
    s.short_name[0] = 0x7F;
    CHECK(stations_check(&s) != STATION_OK);
    s = sample(1, 5);
    s.url[sizeof s.url - 1] = 'x';
    CHECK(stations_check(&s) != STATION_OK);
    s = sample(1, 5);
    strcpy(s.url, "ftp://example.com/");
    CHECK(stations_check(&s) != STATION_OK);
    strcpy(s.url, "http://");
    CHECK(stations_check(&s) != STATION_OK);
    s.url[0] = 0;
    CHECK(stations_check(&s) != STATION_OK);
    memset(&s, 0, sizeof s);
    CHECK(stations_check(&s) == STATION_OK);
    s.preset = true;
    CHECK(stations_check(&s) != STATION_OK);
    s = sample(1, 5);
    CHECK(!stations_replace_put(5, &s) && !stations_replace_commit());
    CHECK(stations_replace_begin() && !stations_replace_begin());
    CHECK(stations_replace_put(5, &s) && !stations_replace_put(5, &s) && !stations_replace_put(-1, &s) && !stations_replace_put(STATIONS_SLOTS, &s));
    CHECK(!stations_replace_commit() && is_list((int)list));
    CHECK(stations_replace_begin());
    stations_replace_cancel();
    static const char *const broken[] = { "\xC0\xAF", "\xC3", "\xC3x", "\x80", "\xE0\x80\xAF", "\xED\xA0\x80", "\xF0\x80\x80\x80", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xE2\x82", "\xFF" };
    static const char *const valid[] = { "\xC3\xA4", "\xE2\x82\xAC", "\xED\x9F\xBF", "\xEE\x80\x80", "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF" };
    for (size_t i = 0; i < sizeof broken / sizeof broken[0]; i++)
    {
        s = sample(1, 5);
        snprintf(s.name, sizeof s.name, "a%s", broken[i]);
        CHECK(stations_check(&s) == STATION_NAME_CHARS && !stations_write(5, &s));
    }
    for (size_t i = 0; i < sizeof valid / sizeof valid[0]; i++)
    {
        s = sample(1, 5);
        snprintf(s.name, sizeof s.name, "a%s", valid[i]);
        CHECK(stations_check(&s) == STATION_OK);
    }
    CHECK(is_list((int)list) && !stations_write(-1, &s) && !stations_write(STATIONS_SLOTS, &s));
    CHECK(is_list((int)list) && !stations_set_favourite(3, true) && !stations_set_favourite(-1, true));
}

static void toggle(long count)
{
    const int slot = stations_at((int)(count * 13 % 58), false);
    const unsigned generation = stations_generation();
    const bool on = !stations_favourite(slot);
    CHECK(stations_set_favourite(slot, on) && stations_favourite(slot) == on && stations_generation() != generation);
}

static void toggles(long restart)
{
    station_t s;
    bool want[STATIONS_SLOTS];
    stations_init();
    for (int i = 0; i < STATIONS_SLOTS; i++)
        want[i] = stations_favourite(i);
    for (long i = 0; i < TOGGLES; i++)
    {
        toggle(i);
        want[stations_at((int)(i * 13 % 58), false)] ^= true;
    }
    if (restart)
        stations_init();
    for (int i = 0; i < STATIONS_SLOTS; i++)
        CHECK(stations_favourite(i) == want[i] && stations_read(i, &s) && s.preset == want[i]);
}

static void interrupted_store(long steps)
{
    stations_init();
    flash_power_off_after(steps, power_off);
    write_list(2);
}

static void old_or_new(long expect)
{
    stations_init();
    CHECK(is_list(expect ? 2 : 1));
}

static void interrupted_toggle(long steps)
{
    stations_init();
    flash_power_off_after(steps, power_off);
    CHECK(stations_set_favourite(4, true));
}

// The favourite is either stored or not, everything else stays as it was, and it can be stored afterwards.
static void after_toggle(long unused)
{
    stations_init();
    const bool on = stations_favourite(4);
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        station_t want = sample(1, i), s;
        want.preset = i == 4 ? on : want.preset;
        CHECK(stations_read(i, &s) && memcmp(&s, &want, sizeof s) == 0);
    }
    CHECK(stations_set_favourite(4, !on) && stations_favourite(4) == !on);
    stations_init();
    CHECK(stations_favourite(4) == !on);
}

static void fill_journal(long entries)
{
    stations_init();
    write_list(1);
    for (long i = 0; i < entries; i++)
        CHECK(stations_set_favourite(5, !stations_favourite(5)));
}

// Swaps the ends and moves everything in between.
static int moved_from(int slot)
{
    return (slot * 3 + 5) % STATIONS_SLOTS;
}

static void reorder(void)
{
    uint8_t order[STATIONS_SLOTS];
    for (int i = 0; i < STATIONS_SLOTS; i++)
        order[i] = (uint8_t)moved_from(i);
    CHECK(stations_reorder(order));
}

static void change(long unused)
{
    station_t s, want;
    uint8_t order[STATIONS_SLOTS] = { 0 };
    stations_init();
    CHECK(!stations_reorder(order));
    CHECK(stations_set_favourite(4, true));
    reorder();
    stations_init();
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        want = sample(1, moved_from(i));
        want.preset |= moved_from(i) == 4;
        CHECK(stations_read(i, &s) && memcmp(&s, &want, sizeof s) == 0 && stations_favourite(i) == want.preset);
    }
    write_list(1);
    want = sample(2, 11);
    want.preset = true;
    CHECK(stations_write(3, &want) && stations_favourite(3));
    memset(&s, 0, sizeof s);
    CHECK(stations_write(4, &s) && !stations_used(4));
    stations_init();
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        const station_t expected = i == 3 ? want : i == 4 ? (station_t){ 0 }
                                                          : sample(1, i);
        CHECK(stations_read(i, &s) && memcmp(&s, &expected, sizeof s) == 0);
    }
}

// A complete list that waits for its commit gives way to every other change of the whole list, an incomplete one does not.
static void give_way(long unused)
{
    station_t s = sample(1, 5);
    stations_init();
    write_list(1);
    for (int round = 0; round < 3; round++)
    {
        CHECK(stations_replace_begin());
        for (int i = 0; i < STATIONS_SLOTS; i++)
        {
            CHECK(!stations_write(5, &s));
            const station_t other = sample(2, i);
            CHECK(stations_replace_put(i, &other));
        }
        if (round == 0)
            CHECK(stations_write(5, &s));
        else if (round == 1)
            reorder();
        else
            CHECK(stations_replace_begin() && !stations_replace_begin());
        CHECK(!stations_replace_commit());
        if (round == 1)
            write_list(1);
        CHECK(is_list(1));
    }
}

static void interrupted_change(long steps)
{
    stations_init();
    flash_power_off_after(steps, power_off);
    reorder();
}

static bool is_moved(void)
{
    station_t s;
    for (int i = 0; i < STATIONS_SLOTS; i++)
    {
        const station_t want = sample(1, moved_from(i));
        CHECK(stations_read(i, &s));
        if (memcmp(&s, &want, sizeof s) != 0)
            return false;
    }
    return true;
}

// The very last byte may be complete although the power has failed while it was written.
static void old_or_moved(long expect)
{
    stations_init();
    CHECK(is_moved() || (!expect && is_list(1)));
}

static void empty(long unused)
{
    const station_t s = { 0 };
    stations_init();
    CHECK(stations_replace_begin());
    for (int i = 0; i < STATIONS_SLOTS; i++)
        CHECK(stations_replace_put(i, &s));
    CHECK(stations_replace_commit());
    stations_init();
    CHECK(stations_count(false) == 0 && stations_at(0, false) == -1 && stations_step(7, 1) == 7 && stations_step(7, -1) == 7);
}

static void test(const char *name)
{
    s_test = name;
    printf("%s\n", name);
}

static uint8_t s_before[FLASH_SIZE]; ///< content of the flash before a power failure

static void test_contents(void)
{
    test("Eingebaute Liste auf leerem Flash");
    boot(builtin, 0);
    memcpy(s_before, g_flash, FLASH_SIZE);
    boot(builtin, 0);
    CHECK(memcmp(s_before, g_flash, FLASH_SIZE) == 0);

    test("Liste mit Umlauten, Lücken, https und Favoriten über Neustarts");
    for (long i = 1; i <= 5; i++)
    {
        boot(store, i);
        boot(compare, i);
    }
    boot(navigate, 5);

    test("Unzulässige Einträge und unvollständige Listen");
    boot(refuse, 5);
    boot(compare, 5);

    test("Bearbeiten, leeren und umordnen");
    boot(store, 1);
    boot(change, 0);
    boot(give_way, 0);
    boot(store, 5);

    test("Favoriten über das Ende des Protokolls hinaus");
    boot(toggles, 0);
    boot(toggles, 1);

    test("Beschädigter Inhalt und leere Liste");
    for (int i = 0; i < FLASH_SIZE; i++)
        g_flash[i] = (uint8_t)rand();
    boot(builtin, 0);
    memset(g_flash, 0, FLASH_SIZE);
    boot(builtin, 0);
    boot(empty, 0);
}

// Calls a function with a power failure at different steps until it completes. Every part takes its own share of the steps.
static void cut_everywhere(void (*interrupted)(long), void (*after)(long), int part, int parts, long fine, long stride)
{
    long number = 0, cut = 0;
    for (long i = 0;; i += i < fine || i > 24600 ? 1 : stride)
    {
        if (number++ % parts != part)
            continue;
        memcpy(g_flash, s_before, FLASH_SIZE);
        const bool off = boot(interrupted, i);
        boot(after, !off);
        if (interrupted == interrupted_store)
        {
            boot(interrupted, -1);
            boot(after, 1);
        }
        if (!off)
            break;
        cut++;
    }
    printf("  %ld Zeitpunkte\n", cut);
}

static void test_replace(int part, int parts)
{
    test("Stromausfall beim Ersetzen, danach gilt die alte Liste, ohne Ausfall die neue");
    boot(store, 1);
    memcpy(s_before, g_flash, FLASH_SIZE);
    cut_everywhere(interrupted_store, old_or_new, part, parts, 8, 7);
}

static void test_change(void)
{
    test("Stromausfall beim Umordnen, danach gilt eine der beiden Listen vollständig");
    boot(store, 1);
    memcpy(s_before, g_flash, FLASH_SIZE);
    cut_everywhere(interrupted_change, old_or_moved, 0, 1, 8, 61);
}

static void test_favourite(int full)
{
    test(full ? "Stromausfall beim Favoriten mit vollem Protokoll" : "Stromausfall beim Favoriten");
    boot(fill_journal, full ? 254 : 8);
    memcpy(s_before, g_flash, FLASH_SIZE);
    cut_everywhere(interrupted_toggle, after_toggle, 0, 1, 32, 97);
}

// Arguments: number of this part and number of all parts, which can run at the same time.
int main(int argc, char **argv)
{
    const int part = argc == 3 ? atoi(argv[1]) : 0, parts = argc == 3 ? atoi(argv[2]) : 1;
    flash_create();
    test_replace(part, parts);
    memset(g_flash, 0xFF, FLASH_SIZE);
    if (part == 0)
        test_contents();
    memset(g_flash, 0xFF, FLASH_SIZE);
    if (part == parts - 1)
        test_favourite(0);
    memset(g_flash, 0xFF, FLASH_SIZE);
    if (part == parts / 4)
        test_change();
    memset(g_flash, 0xFF, FLASH_SIZE);
    if (part == parts / 2)
        test_favourite(1);
    return 0;
}
