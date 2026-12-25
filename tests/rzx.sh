#!/bin/bash
# every recording in testdata/rzx to its end, side by side; the machine is the one its snapshot wants
# SPDX-License-Identifier: GPL-3.0-or-later
cd "$(dirname "$0")/.."
export Z=build-host-tests/zxrun
play() {
    for m in "48 roms/48.rom" "128 roms/128.rom" "plus3 roms/plus3.rom" "pentagon testdata/roms/pentagon.rom"; do
        o=$($Z $m rzx "$1" 2>&1 | tail -1)
        case "$o" in *", model "*) ;; *) break;; esac
    done
    echo "$o"
}
export -f play
# the longest first: they fill the time best. Two of the computer's cores stay free.
find testdata/rzx -name '*.rzx' -print0 | xargs -0 ls -S | tr '\n' '\0' | xargs -0 -P $(($(sysctl -n hw.ncpu 2>/dev/null || nproc) - 2)) -I{} bash -c 'play "{}"' | sort > ${1:-/dev/stdout}
