/*
 * frank-spectrum: folders and files on the internet: pico-speccy's catalogue of the archives, and one's own servers
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A path is "net:", then "net:/PLACE" and "net:/PLACE/FOLDER/FOLDER". These wait, see talk.h.
 */
#ifndef FRANK_REMOTE_H
#define FRANK_REMOTE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { REMOTE_MOST = 4 << 20 };             /* a file's bytes */
extern void (*remote_progress)(uint32_t done, uint32_t all);                /* all: 0 if it is not known */

/* file: what it is called as a file, NULL for a folder; from: what remote_get() needs beside the path */
typedef void (*remote_each_t)(void *ctx, const char *name, const char *file, uint32_t size, const char *from);
bool remote_list(const char *path, remote_each_t each, void *ctx);          /* false: talk_why; some may have come */
uint8_t *remote_get(const char *path, const char *from, uint32_t *size);    /* free() it; NULL: talk_why */

/* one's own: lines of "NAME ftp://USER:PASSWORD@HOST:PORT/FOLDER", or sftp:. The text stays the caller's. */
void remote_servers(const char *text);

/* ---- what it is made of ---- */
typedef struct { char user[48], password[64], host[128], path[256]; int port; bool sftp; } server_t;
bool server_parse(const char *url, server_t *s);
void url_decode(char *s);                   /* %41 is A, in its place */

uint8_t *http_get(const char *url, uint32_t *size);
bool ftp_list(const server_t *s, const char *path, remote_each_t each, void *ctx);
uint8_t *ftp_get(const server_t *s, const char *path, uint32_t *size);
bool sftp_list(const server_t *s, const char *path, remote_each_t each, void *ctx);
uint8_t *sftp_get(const server_t *s, const char *path, uint32_t *size);
/* Is it the server that it was? key: "TYPE FINGERPRINT", and its signature is good. */
extern bool (*sftp_trust)(const char *host, const char *key);

#ifdef __cplusplus
}
#endif
#endif
