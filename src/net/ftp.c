/*
 * frank-spectrum: one's own FTP server (see remote.h): passive, binary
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

enum { SILENT = 20000 };

/* the answer's number, its text in line; many lines are one answer */
static int answer(int s, char *line, size_t n)
{
    int code = 0;
    do if (!talk_line(s, line, n, SILENT)) return -1;
    while (sscanf(line, "%3d", &code) != 1 || code < 100 || line[3] == '-');
    return code;
}

static int ask(int s, char *line, size_t n, const char *command, const char *what)
{
    char t[420];
    if (strpbrk(what, "\r\n")) { talk_fail("That name cannot be asked for"); return -1; }
    snprintf(t, sizeof t, "%s%s%s\r\n", command, *what ? " " : "", what);
    return talk_send(s, t, strlen(t)) ? answer(s, line, n) : -1;
}

static int login(const server_t *v, char *line, size_t n)
{
    const int s = talk_open(NET_TCP, v->host, v->port);
    int r;
    if (s < 0) return -1;
    if ((r = answer(s, line, n)) == 220) r = ask(s, line, n, "USER", v->user[0] ? v->user : "anonymous");
    if (r == 331) r = ask(s, line, n, "PASS", v->user[0] ? v->password : "guest@");
    if (r == 230 && (r = ask(s, line, n, "TYPE", "I")) / 100 == 2) return s;
    if (r > 0) talk_fail(r == 530 ? "%.50s: wrong name or password" : "%.50s: %.30s", v->host, line);
    net_close(s);
    return -1;
}

/* the second connection, at a port that the server names. Its address is not taken from there: behind a router it is wrong. */
static int passive(int s, const server_t *v, char *line, size_t n)
{
    int a[6], port = 0;
    char *p;
    if (ask(s, line, n, "PASV", "") == 227 && (p = strchr(line, '(')) && sscanf(p, "(%d,%d,%d,%d,%d,%d", a, a + 1, a + 2, a + 3, a + 4, a + 5) == 6) port = a[4] * 256 + a[5];
    else if (ask(s, line, n, "EPSV", "") == 229 && (p = strstr(line, "|||"))) port = atoi(p + 3);
    if (!port) { talk_fail("%.50s has no passive mode", v->host); return -1; }
    return talk_open(NET_TCP, v->host, port);
}

static bool all_of(int s, heap_t *h, uint32_t all)
{
    uint8_t b[1024];
    int k;
    while ((k = talk_some(s, b, sizeof b, SILENT)) > 0) {
        if (h->n + (size_t)k > REMOTE_MOST) return talk_fail("It is too big");
        if (!heap_add(h, b, (size_t)k)) return false;
        if (remote_progress) remote_progress((uint32_t)h->n, all);
    }
    return !k;
}

static bool fetch(const server_t *v, const char *const *commands, const char *path, heap_t *h, int *which)
{
    char line[300];
    int d = -1, r = -1;
    bool ok = false;
    uint32_t all = 0;
    const int s = login(v, line, sizeof line);
    if (s < 0) return false;
    if (!commands[1] && ask(s, line, sizeof line, "SIZE", path) == 213) all = (uint32_t)strtoul(line + 4, NULL, 10);
    if (all > REMOTE_MOST) { talk_fail("It is too big"); goto done; }
    for (*which = 0; commands[*which]; ++*which) {
        if ((d = passive(s, v, line, sizeof line)) < 0) goto done;
        r = ask(s, line, sizeof line, commands[*which], path);
        if (r / 100 == 1 || r < 0) break;
        net_close(d);
        d = -1;
    }
    if (r / 100 != 1) { if (r > 0) talk_fail("%.50s: %.40s", v->host, line); goto done; }
    if (!all_of(d, h, all)) goto done;
    net_close(d);
    d = -1;
    r = answer(s, line, sizeof line);
    ok = r / 100 == 2 || (r < 0 ? false : talk_fail("%.50s: %.40s", v->host, line));
    if (ok && all && h->n != all) ok = talk_fail("Only a part of it came");
done:
    net_close(d);
    talk_send(s, "QUIT\r\n", 6);
    net_close(s);
    return ok;
}

/* "type=dir;size=5; NAME" */
static void mlsd(char *p, remote_each_t each, void *ctx)
{
    char *const name = strchr(p, ' ');
    const char *size;
    if (!name) return;
    *name = 0;
    for (char *c = p; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
    size = strstr(p, "size=");
    if (strstr(p, "type=dir")) each(ctx, name + 1, NULL, 0, NULL);
    else if (strstr(p, "type=file")) each(ctx, name + 1, name + 1, size ? (uint32_t)strtoul(size + 5, NULL, 10) : 0, name + 1);
}

/* "-rw-r--r-- 1 me us 5 Dec 25 20:00 NAME", or a Windows server's "12-25-26 08:00PM <DIR> NAME" */
static void list(char *p, remote_each_t each, void *ctx)
{
    const bool unix_ = strchr("-dl", *p) != NULL, windows = *p >= '0' && *p <= '9';
    const int skip = unix_ ? 8 : 3;
    unsigned long size = 0;
    bool dir = *p == 'd';
    if (!unix_ && !windows) return;
    for (int i = 0; i < skip; i++) {
        if ((unix_ && i == 4) || (windows && i == 2)) { size = strtoul(p, NULL, 10); if (windows) dir = !strncmp(p, "<DIR>", 5); }
        p += strcspn(p, " ");
        if (!*p) return;
        p += i == skip - 1 && unix_ ? 1 : strspn(p, " ");
    }
    if (!strcmp(p, ".") || !strcmp(p, "..")) return;
    if (strstr(p, " -> ")) *strstr(p, " -> ") = 0;
    if (dir) each(ctx, p, NULL, 0, NULL);
    else each(ctx, p, p, (uint32_t)size, p);
}

bool ftp_list(const server_t *v, const char *path, remote_each_t each, void *ctx)
{
    static const char *const commands[] = { "MLSD", "LIST", NULL };
    heap_t h = { 0 };
    int which;
    const bool ok = fetch(v, commands, path, &h, &which);
    if (ok && h.p) for (char *p = (char *)h.p, *end; *p; p = end) {
        end = p + strcspn(p, "\n");
        if (*end) *end++ = 0;
        p[strcspn(p, "\r")] = 0;
        (which ? list : mlsd)(p, each, ctx);
    }
    free(h.p);
    return ok;
}

uint8_t *ftp_get(const server_t *v, const char *path, uint32_t *size)
{
    static const char *const commands[] = { "RETR", NULL };
    heap_t h = { 0 };
    int which;
    if (fetch(v, commands, path, &h, &which) && (h.p || heap_add(&h, "", 0))) { *size = (uint32_t)h.n; return h.p; }
    free(h.p);
    return NULL;
}
