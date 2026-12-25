/*
 * frank-spectrum: a file by HTTP or HTTPS (see remote.h). The card does the TLS, and checks no certificate.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "disk.h"
#include "remote.h"
#include "talk.h"

void (*remote_progress)(uint32_t, uint32_t);
enum { URL = 1024, SILENT = 20000 };

/* one answer; to: where it is instead, if it is elsewhere */
static bool one(const char *url, heap_t *h, char *to)
{
    char host[128], *line = disk_malloc(URL + 256);
    const bool tls = !strncasecmp(url, "https://", 8);
    const char *const at = url + (tls ? 8 : 7), *path = at + strcspn(at, "/?");
    int port = tls ? 443 : 80, status = 0, s = -1;
    long all = -1, chunk = 0;
    bool chunks = false, ok = false;
    *to = 0;
    if (!line) return talk_fail("No memory for it");
    if ((!tls && strncasecmp(url, "http://", 7)) || path - at >= (int)sizeof host) { talk_fail("Not an address: %.60s", url); goto done; }
    snprintf(host, sizeof host, "%.*s", (int)(path - at), at);
    if (strchr(host, ':')) { port = atoi(strchr(host, ':') + 1); *strchr(host, ':') = 0; }
    if ((s = talk_open(tls ? NET_TLS : NET_TCP, host, port)) < 0) goto done;
    snprintf(line, URL + 256, "GET %s%s HTTP/1.0\r\nHost: %s\r\nUser-Agent: Mozilla/5.0 (ZX Spectrum)\r\nAccept: */*\r\nConnection: close\r\n\r\n",
             *path == '/' ? "" : "/", path, host);
    if (!talk_send(s, line, strlen(line)) || !talk_line(s, line, URL, 30000)) goto done;
    if (sscanf(line, "HTTP/%*s %d", &status) != 1) { talk_fail("%.60s: that is no web server", host); goto done; }
    for (;;) {
        if (!talk_line(s, line, URL, SILENT)) goto done;
        if (!*line) break;
        if (!strncasecmp(line, "Content-Length:", 15)) all = atol(line + 15);
        if (!strncasecmp(line, "Transfer-Encoding:", 18) && strstr(line + 18, "chunked")) chunks = true;
        if (!strncasecmp(line, "Location:", 9) && status / 100 == 3) {
            const char *v = line + 9 + strspn(line + 9, " ");
            if (*v == '/' && v[1] == '/') snprintf(to, URL, "%s%s", tls ? "https:" : "http:", v);
            else if (*v == '/') snprintf(to, URL, "%.*s%s", (int)(path - url), url, v);
            else snprintf(to, URL, "%s", v);
        }
    }
    if (*to) { ok = true; goto done; }
    if (status != 200) { talk_fail(status == 404 ? "%.60s does not have it any more" : "%.60s refuses: %d", host, status); goto done; }
    if (all > REMOTE_MOST) { talk_fail("It is too big: %ld KB", all / 1024); goto done; }
    if (all > 0 && !chunks) { if (!(h->p = disk_malloc((size_t)all + 1))) { talk_fail("No memory for it"); goto done; } h->room = (size_t)all + 1; }
    for (;;) {
        uint8_t b[1024];
        size_t most = sizeof b;
        int k;
        if (chunks && !chunk) {
            if (!talk_line(s, line, URL, SILENT)) goto done;
            if (!*line && !talk_line(s, line, URL, SILENT)) goto done;      /* the end of the one before */
            if ((chunk = strtol(line, NULL, 16)) <= 0) { ok = !chunk; break; }
        }
        if (chunks && most > (size_t)chunk) most = (size_t)chunk;
        if (!chunks && all >= 0 && most > (size_t)all - h->n) most = (size_t)all - h->n;
        if (!most) { ok = true; break; }
        k = talk_some(s, b, most, SILENT);
        if (k < 0) goto done;
        if (!k) { ok = !chunks && all < 0; if (!ok) talk_fail("%.60s hung up in the middle", host); break; }
        if (h->n + (size_t)k > REMOTE_MOST) { talk_fail("It is too big"); goto done; }
        if (!heap_add(h, b, (size_t)k)) goto done;
        if (chunks) chunk -= k;
        if (remote_progress) remote_progress((uint32_t)h->n, all > 0 ? (uint32_t)all : 0);
    }
done:
    net_close(s);
    free(line);
    return ok;
}

uint8_t *http_get(const char *url, uint32_t *size)
{
    heap_t h = { 0 };
    char *const at = disk_malloc(2 * URL), *const to = at + URL;
    if (!at) { talk_fail("No memory for it"); return NULL; }
    snprintf(at, URL, "%s", url);
    for (int i = 0; i < 6; i++) {
        if (!one(at, &h, to)) break;
        if (!*to) {
            if (!h.p && !heap_add(&h, "", 0)) break;
            h.p[h.n] = 0;
            *size = (uint32_t)h.n;
            free(at);
            return h.p;
        }
        if (i == 5) talk_fail("It is sent from one place to another");
        memcpy(at, to, URL);
    }
    free(at);
    free(h.p);
    return NULL;
}
