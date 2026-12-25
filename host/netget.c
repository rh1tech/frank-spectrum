/*
 * frank-spectrum: src/net on this computer, by a Netcard at a tty
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * netget TTY SERVERS.txt list PATH ...
 * netget TTY SERVERS.txt get PATH FROM OUT ...
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "netcard.h"
#include "remote.h"
#include "talk.h"

static int tty;
static uint32_t most;
static char hosts[1024];

static void put(const void *p, size_t n) { while (n) { const ssize_t k = write(tty, p, n); if (k > 0) { p = (const char *)p + k; n -= (size_t)k; } } }
static bool wait_(void)
{
    uint8_t b[4096];
    struct timespec t;
    ssize_t n;
    usleep(500);
    while ((n = read(tty, b, sizeof b)) > 0) netcard_bytes(b, (size_t)n);
    clock_gettime(CLOCK_MONOTONIC, &t);
    netcard_tick((uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000));
    return true;
}
static void entry(void *ctx, const char *name, const char *file, uint32_t size, const char *from)
{
    (void)ctx;
    if (file) printf("F %s|%s|%u|%s\n", name, file, size, from);
    else printf("D %s\n", name);
}
static void progress(uint32_t done, uint32_t all) { (void)all; if (done > most) most = done; }
uint32_t ssh_random(void) { return arc4random(); }
static bool trust(const char *host, const char *key)
{
    if (hosts[0]) return !strcmp(hosts, key);
    snprintf(hosts, sizeof hosts, "%s", key);
    fprintf(stderr, "%s is %s\n", host, key);
    return true;
}

int main(int argc, char **argv)
{
    static const netcard_config_t wifi = { "FrankEmu", "secret" };
    static char servers[8192];
    struct termios raw;
    int bad = 0;
    FILE *f;
    if (argc < 5 || (tty = open(argv[1], O_RDWR | O_NONBLOCK | O_NOCTTY)) < 0) { fprintf(stderr, "netget TTY SERVERS list PATH | get PATH FROM OUT\n"); return 2; }
    tcgetattr(tty, &raw);
    cfmakeraw(&raw);
    tcsetattr(tty, TCSANOW, &raw);
    if ((f = fopen(argv[2], "r"))) { servers[fread(servers, 1, sizeof servers - 1, f)] = 0; fclose(f); }
    remote_servers(servers);
    remote_progress = progress;
    sftp_trust = trust;
    talk_wait = wait_;
    netcard_start(&wifi, put, NULL);
    if (getenv("KNOWN")) snprintf(hosts, sizeof hosts, "%s", getenv("KNOWN"));
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "list") && i + 1 < argc) {
            printf("list %s\n", argv[++i]);
            if (!remote_list(argv[i], entry, NULL)) { printf("FAIL: %s\n", talk_why); bad = 1; }
        } else if (!strcmp(argv[i], "get") && i + 3 < argc) {
            uint32_t n = 0;
            uint8_t *const p = remote_get(argv[i + 1], argv[i + 2], &n);
            if (!p) { printf("FAIL: %s\n", talk_why); bad = 1; }
            else if (!(f = fopen(argv[i + 3], "wb")) || fwrite(p, 1, n, f) != n || fclose(f)) bad = 1;
            else printf("got %u, said %u\n", n, most);
            free(p);
            i += 3;
        }
        fflush(stdout);
    }
    for (int i = 0; i < 100; i++) wait_();  /* the sockets close */
    return bad;
}
