/*
 * frank-spectrum: what the Netcard is good for beside ZX Net: ZiFi, the browser's archives and servers, the time
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "disk.h"
#include "frank/platform.h"
#include "frank/psram.h"
#include "frank/rtc.h"
#include "netcard.h"
#include "pico/rand.h"
#include "pico/stdlib.h"
#include "remote.h"
#include "talk.h"
#include "zifi.h"

#define SERVERS "/spectrum/servers.txt"
#define KNOWN "/spectrum/known_hosts.txt"

/* ---- the time: a clock chip's until the internet says it. It is the local one, as FAT and the chip have it. ---- */

static uint64_t seconds;                    /* since 1970, of now = 0; 0: nobody knows */
static uint32_t asked, got;                 /* ms */
static bool from_net;
static int zone_was, sock = -1;
static frank_rtc_t chip;

static int64_t days_of(int y, int m, int d)     /* since 1970; March is the first month here */
{
    const int yy = m <= 2 ? y - 1 : y, mm = (m + 9) % 12;
    return 365ll * yy + yy / 4 - yy / 100 + yy / 400 + (mm * 153 + 2) / 5 + d - 1 - 719468;
}

bool clock_now(zifi_time_t *t)
{
    if (!seconds) return false;
    const uint64_t s = seconds + time_us_64() / 1000000;
    const int64_t z = (int64_t)(s / 86400) + 719468;
    const int era = (int)(z / 146097), doe = (int)(z % 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    t->day = doy - (153 * mp + 2) / 5 + 1;
    t->month = mp < 10 ? mp + 3 : mp - 9;
    t->year = yoe + era * 400 + (t->month <= 2);
    t->hour = (int)(s % 86400 / 3600);
    t->minute = (int)(s % 3600 / 60);
    t->second = (int)(s % 60);
    return true;
}

DWORD get_fattime(void)
{
    zifi_time_t t;
    if (!clock_now(&t) || t.year < 1980) return (DWORD)(2026 - 1980) << 25 | 1u << 21 | 1u << 16;
    return (DWORD)(t.year - 1980) << 25 | (DWORD)t.month << 21 | (DWORD)t.day << 16 | (DWORD)t.hour << 11 | (DWORD)t.minute << 5 | (DWORD)t.second / 2;
}

static int zone(void) { return (cfg.zone - ZONE_UTC) * 1800; }
const char *zone_text(int v)
{
    static char t[16];
    const int m = (v - ZONE_UTC) * 30, a = m < 0 ? -m : m;
    snprintf(t, sizeof t, m ? "UTC%c%d:%02d" : "UTC", m < 0 ? '-' : '+', a / 60, a % 60);
    return t;
}

const char *clock_text(void)
{
    static char s[48];
    zifi_time_t t;
    if (!clock_now(&t)) return "Not known";
    snprintf(s, sizeof s, "%d-%02d-%02d %02d:%02d, %s", t.year, t.month, t.day, t.hour, t.minute, from_net ? "internet" : "clock chip");
    return s;
}

static void chip_set(void)
{
    zifi_time_t t;
    if (chip.chip == FRANK_RTC_NONE || !clock_now(&t)) return;
    const frank_rtc_time_t r = { (uint16_t)t.year, (uint8_t)t.month, (uint8_t)t.day, (uint8_t)t.hour, (uint8_t)t.minute, (uint8_t)t.second };
    frank_rtc_set(&chip, &r);
}

/* NTP: 48 bytes there and back; the seconds since 1900 are at 40 */
static void clock_tick(uint32_t ms)
{
    uint8_t p[48];
    if (from_net && zone_was != cfg.zone) { seconds += (int64_t)(cfg.zone - zone_was) * 1800; zone_was = cfg.zone; chip_set(); }
    if (sock >= 0) {
        const bool late = ms - asked > 10000;
        if (net_recv(sock, p, sizeof p) == sizeof p && (p[0] & 7) == 4 && p[1] >= 1 && p[1] <= 15) {
            uint64_t s = (uint64_t)p[40] << 24 | (uint32_t)p[41] << 16 | (uint32_t)p[42] << 8 | p[43];
            if (!(s >> 31)) s += 1ull << 32;                                /* after February 2036 */
            seconds = s - 2208988800u + (uint64_t)(int64_t)zone() - time_us_64() / 1000000;
            zone_was = cfg.zone;
            from_net = true;
            got = ms;
            chip_set();
            printf("clock: %s\n", clock_text());
        } else if (!late && net_state(sock) >= 0) return;
        net_close(sock);
        sock = -1;
        return;
    }
    if (!cfg.net_clock || !netcard_joined() || (from_net && ms - got < 24 * 3600000u) || (asked && ms - asked < 30000)) return;
    memset(p, 0, sizeof p);
    p[0] = 0x23;                            /* version 4, a client */
    asked = ms ? ms : 1;
    if ((sock = net_open(NET_UDP, "pool.ntp.org", 123, 1024)) >= 0) net_send(sock, p, sizeof p);
}

/* ---- one's own servers: lines of "NAME URL" ---- */

static char *servers;
void servers_load(void)
{
    enum { MOST = 8192 };
    FIL f;
    UINT n = 0;
    if (!servers && !(servers = frank_psram_malloc(MOST))) return;
    if (f_open(&f, SERVERS, FA_READ) == FR_OK) {
        if (f_read(&f, servers, MOST - 1, &n) != FR_OK) n = 0;
        f_close(&f);
    }
    servers[n] = 0;
    remote_servers(servers);
}

/* how long the name in this line is; 0: there is no server in it */
static size_t name_length(const char *p)
{
    const char *const at = strstr(p, "://");
    size_t n;
    if (!at || at >= p + strcspn(p, "\r\n")) return 0;
    for (n = (size_t)(at - p); n && p[n - 1] != ' '; n--) { }
    while (n && p[n - 1] == ' ') n--;
    return n;
}

int servers_name(int i, char *name, size_t n)       /* how many there are */
{
    int k = 0;
    for (const char *p = servers ? servers : ""; *p; p += strcspn(p, "\n"), p += *p == '\n') {
        const size_t l = name_length(p);
        if (l && k++ == i) snprintf(name, n, "%.*s", (int)l, p);
    }
    return k;
}

bool servers_add(const char *name, const char *url)
{
    FIL f;
    bool ok;
    f_mkdir("/spectrum");
    if (f_open(&f, SERVERS, FA_WRITE | FA_OPEN_APPEND) != FR_OK) return false;
    ok = f_printf(&f, "%s%s %s\n", servers && *servers && servers[strlen(servers) - 1] != '\n' ? "\n" : "", name, url) > 0;
    ok = f_close(&f) == FR_OK && ok;
    servers_load();
    return ok;
}

/* the others are written to a new file first: a card pulled out leaves one of the two */
bool servers_forget(const char *name)
{
    FIL f;
    bool ok = true;
    const size_t k = strlen(name);
    if (!servers || f_open(&f, SERVERS ".new", FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    for (const char *p = servers; *p; ) {
        const size_t n = strcspn(p, "\n") + (p[strcspn(p, "\n")] == '\n');
        UINT put = 0;
        const bool this_one = name_length(p) == k && !strncmp(p, name, k);
        if (!this_one) ok &= f_write(&f, p, n, &put) == FR_OK && put == n;
        p += n;
    }
    ok &= f_close(&f) == FR_OK;
    if (!ok) { f_unlink(SERVERS ".new"); return false; }
    f_unlink(SERVERS);
    ok = f_rename(SERVERS ".new", SERVERS) == FR_OK;
    servers_load();
    return ok;
}

/* The first time a server's key is written down; from then on it must be that one. */
static bool trust(const char *host, const char *key)
{
    FIL f;
    char line[300];
    const size_t k = strlen(host);
    bool ok;
    if (f_open(&f, KNOWN, FA_READ) == FR_OK) {
        while (f_gets(line, sizeof line, &f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (strncmp(line, host, k) || line[k] != ' ') continue;
            f_close(&f);
            return !strcmp(line + k + 1, key);
        }
        f_close(&f);
    }
    if (f_open(&f, KNOWN, FA_WRITE | FA_OPEN_APPEND) != FR_OK) return false;
    ok = f_printf(&f, "%s %s\n", host, key) > 0;
    printf("sftp: %s has the key %s\n", host, key);
    return f_close(&f) == FR_OK && ok;
}

uint32_t ssh_random(void) { return get_rand_32(); }

/* ---- */

bool online_there(void) { return card_on() && card_pins_ok(cfg.card) && cfg.card != 1; }

void online_tick(uint32_t ms)
{
    zifi_time_t t;
    zifi_tick(ms, wifi_name, clock_now(&t) ? &t : NULL);
    clock_tick(ms);
}

static bool console_wait(void)
{
    frank_watchdog_feed();
    card_tick();
    sleep_ms(1);
    return true;
}
static void entry(void *ctx, const char *name, const char *file, uint32_t size, const char *from)
{
    int *const n = ctx;
    if (++*n <= 20) printf(file ? "  %s (%s, %lu, %s)\n" : "  %s/\n", name, file, (unsigned long)size, from);
}
static void cmd_online(const char *a)
{
    const uint32_t start = to_ms_since_boot(get_absolute_time());
    int n = 0;
    printf("online: %s; clock: %s; zifi: %s; %lu bytes bad\n", card_text(), clock_text(), zifi_text(), (unsigned long)card_bad());
    if (strncmp(a, "net:", 4)) return;
    bool (*const was)(void) = talk_wait;
    void (*const progress)(uint32_t, uint32_t) = remote_progress;
    char *const from = strstr(a, " | ");
    bool ok;
    uint32_t size = 0;
    talk_wait = console_wait;
    remote_progress = NULL;
    netcard_fast(true);
    if (from) {
        uint8_t *d;
        *from = 0;
        d = remote_get(a, from + 3, &size);
        ok = d != NULL;
        free(d);
    } else ok = remote_list(a, entry, &n);
    netcard_fast(false);
    printf("online: %s; %d entries, %lu bytes, %lu ms, %lu bytes bad\n", ok ? "ok" : talk_why, n, (unsigned long)size,
           (unsigned long)(to_ms_since_boot(get_absolute_time()) - start), (unsigned long)card_bad());
    talk_wait = was;
    remote_progress = progress;
}

void online_init(void)
{
    frank_rtc_time_t t;
    bool lost = true;
    sftp_trust = trust;
    servers_load();
    if (frank_rtc_init_board(&chip) != FRANK_RTC_NONE && frank_rtc_read(&chip, &t, &lost) && !lost && t.year >= 2026)
        seconds = (uint64_t)days_of(t.year, t.mon, t.day) * 86400 + t.hour * 3600u + t.min * 60u + t.sec - time_us_64() / 1000000;
    frank_console_add("online", cmd_online, "[net:[/PLACE[/FOLDER]][ | FILE]]: what is on the internet there; alone: the time, ZiFi, the card");
}
