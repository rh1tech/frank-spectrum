#!/bin/sh
# frank-spectrum: the headless machine and the tests, for this computer: build-host-tests/
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/.."
Z=${Z80_CORE:-z80-core}; [ -d "$Z" ] || Z=../z80-core
B=build-host-tests; mkdir -p $B/obj
FLAGS="-O2 -g -Wall -Wextra -DZ80_CONFIG_H=\"z80_config.h\" -Isrc/core -Isrc/media -Isrc/borrowed -Isrc/net -I$Z/include -I$Z/src"
all() { for p in "$@"; do wait $p; done; }
objects=; pids=
TESTS="$(ls tests/test_*.c | grep -v zxinfo) host/netget.c"
for s in $(ls src/core/*.c | grep -v /gs.c) src/media/*.c $Z/src/z80.c $Z/src/z80_run.c; do
    o=$B/obj/$(basename "$s").o; objects="$objects $o"
    ${CC:-cc} -std=gnu11 $FLAGS -c "$s" -o "$o" & pids="$pids $!"
done
for s in $Z/src/z80.c $Z/src/z80_run.c src/core/gs.c; do
    o=$B/obj/gs_$(basename "$s").o; objects="$objects $o"
    ${CC:-cc} -std=gnu11 $(echo "$FLAGS" | sed s/z80_config.h/gs_config.h/) -c "$s" -o "$o" & pids="$pids $!"
done
# the crypto of SFTP: the Pico SDK's Mbed TLS, as on the board
M=${PICO_SDK_PATH:?PICO_SDK_PATH is not set}/lib/mbedtls; TLS="-DMBEDTLS_CONFIG_FILE=\"ssh_mbedtls.h\" -Isrc/borrowed -I$M/include -I$M/library"
if [ ! -f $B/libssh_crypto.a ] || [ src/borrowed/ssh_mbedtls.h -nt $B/libssh_crypto.a ]; then
    mkdir -p $B/tls; rm -f $B/libssh_crypto.a
    ls $M/library/*.c | grep -vE '/(ssl_|x509|psa_|net_|pkcs7|timing|debug|mps_)' | xargs -P 6 -n 8 sh -c 'd=$1; f=$2; shift 2; for s; do ${CC:-cc} -O2 $f -c $s -o $d/$(basename $s).o || exit 255; done' sh $B/tls "$TLS"
    ar rcs $B/libssh_crypto.a $B/tls/*.o
fi
net=
for s in src/net/*.c; do o=$B/obj/net_$(basename "$s").o; net="$net $o"; ${CC:-cc} -std=gnu11 $FLAGS -c "$s" -o "$o" & pids="$pids $!"; done
for s in src/net/*.cpp src/borrowed/Ssh.cpp src/borrowed/Sftp.cpp; do
    o=$B/obj/net_$(basename "$s").o; net="$net $o"
    ${CXX:-c++} -std=c++17 $FLAGS $TLS -Wno-unused-parameter -c "$s" -o "$o" & pids="$pids $!"
done
for s in $(ls src/core/*.cpp src/media/*.cpp src/borrowed/*.cpp | grep -vE '/(Ssh|Sftp)\.cpp'); do
    o=$B/obj/$(basename "$s").o; objects="$objects $o"
    ${CXX:-c++} -std=c++17 $FLAGS -c "$s" -o "$o" & pids="$pids $!"
done
for s in host/zxrun.c $TESTS; do
    ${CC:-cc} -std=gnu11 $FLAGS -c "$s" -o $B/obj/$(basename "$s").o & pids="$pids $!"
done
all $pids; pids=
for s in host/zxrun.c $TESTS; do
    case $s in */netget.c) more="$net $B/libssh_crypto.a";; *) more=;; esac
    ${CXX:-c++} $B/obj/$(basename "$s").o $objects $more -lm -o $B/$(basename "$s" .c) & pids="$pids $!"
done
for n in upd765_test dsk_test; do
    ${CXX:-c++} -std=c++17 -O2 -g -Wall -Wextra -Isrc/borrowed -fsanitize=address,undefined tests/$n.cpp src/borrowed/Upd765.cpp src/borrowed/DskImage.cpp -o $B/$n & pids="$pids $!"
done
${CXX:-c++} -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter -Isrc/borrowed -fsanitize=address,undefined tests/atemu_test.cpp src/borrowed/AtEmuCore.cpp -o $B/atemu_test & pids="$pids $!"
${CC:-cc} -std=gnu11 -O1 -g -Wall -Wextra -Isrc/media -fsanitize=address,undefined tests/test_zxinfo.c src/media/zxinfo.c src/media/rzxinfo.c src/media/tapefile.c src/media/inflate.c -o $B/test_zxinfo & pids="$pids $!"
all $pids
