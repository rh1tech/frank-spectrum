#!/bin/bash
# src/net by a Netcard (netcard.py) with this computer's own servers: FTP of two kinds, SFTP; and,
# with ONLINE=1, the archives themselves. SFTP needs a Python with asyncssh, SSH_PYTHON=...; without it it is skipped.
# SPDX-License-Identifier: GPL-3.0-or-later
cd "$(dirname "$0")/.."
N=build-host-tests/netget; O=build-host-tests/out/remote; mkdir -p "$O/root/My games/deep"; pids=; bad=0
trap 'kill $pids 2>/dev/null; wait 2>/dev/null' EXIT
port=$((42000 + $$ % 9000)); R=$O/root
head -c 700000 /dev/urandom > "$R/My games/big one.trd"; printf 'x' > "$R/My games/one.tap"; : > "$R/My games/empty.tap"
python3 tests/ftpd.py $port $R & pids="$pids $!"
python3 tests/ftpd.py $((port + 1)) $R old & pids="$pids $!"
SP=${SSH_PYTHON:-python3}; $SP -c 'import asyncssh' 2>/dev/null || SP=
k=2; [ "$SP" ] && for kind in ssh-rsa ecdsa-sha2-nistp256 ssh-ed25519; do $SP tests/sshd.py $((port + k)) "$(cd $R && pwd)" $kind & pids="$pids $!"; k=$((k + 1)); done
printf 'New ftp://me:p%%40ss%%20word@127.0.0.1:%d\nOld one ftp://me:p@ss word@127.0.0.1:%d/My games/\nWrong ftp://me:no@127.0.0.1:%d\nNobody ftp://127.0.0.1:9\n' $port $((port + 1)) $port > $O/servers.txt
for k in 2 3 4; do echo "S$k sftp://me:p@ss word@127.0.0.1:$((port + k))"; done >> $O/servers.txt
echo "Swrong sftp://me:no@127.0.0.1:$((port + 2))" >> $O/servers.txt
[ "$SP" ] && sleep 1.5
run() {         # NAME ARGUMENTS...
    local n=$1 k p; shift
    rm -f $O/$n.tty; python3 tests/netcard.py $O/$n-card.log > $O/$n.tty & p=$!
    for k in 1 2 3 4 5 6 7 8 9 10; do [ -s $O/$n.tty ] && break; sleep 0.2; done
    $N "$(head -1 $O/$n.tty)" $O/servers.txt "$@" > $O/$n.txt 2>&1
    kill $p
}
run new list net:/New list "net:/New/My games" get "net:/New/My games" "big one.trd" $O/new.trd get "net:/New/My games" empty.tap $O/new.tap &
one=$!
run old list "net:/Old one" list "net:/Old one/deep" get "net:/Old one" "big one.trd" $O/old.trd get "net:/Old one" none.tap $O/none &
two=$!
MEMORY=4 run memory list net:/New list "net:/New/My games" get "net:/New/My games" "big one.trd" $O/memory.trd & five=$!
run wrong list net:/Wrong list net:/Nobody & three=$!
four=
if [ "$SP" ]; then
    run rsa list net:/S2 list "net:/S2/My games" get "net:/S2/My games" "big one.trd" $O/rsa.trd get net:/S2 none.tap $O/none list net:/Swrong & four="$four $!"
    run ecdsa list "net:/S3/My games" get "net:/S3/My games" "one.tap" $O/ecdsa.tap & four="$four $!"
    run ed list net:/S4 & four="$four $!"
    KNOWN="rsa SHA256:other" run other list net:/S2 & four="$four $!"
fi
wait $one $two $three $four $five
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; bad=1; fi; }
same() { cmp "$R/My games/big one.trd" $O/$1; }
check "FTP: folders and files" 'grep -q "^D My games" $O/new.txt && grep -q "^D deep" $O/new.txt && grep -q "^F big one.trd|big one.trd|700000|" $O/new.txt'
check "FTP: a file as it is" 'same new.trd && [ -f $O/new.tap ] && [ ! -s $O/new.tap ]'
check "FTP: an old server" 'grep -q "^D deep" $O/old.txt && grep -q "^F one.tap|one.tap|1|" $O/old.txt && same old.trd'
check "FTP: a file that is not there" 'grep -q "FAIL: 127.0.0.1: 550" $O/old.txt'
check "a card whose memory is used up starts anew" 'same memory.trd && [ $(grep -c "AT+RST" $O/memory-card.log) -ge 1 ] && ! grep -q FAIL $O/memory.txt'
check "FTP: a wrong password, and nobody" 'grep -q "wrong name or password" $O/wrong.txt && grep -q "does not answer" $O/wrong.txt'
if [ "$SP" ]; then
    check "SFTP: folders and files, by an RSA key" 'grep -q "^D My games" $O/rsa.txt && grep -q "^F big one.trd|big one.trd|700000|" $O/rsa.txt && same rsa.trd'
    check "SFTP: no such file, a wrong password" 'grep -q "FAIL: 127.0.0.1 does not give it" $O/rsa.txt && grep -q "wrong name or password" $O/rsa.txt'
    check "SFTP: by an ECDSA key" 'grep -q "^F empty.tap" $O/ecdsa.txt && cmp "$R/My games/one.tap" $O/ecdsa.tap'
    check "SFTP: another key than before, or one that cannot be checked, is refused" 'grep -q "another than it was" $O/other.txt && grep -q FAIL $O/ed.txt'
else echo "SKIP: SFTP (SSH_PYTHON: a Python with asyncssh)"; fi
if [ -n "$ONLINE" ]; then
    run web list net: list "net:/Virtual TR-DOS/Games/D" get "net:/ZX-Art" "https://zxart.ee/releasefile/id:247948/MOON_BUG.ZIP" $O/web.zip get net: https://drewpo28.github.io/none $O/none
    check "the archives" 'grep -q "^D Virtual TR-DOS" $O/web.txt && [ $(grep -c "^F" $O/web.txt) -gt 100 ] && unzip -tq $O/web.zip && grep -q "does not have it" $O/web.txt'
fi
[ $bad = 0 ] && echo "PASS: servers" || { tail -n 20 $O/*.txt; exit 1; }
