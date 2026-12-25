/*
 * frank-spectrum: what Ssh.cpp and Sftp.cpp ask of the program around them: its sockets, a log, random numbers
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "talk.h"

extern "C" uint32_t ssh_random(void);
static inline uint32_t get_rand_32() { return ssh_random(); }
namespace Debug { static inline void log(const char*, ...) {} }

struct ZiFiSock {
    static bool begin(bool) { return true; }
    static void end() {}
    static int  sock_open(const char* host, uint16_t port, bool, uint32_t) { return talk_open(NET_TCP, host, port); }
    static int  sock_send(int s, const uint8_t* p, size_t n, uint32_t) { return talk_send(s, p, n) ? (int)n : -1; }
    static int  sock_recv(int s, uint8_t* p, size_t n, uint32_t ms) { return talk_some(s, p, n, ms); }
    static bool sock_recv_line(int s, char* p, size_t n, uint32_t ms) { return talk_line(s, p, n, ms); }
    static void sock_close(int s) { net_close(s); }
};
