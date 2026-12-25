/*
 * frank-spectrum: folders and files on the internet (see remote.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The catalogue is pico-speccy's: https://drewpo28.github.io/pico-spec-catalog, made of files. /sites.tsv has
 * "ID NAME" lines; /ID/SLUG.tsv a folder's: "D NAME 0 ..." and "F NAME SIZE URL", with tabs. How a folder's
 * path becomes its SLUG is after its HttpCatalogFs.cpp.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "disk.h"
#include "remote.h"
#include "talk.h"

#ifndef CATALOGUE
#define CATALOGUE "https://drewpo28.github.io/pico-spec-catalog"
#endif
enum { KEPT = 8, URL = 1024 };
static const char *servers = "";
static struct { char url[400], *text; unsigned used; } *kept;       /* the lists that were read last: going back is quick */
static unsigned uses;

void remote_servers(const char *text) { servers = text ? text : ""; }

void url_decode(char *s)
{
    char *to = s;
    for (; *s; s++) {
        unsigned v;
        if (*s == '%' && isxdigit((uint8_t)s[1]) && isxdigit((uint8_t)s[2]) && sscanf(s + 1, "%2x", &v) == 1) { *to++ = (char)v; s += 2; }
        else *to++ = *s;
    }
    *to = 0;
}

bool server_parse(const char *url, server_t *s)
{
    char t[400], *at, *path, *colon;
    memset(s, 0, sizeof *s);
    s->sftp = !strncasecmp(url, "sftp://", 7) || !strncasecmp(url, "ssh://", 6);
    if (!s->sftp && strncasecmp(url, "ftp://", 6)) return false;
    snprintf(t, sizeof t, "%s", strstr(url, "://") + 3);
    if ((path = strchr(t, '/'))) *path++ = 0;
    at = strrchr(t, '@');
    if (at) {
        *at++ = 0;
        if ((colon = strchr(t, ':'))) { *colon++ = 0; snprintf(s->password, sizeof s->password, "%s", colon); url_decode(s->password); }
        snprintf(s->user, sizeof s->user, "%s", t);
        url_decode(s->user);
    } else at = t;
    s->port = s->sftp ? 22 : 21;
    if ((colon = strchr(at, ':'))) { *colon++ = 0; s->port = atoi(colon); }
    snprintf(s->host, sizeof s->host, "%.127s", at);
    snprintf(s->path, sizeof s->path, "%.255s", path ? path : "");
    url_decode(s->path);
    return s->host[0] && s->port > 0;
}

/* the server called that, and the path there of what is under it */
static bool find_server(const char *path, server_t *s, char *full, size_t n)
{
    const size_t k = strcspn(path, "/");
    for (const char *p = servers; *p; p += strcspn(p, "\n"), p += *p == '\n') {
        char line[480];
        const char *url;
        snprintf(line, sizeof line, "%.*s", (int)strcspn(p, "\r\n"), p);
        if (!(url = strstr(line, "ftp://")) && !(url = strstr(line, "ssh://"))) continue;
        if (url > line && url[-1] == 's') url--;
        size_t name = (size_t)(url - line);
        while (name && line[name - 1] == ' ') name--;
        if (name != k || strncmp(line, path, k) || !server_parse(url, s)) continue;
        snprintf(full, n, "%s%s%s", s->path, path[k] && s->path[0] && s->path[strlen(s->path) - 1] != '/' ? "/" : "", path[k] ? path + k + 1 : "");
        return true;
    }
    return false;
}

static const char *list_text(const char *url)       /* it stays ours */
{
    int i, oldest = 0;
    uint32_t size;
    char *text;
    if (!kept) { if (!(kept = disk_malloc(KEPT * sizeof *kept))) { talk_fail("No memory for it"); return NULL; } memset(kept, 0, KEPT * sizeof *kept); }
    for (i = 0; i < KEPT; i++) {
        if (kept[i].text && !strcmp(kept[i].url, url)) { kept[i].used = ++uses; return kept[i].text; }
        if (kept[i].used < kept[oldest].used) oldest = i;
    }
    if (!(text = (char *)http_get(url, &size))) return NULL;
    free(kept[oldest].text);
    kept[oldest].text = text;
    kept[oldest].used = ++uses;
    snprintf(kept[oldest].url, sizeof kept[oldest].url, "%s", url);
    return text;
}

static void slug(const char *path, char *s, size_t n)
{
    uint32_t h = 2166136261u;
    size_t k = 0;
    bool lossy = false;
    if (!*path) { snprintf(s, n, "_root"); return; }
    for (; *path; path++) {
        const uint8_t c = (uint8_t)*path;
        h = (h ^ c) * 16777619u;
        const bool good = (c < 128 && isalnum(c)) || c == '.' || c == '_' || c == '-';
        if (!good && c != '/') lossy = true;
        if (k + 10 < n) s[k++] = c == '/' ? '~' : good ? (char)c : '_';
    }
    s[k] = 0;
    if (lossy) snprintf(s + k, n - k, "-%08lx", (unsigned long)h);
}

