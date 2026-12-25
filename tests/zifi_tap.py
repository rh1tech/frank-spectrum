#!/usr/bin/env python3
"""A tape with a BASIC program that fetches a page through ZiFi's 16550, as a network program would:
zifi_tap.py OUT.tap HOST PORT PATH [SSL]
SPDX-License-Identifier: GPL-3.0-or-later"""
import re
import sys

out, host, port, path = sys.argv[1:5]
kind = sys.argv[5] if len(sys.argv) > 5 else "TCP"
T = {"FOR": 235, "TO": 204, "NEXT": 243, "LET": 241, "IF": 250, "THEN": 203, "GO SUB": 237, "GO TO": 236, "RETURN": 254, "PRINT": 245, "OUT": 223, "IN": 191,
     "CODE": 175, "CHR$": 194, "LEN": 177, "INT": 186, "AND": 198, "OR": 197, "STOP": 226, "CLS": 251, "POKE": 244}
get = f"GET {path} HTTP/1.0"
size = len(get) + 2 + len("Host: " + host) + 4
lines = {
    10: 'CLS: POKE 23692,255: LET p=63727: LET w=40',
    20: 'LET a$="ATE0": GO SUB 100',
    30: f'LET a$="AT+CIPSTART=""{kind}"",""{host}"",{port}": LET w=600: GO SUB 100',
    40: f'LET a$="AT+CIPSEND={size}": LET w=60: GO SUB 100',
    50: f'LET a$="{get}": LET w=0: GO SUB 100: LET a$="Host: {host}": GO SUB 100: LET w=900: LET a$="": GO SUB 100: LET w=900: GO SUB 100',
    60: 'PRINT : PRINT "THE END": STOP',
    100: 'FOR i=1 TO LEN a$: OUT p,CODE a$(i): NEXT i: OUT p,13: OUT p,10: LET t=0: LET k=0: LET l=0',
    110: 'IF IN 65007<128 AND IN 65007<>96 THEN GO TO 140',
    120: 'LET t=t+1: IF t<w THEN GO TO 110',
    130: 'RETURN',
    140: 'LET c=IN p: LET t=0: IF c>31 OR c=13 THEN PRINT CHR$ c;',
    150: 'IF c=62 OR (k=79 AND c=75) THEN LET w=30',      # ">" or "OK": it does not wait for more
    160: 'LET k=c: GO TO 110',
}


def number(text):
    v = int(text)
    return text.encode() + bytes([14, 0, 0, v & 255, v >> 8, 0])


def line(n, s):
    b, i = b"", 0
    words = sorted(T, key=len, reverse=True)
    while i < len(s):
        if s[i] == '"':
            j = s.index('"', i + 1)
            b += s[i:j + 1].encode()
            i = j + 1
            continue
        w = next((w for w in words if s.startswith(w, i)), None)
        m = re.match(r"\d+", s[i:])
        if w:
            b += bytes([T[w]])
            i += len(w)
            i += s[i:i + 1] == " "
        elif m:
            b += number(m.group())
            i += m.end()
        elif s.startswith("<>", i):
            b += bytes([201])
            i += 2
        else:
            b += s[i].encode().replace(b" ", b"")
            i += 1
    b += b"\r"
    return bytes([n >> 8, n & 255, len(b) & 255, len(b) >> 8]) + b


def block(flag, d):
    d = bytes([flag]) + d
    x = 0
    for c in d:
        x ^= c
    d += bytes([x])
    return bytes([len(d) & 255, len(d) >> 8]) + d


prog = b"".join(line(n, s) for n, s in lines.items())
size = len(prog)
head = b"\0zifi      " + bytes([size & 255, size >> 8, 10, 0, size & 255, size >> 8])
open(out, "wb").write(block(0, head) + block(255, prog))
