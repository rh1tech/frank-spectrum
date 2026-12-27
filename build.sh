#!/bin/bash
# frank-spectrum — build for one board: ./build.sh [BOARD] [OUTPUT] [-clean] [-uart]
#   BOARD: M2 M1 PA PB NA NB FZ FN Z0 OP OL AF (default M2), or HOST (SDL2 on this machine); -uart: console on the UART
#   OUTPUT: hdmi (default), vga (M2 M1 PB OP), composite (M2), cvbs (PB: composite from one pin)
# Output: build-<board>[-<output>]/<board>_frank-spectrum.uf2
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")"
BOARD=M2; CLEAN=0; CONSOLE=""; OUT=hdmi
for a in "$@"; do
    case $a in
        -clean) CLEAN=1 ;;
        vga|hdmi|composite|cvbs) OUT=$a ;;
        -uart) CONSOLE="-DFRANK_CONSOLE=uart" ;;
        -usb) CONSOLE="-DFRANK_CONSOLE=usb" ;;
        -h|--help) sed -n 2,5p "$0"; exit 0 ;;
        *) BOARD=$(echo "$a" | tr a-z A-Z) ;;
    esac
done
if [ "$BOARD" = HOST ]; then   # the firmware on SDL2, on this machine (frank-sdk/host)
    B=build-host; [ $CLEAN = 1 ] && rm -rf "$B"
    cmake -S "${FRANK_SDK:-frank-sdk}/host" -B "$B" -DAPP_DIR="$PWD" && cmake --build "$B"
    echo "$B/frank_app [-sd DIR]"; exit 0
fi
B=build-$(echo "$BOARD" | tr A-Z a-z); [ $OUT = hdmi ] || B=$B-$OUT
[ $CLEAN = 1 ] && rm -rf "$B"
: "${PICO_SDK_PATH:=$HOME/pico/pico-sdk}"
cmake -S . -B "$B" -G Ninja -DFRANK_BOARD="$BOARD" -DFRANK_VIDEO_OUT=$OUT -DPICO_SDK_PATH="$PICO_SDK_PATH" $CONSOLE ${FRANK_SDK:+-DFRANK_SDK=$FRANK_SDK}
cmake --build "$B"
ls -1 "$B"/*.uf2
