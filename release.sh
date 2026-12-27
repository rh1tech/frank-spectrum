#!/bin/bash
# frank-spectrum — release images for every board: ./release.sh [A.BB]
# Output: release/<board>_frank-spectrum[_<output>]_A_BB.uf2 (console on the UART: the native USB is the host)
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")"
[ -n "$1" ] && echo "$1" > version.txt
V=$(tr -d '[:space:]' < version.txt); V=${V//./_}
mkdir -p release
one() {
    l=$(echo "${1%:*}" | tr A-Z a-z); d=$l; o=hdmi; t=""
    case $1 in *:*) o=${1#*:}; d=$l-$o; t=_$o ;; esac
    ./build.sh "${1%:*}" $o -clean -uart > "release/$d.log" 2>&1 || { echo "$1 FAILED: release/$d.log"; return 1; }
    rm "release/$d.log"
    cp "build-$d/${l}_frank-spectrum.uf2" "release/${l}_frank-spectrum${t}_$V.uf2"
    echo "release/${l}_frank-spectrum${t}_$V.uf2"
}
export -f one
export V
echo M2 M1 PA PB NA NB FZ FN Z0 OP OL AF M2:vga M1:vga PB:vga OP:vga M2:composite PB:cvbs | tr ' ' '\n' | xargs -P 3 -I{} bash -c 'one {}'
