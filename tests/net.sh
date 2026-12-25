#!/bin/bash
# two 48Ks with an Interface 1 each, side by side: one SAVEs into the network, the other LOADs from it, by its own ROM
# SPDX-License-Identifier: GPL-3.0-or-later
cd "$(dirname "$0")/.."
X=build-host-tests/zxrun; R=testdata/roms/if1-v2.rom; O=build-host-tests/out; mkdir -p $O; bad=0
[ -f $R ] || { echo "SKIP: no $R"; exit 0; }
pair() {        # NAME TO FROM: a program, and then a picture of 6912 bytes
    local a=$O/net-$1-a b=$O/net-$1-b
    rm -f $a $b; mkfifo $a $b
    $X 48 roms/48.rom if1 $R - net $a $b 1 run 120 type '`^0^pn^p^o1~' run 50 type "10p7^b6~s^b^pn^p^o$2~" run $4 nettext type "k~" run 20 \
        dump $O/net-$1-1.scr type "s^b^pn^p^o$2\`^k~" run 1500 nettext text > $O/net-$1-1.log &
    local p=$!
    $X 48 roms/48.rom if1 $R - net $b $a 1 run 120 type '`^0^pn^p^o2~' run 50 type "j^b^pn^p^o$3~" run $4 nettext type 'r~' run 50 text \
        type "j^b^pn^p^o$3\`^k~" run 1500 nettext dump $O/net-$1-2.scr text > $O/net-$1-2.log
    wait $p
    rm -f $a $b
    if grep -q "^42" $O/net-$1-2.log && cmp -n 4096 $O/net-$1-1.scr $O/net-$1-2.scr; then echo "ok   $1"
    else echo "FAIL $1"; grep -v '^$' $O/net-$1-1.log; grep -v '^$' $O/net-$1-2.log; fi
}
pair station 2 1 900 > $O/net1.txt &
pair everybody 0 0 900 > $O/net2.txt &
# the same by two Netcards (netcard.py), each in a tty, and the relay between them
wifi() {
    local port=$((20000 + $$ % 20000)) k pids= a=$O/net-wifi
    python3 tools/zxnet-relay.py $port > $a-relay.log & pids=$!
    for k in 1 2 3; do rm -f $a-tty$k; python3 tests/netcard.py > $a-tty$k & pids="$pids $!"; done
    for k in 1 2 3 4 5 6 7 8 9 10; do [ -s $a-tty1 ] && [ -s $a-tty2 ] && [ -s $a-tty3 ] && break; sleep 0.2; done
    card() { echo "card $(head -1 $a-tty$1) FrankEmu secret 127.0.0.1:$port ${2:-attic}"; }
    $X 48 roms/48.rom if1 $R - $(card 1) 5 run 120 type '`^0^pn^p^o1~' run 50 type "10p7^b6~s^b^pn^p^o2~" run 900 nettext cardtext type "k~" run 20 \
        dump $a-1.scr type "s^b^pn^p^o2\`^k~" run 1500 nettext text > $a-1.log & local one=$!
    $X 48 roms/48.rom if1 $R - $(card 2) 5 run 120 type '`^0^pn^p^o2~' run 50 type "j^b^pn^p^o1~" run 900 nettext cardtext type 'r~' run 50 text \
        type "j^b^pn^p^o1\`^k~" run 1500 nettext dump $a-2.scr text > $a-2.log & local two=$!
    # a third one is not let in; and it looks for networks
    sleep 3; $X 48 roms/48.rom $(card 3) 5 run 100 cardscan run 300 cardtext > $a-3.log
    wait $one $two
    kill $pids
    if grep -q "^42" $a-2.log && cmp -n 4096 $a-1.scr $a-2.scr && grep -q "full; 2 networks, FrankEmu -42, Neighbours -77" $a-3.log; then echo "ok   by Wi-Fi"
    else echo "FAIL by Wi-Fi"; grep -hv '^$' $a-relay.log $a-[123].log; fi
}
wifi > $O/net3.txt 2>&1 &
wait
cat $O/net[123].txt
grep -q FAIL $O/net[123].txt && exit 1
echo "PASS: the network"
