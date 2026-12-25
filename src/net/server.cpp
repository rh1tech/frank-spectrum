/*
 * frank-spectrum: one's own server by SFTP (see remote.h); the protocol is in borrowed/Ssh.cpp and Sftp.cpp
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <new>
#include <stdlib.h>
#include <string.h>
#include "Sftp.h"
#include "remote.h"
#include "talk.h"

bool (*sftp_trust)(const char *, const char *);

namespace {

const server_t *to;

Ssh::TrustResult trust(const char *, const char *type, const char *print, bool good)
{
    char host[140], key[128];
    snprintf(host, sizeof host, "%s:%d", to->host, to->port);
    snprintf(key, sizeof key, "%s SHA256:%s", type, print);
    if (!good || !sftp_trust || sftp_trust(host, key)) return good ? Ssh::TRUST : Ssh::REJECT;
    talk_fail("%.40s is another than it was: see known_hosts.txt", to->host);
    return Ssh::REJECT;
}

/* talk_why is cleared before: what the sockets say is better than what is said here */
Sftp *login(const server_t *s)
{
    Sftp *const f = new (std::nothrow) Sftp;
    if (!f) { talk_fail("No memory for it"); return nullptr; }
    to = s;
    talk_why[0] = 0;
    Ssh::setHostKeyCb(trust);
    if (f->connect(s->host, (uint16_t)s->port, s->user, s->password)) return f;
    if (!talk_why[0]) talk_fail("%.50s: wrong name or password", s->host);
    delete f;
    return nullptr;
}

/* a path on the server: from its root if the URL has two slashes, else from the user's own folder */
std::string there(const char *path) { return *path ? path : "."; }

struct List { remote_each_t each; void *ctx; };
void entry(void *c, const char *name, bool dir, uint32_t size)
{
    const List *const l = static_cast<List *>(c);
    l->each(l->ctx, name, dir ? nullptr : name, size, dir ? nullptr : name);
}

bool take(void *c, const uint8_t *p, uint32_t n, uint32_t total)
{
    heap_t *const h = static_cast<heap_t *>(c);
    if (total > REMOTE_MOST || h->n + n > REMOTE_MOST) return talk_fail("It is too big");
    if (!heap_add(h, p, n)) return false;
    if (remote_progress) remote_progress((uint32_t)h->n, total);
    return true;
}

}

bool sftp_list(const server_t *s, const char *path, remote_each_t each, void *ctx)
{
    List l = { each, ctx };
    Sftp *const f = login(s);
    if (!f) return false;
    const bool ok = f->listStream(there(path), entry, &l);
    if (!ok && !talk_why[0]) talk_fail("%.50s does not show this folder", s->host);
    delete f;
    return ok;
}

uint8_t *sftp_get(const server_t *s, const char *path, uint32_t *size)
{
    heap_t h = {};
    Sftp *const f = login(s);
    if (!f) return nullptr;
    const bool ok = f->get(path, take, &h) && (h.p || heap_add(&h, "", 0));
    delete f;
    if (ok) { *size = (uint32_t)h.n; return h.p; }
    if (!talk_why[0]) talk_fail("%.50s does not give it", s->host);
    free(h.p);
    return nullptr;
}
