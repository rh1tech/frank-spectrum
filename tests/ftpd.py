#!/usr/bin/env python3
"""A small FTP server for the tests: ftpd.py PORT FOLDER [old]. User me, password "p@ss word".
old: no MLSD, and a LIST like ls -l. SPDX-License-Identifier: GPL-3.0-or-later"""
import os
import socket
import sys
import threading

port, root, old = int(sys.argv[1]), sys.argv[2], len(sys.argv) > 3


def serve(c):
    f = c.makefile("rb")
    put = lambda s: c.sendall(s.encode() + b"\r\n")
    put("220-Hello\r\n this goes on\r\n220 ready")
    user = ok = None
    data = None
    for line in f:
        name, _, arg = line.decode().rstrip("\r\n").partition(" ")
        path = os.path.normpath(root + "/" + arg)
        if name == "USER":
            user = arg
            put("331 password?")
        elif name == "PASS":
            ok = (user, arg) == ("me", "p@ss word")
            put("230 in" if ok else "530 no")
        elif name == "QUIT":
            put("221 bye")
            break
        elif not ok:
            put("530 no")
        elif name == "TYPE":
            put("200 ok")
        elif name == "SIZE":
            put(f"213 {os.path.getsize(path)}" if os.path.isfile(path) else "550 none")
        elif name == "PASV" and not old:
            put("500 no")
        elif name in ("PASV", "EPSV"):
            data = socket.create_server(("127.0.0.1", 0))
            p = data.getsockname()[1]
            put(f"227 at (10,9,8,7,{p >> 8},{p & 255})" if name == "PASV" else f"229 at (|||{p}|)")
        elif name in ("MLSD", "LIST", "RETR") and not (old and name == "MLSD"):
            if not (os.path.isfile if name == "RETR" else os.path.isdir)(path):
                put("550 none")
                continue
            put("150 here")
            d, _ = data.accept()
            if name == "RETR":
                d.sendall(open(path, "rb").read())
            else:
                for e in sorted(os.scandir(path), key=lambda e: e.name):
                    s = e.stat().st_size
                    if old:
                        d.sendall(f"{'d' if e.is_dir() else '-'}rw-r--r--   1 me  us  {s:8} Dec 25 20:00 {e.name}\r\n".encode())
                    else:
                        d.sendall(f"type={'dir' if e.is_dir() else 'file'};size={s}; {e.name}\r\n".encode())
            d.close()
            put("226 done")
        else:
            put("500 what?")
    c.close()


s = socket.create_server(("127.0.0.1", port))
while True:
    threading.Thread(target=serve, args=(s.accept()[0],), daemon=True).start()
