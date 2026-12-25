#!/usr/bin/env python3
"""A FRANK Netcard for the tests: frank-netcard's AT commands on a tty of its own (its name is printed), with this
computer's sockets behind them. Networks: FrankEmu (password secret) and Neighbours.
What the real one does is in ../frank-netcard/esp01-firmware/src/main.cpp: the data of AT+SSEND are taken as they are.
SPDX-License-Identifier: GPL-3.0-or-later"""
import os
import pty
import select
import socket
import ssl
import sys
import tty

log = open(sys.argv[1], "w") if len(sys.argv) > 1 else None
us, them = pty.openpty()
tty.setraw(us)
tty.setraw(them)
print(os.ttyname(them), flush=True)
socks, dest, joined, line, want, left, data = {}, {}, "", b"", None, 0, b""
memory = most = int(os.environ.get("MEMORY", "0"))       # so many connections, then LOW_MEMORY until AT+RST; 0: no end


def put(b):
    while b:
        b = b[os.write(us, b[:512]):]


def say(s):
    if log:
        print("<-", s, file=log, flush=True)
    put(s.encode() + b"\r\n")


def open_socket(i, kind, host, port):
    global memory
    if i in socks:
        return say("ERROR:ALREADY_OPEN")
    if most and not memory:
        return say("ERROR:LOW_MEMORY")
    memory -= 1
    try:
        if kind == "UDP":
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        else:
            s = socket.create_connection((host, port), 8)
            if kind == "TLS":
                c = ssl.create_default_context()
                c.check_hostname = False
                c.verify_mode = ssl.CERT_NONE       # as the card
                s = c.wrap_socket(s, server_hostname=host)
    except OSError as e:
        if log:
            print(e, file=log, flush=True)
        return say("ERROR:CONNECT_FAILED")
    socks[i], dest[i] = s, (host, port)
    say("OK")


def command(s):
    global joined, want, left, data, memory
    if log:
        print("->", s, file=log, flush=True)
    name, _, args = s.partition("=")
    a = args.split(",")
    if name == "AT":
        say("OK")
    elif name == "AT+WSTAT":
        say(f"+WSTAT:CONNECTED,{joined},192.168.1.42,-42" if joined else "+WSTAT:DISCONNECTED")
        say("OK")
    elif name == "AT+WSCAN":
        say("+WSCAN:FrankEmu,-42,4,6")
        say("+WSCAN:Neighbours,-77,4,11")
        say("OK")
    elif name == "AT+WJOIN":
        if a != ["FrankEmu", "secret"]:
            return say("ERROR:WRONG_PASSWORD" if a[0] == "FrankEmu" else "ERROR:NO_SSID")
        joined = a[0]
        say("+WJOIN:192.168.1.42,255.255.255.0,192.168.1.1")
        say("OK")
    elif name == "AT+RST":
        say("OK")
        for k in list(socks):
            socks.pop(k).close()
        joined, memory = "", most
        say("+READY")
    elif name == "AT+SOPEN":
        open_socket(int(a[0]), a[1], a[2], int(a[3]))
    elif name == "AT+SSEND":
        if int(a[0]) not in socks:
            return say("ERROR:NOT_OPEN")
        if not 0 < int(a[1]) <= 1024:
            return say("ERROR:INVALID_LEN")
        want, left, data = int(a[0]), int(a[1]), b""
        say(">")
    elif name == "AT+SCLOSE":
        s = socks.pop(int(a[0]), None)
        if s:
            s.close()
        say("OK" if s else "ERROR:NOT_OPEN")
    else:
        say("ERROR:UNKNOWN_COMMAND")


def came(b):
    global line, want, left, data
    while b:
        if want is not None:
            data += b
            if len(data) < left:
                return
            data, b = data[:left], data[left:]
            i, want = want, None
            try:
                socks[i].settimeout(8)
                if socks[i].type == socket.SOCK_DGRAM:
                    socks[i].sendto(data, dest[i])
                else:
                    socks[i].sendall(data)
                say("SEND OK")
            except (OSError, KeyError):
                say("SEND FAIL")
            continue
        c, b = b[:1], b[1:]
        if c in b"\r\n":
            if line:
                s, line = line.decode("latin-1"), b""
                command(s)
        else:
            line += c


say("+READY")
while True:
    ready = [i for i, s in socks.items() if isinstance(s, ssl.SSLSocket) and s.pending()]
    r, _, _ = select.select([us] + list(socks.values()), [], [], 0 if ready else 5)
    if us in r:
        came(os.read(us, 4096))
    if want is not None:
        continue                            # nothing comes between ">" and the data
    for i, s in list(socks.items()):
        if s not in r and i not in ready:
            continue
        try:
            s.settimeout(0)
            d = s.recv(1024)
        except (ssl.SSLWantReadError, BlockingIOError):
            continue                        # TLS said something for itself
        except OSError:
            d = b""
        if d:
            put(f"+SRECV:{i},{len(d)}\r\n".encode() + d)
        elif s.type != socket.SOCK_DGRAM:
            socks.pop(i).close()
            say(f"+SCLOSED:{i}")
