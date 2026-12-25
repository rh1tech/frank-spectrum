#!/bin/bash
# frank-spectrum — release images for every board: ./release.sh [A.BB]
# Output: release/<board>_frank-spectrum_A_BB.uf2 (console on the UART: the native USB is the host)
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")"
[ -n "$1" ] && echo "$1" > version.txt
V=$(tr -d '[:space:]' < version.txt); V=${V//./_}
mkdir -p release
one() {
    l=$(echo "$1" | tr A-Z a-z)
    ./build.sh "$1" -clean -uart > "release/$l.log" 2>&1 || { echo "$1 FAILED: release/$l.log"; return 1; }
    rm "release/$l.log"
    cp "build-$l/${l}_frank-spectrum.uf2" "release/${l}_frank-spectrum_$V.uf2"
    echo "release/${l}_frank-spectrum_$V.uf2"
}
export -f one
export V
echo M2 M1 PA PB NA NB FZ FN Z0 OP OL AF | tr ' ' '\n' | xargs -P 3 -I{} bash -c 'one {}'
