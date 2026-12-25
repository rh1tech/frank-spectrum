#!/bin/bash
# a BASIC program that speaks Espressif's AT commands to ZiFi fetches a page, by a Netcard (netcard.py)
# SPDX-License-Identifier: GPL-3.0-or-later
cd "$(dirname "$0")/.."
B=build-host-tests; O=$B/out; A=$O/zifi; mkdir -p $O/www
$B/atemu_test > $A-core.txt || { cat $A-core.txt; echo FAIL; exit 1; }
port=$((41000 + $$ % 9000)); echo "Hello from the other side" > $O/www/hello.txt
python3 -m http.server $port --bind 127.0.0.1 --directory $O/www > $A-www.log 2>&1 & www=$!
rm -f $A-tty; python3 tests/netcard.py $A-card.log > $A-tty & emu=$!
trap 'kill $www $emu 2>/dev/null; wait 2>/dev/null' EXIT
python3 tests/zifi_tap.py $A.tap 127.0.0.1 $port /hello.txt
for k in 1 2 3 4 5 6 7 8 9 10; do [ -s $A-tty ] && break; sleep 0.2; done
$B/zxrun 48 roms/48.rom fast card $(head -1 $A-tty) FrankEmu secret - - 3 zifi run 700 tape $A.tap type 'j^p^p~' run 50 type 'r~' until "THE END" 9000 text zifitext cardtext > $A.txt
grep -q "Hello from the other side" $A.txt && grep -q "200 OK" $A.txt && echo "PASS: ZiFi" || { cat $A.txt $A-www.log $A-card.log; echo FAIL; exit 1; }