/* the places in the catalogue whose files no Spectrum here can use */
static bool foreign(const char *id)
{
    static const char *const ids[] = { "alf", "tslabs", "atm", "vgm", "zxtunes", "nextdb", "sam", "ep" };
    for (unsigned i = 0; i < sizeof ids / sizeof *ids; i++) if (!strcmp(ids[i], id)) return true;
    return false;
}

/* a line's fields; the text is not changed */
static bool fields(const char **p, char *f[4], char *line, size_t n)
{
    if (!**p) return false;
    const size_t k = strcspn(*p, "\n");
    snprintf(line, n, "%.*s", (int)k, *p);
    line[strcspn(line, "\r")] = 0;
    *p += k + ((*p)[k] == '\n');
    for (int i = 0; i < 4; i++) {
        f[i] = line;
        line += strcspn(line, "\t");
        if (*line) *line++ = 0;
    }
    return true;
}

/* what stands last in it is the file's name, also in "...?id=5&fn=/NAME" */
static void file_name(const char *url, char *name, size_t n)
{
    const char *const s = strrchr(url, '/');
    snprintf(name, n, "%s", s ? s + 1 : url);
    url_decode(name);
    for (char *p = name; *p; p++) if ((uint8_t)*p < 32 || strchr("\\/:*?\"<>|", *p)) *p = '_';
}

bool remote_list(const char *path, remote_each_t each, void *ctx)
{
    char *f[4], *const line = disk_malloc(2 * URL + 400), *const name = line + URL, *const url = name + URL;
    const char *p, *id = NULL;
    server_t *const s = disk_malloc(sizeof *s);
    char place[64], full[400];
    bool ok = false;
    if (!line || !s) { talk_fail("No memory for it"); goto done; }
    path += path[4] == '/' ? 5 : 4;         /* net: */
    if (!*path) {
        for (p = servers; *p; p += strcspn(p, "\n"), p += *p == '\n') {
            char *at;
            snprintf(line, URL, "%.*s", (int)strcspn(p, "\r\n"), p);
            if ((at = strstr(line, " ftp://")) || (at = strstr(line, " sftp://")) || (at = strstr(line, " ssh://"))) { *at = 0; each(ctx, line, NULL, 0, NULL); }
        }
    } else if (find_server(path, s, full, sizeof full)) {
        ok = s->sftp ? sftp_list(s, full, each, ctx) : ftp_list(s, full, each, ctx);
        goto done;
    }
    if (!(p = list_text(CATALOGUE "/sites.tsv"))) goto done;
    snprintf(place, sizeof place, "%.*s", (int)strcspn(path, "/"), path);
    while (fields(&p, f, line, URL)) {
        if (!*f[1] || foreign(f[0])) continue;
        if (!*path) each(ctx, f[1], NULL, 0, NULL);
        else if (!strcmp(f[1], place)) { id = f[0]; break; }
    }
    if (!*path) { ok = true; goto done; }
    if (!id) { talk_fail("There is no %s any more", place); goto done; }
    path += strcspn(path, "/");
    if (*path) path++;
    snprintf(url, 400, CATALOGUE "/%s/", id);
    slug(path, url + strlen(url), 390 - strlen(url));
    strcat(url, ".tsv");
    if (!(p = list_text(url))) goto done;
    while (fields(&p, f, line, URL)) {
        if (*f[0] == 'D') each(ctx, f[1], NULL, 0, NULL);
        else if (*f[0] == 'F') { file_name(f[3], name, 128); each(ctx, f[1], name, (uint32_t)strtoul(f[2], NULL, 10), f[3]); }
    }
    ok = true;
done:
    free(line);
    free(s);
    return ok;
}

uint8_t *remote_get(const char *path, const char *from, uint32_t *size)
{
    char *const t = disk_malloc(3 * URL + 400);
    server_t *const s = disk_malloc(sizeof *s);
    uint8_t *d = NULL;
    if (!t || !s) talk_fail("No memory for it");
    else if (path[4] == '/' && find_server(path + 5, s, t, 400)) {
        const size_t k = strlen(t);
        snprintf(t + k, URL, "%s%s", k && t[k - 1] != '/' ? "/" : "", from);
        d = s->sftp ? sftp_get(s, t, size) : ftp_get(s, t, size);
    } else {                                /* spaces and Cyrillic letters need their %; what has it keeps it */
        char *to = t;
        if (!strstr(from, "://")) to += snprintf(to, 80, CATALOGUE "/");
        for (; *from && to < t + 3 * URL; from++)
            if ((uint8_t)*from <= 32 || (uint8_t)*from > 126) to += snprintf(to, 4, "%%%02X", (uint8_t)*from);
            else *to++ = *from;
        *to = 0;
        d = http_get(t, size);
    }
    free(t);
    free(s);
    return d;
}
