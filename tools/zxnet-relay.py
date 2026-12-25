#!/usr/bin/env python3
"""frank-spectrum: the relay for ZX Net over Wi-Fi. Two boards that name the same room hear each other.

    tools/zxnet-relay.py [PORT]          UDP, 1982 unless given; Python 3, nothing else

A board's datagram is "ROOM LINE"; the line goes to the other one in that room. A third is told "!full".
Who has said nothing for ten seconds is gone. The packets are not encrypted.

Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
SPDX-License-Identifier: GPL-3.0-or-later
"""
import socket
import sys
import time

KEEP, ROOMS, LONGEST = 10, 1000, 600


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 1982
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("", port))
    print(f"relay: UDP port {s.getsockname()[1]}", flush=True)
    rooms = {}                              # name: {address: when it was heard}
    while True:
        try:
            data, who = s.recvfrom(2048)
        except ConnectionError:             # Windows: an earlier one could not be delivered
            continue
        room, space, line = data.partition(b" ")
        if not space or not 0 < len(room) <= 16 or not line or len(data) > LONGEST:
            continue
        now = time.monotonic()
        there = rooms.get(room, {})
        there = {a: t for a, t in there.items() if now - t < KEEP}
        if who not in there:
            if len(there) == 2:
                s.sendto(b"!full", who)
                continue
            if room not in rooms and len(rooms) >= ROOMS:
                rooms = {r: m for r, m in rooms.items() if any(now - t < KEEP for t in m.values())}
                if len(rooms) >= ROOMS:
                    continue
            print(f"relay: {who[0]}:{who[1]} is in a room, {len(there) + 1} there", flush=True)
        there[who] = now
        rooms[room] = there
        for other in there:
            if other != who:
                try:
                    s.sendto(line, other)
                except OSError:
                    pass


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
