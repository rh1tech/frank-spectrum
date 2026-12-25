#!/bin/bash
# esxDOS starts from a card made here, reads a BASIC program from it, saves one, and has it again after a reset
# SPDX-License-Identifier: GPL-3.0-or-later
cd "$(dirname "$0")/.."
E=${ESXDOS:-testdata/dl/xpp/config/esxdos/0.8.9}; O=build-host-tests/out; C=$O/card.img; mkdir -p $O
[ -d "$E" ] && which mformat > /dev/null || { echo "SKIP: no esxDOS, or no mtools"; exit 0; }
rm -f $C; dd if=/dev/zero of=$C bs=1048576 count=64 2>/dev/null
mformat -i $C -F -v ESX :: && mcopy -s -i $C "$E/SYS" "$E/BIN" :: && mmd -i $C ::/TMP || exit 1
[ $# -gt 0 ] && { build-host-tests/zxrun 48 roms/48.rom divmmc "$E/ESXMMC.BIN" $C run 700 "$@"; exit; }
# without arguments of its own: the test
z() { build-host-tests/zxrun 48 roms/48.rom divmmc "$E/ESXMMC.BIN" $C run 700 "$@"; }
z type '10p7^b6~' run 20 type 's^b^phello^p~' run 300
mdir -i $C ::/ | grep -i hello || { echo "FAIL: not on the card"; exit 1; }
z type 'j^b^phello^p~' run 300 type 'r~' run 30 text | grep '^42' || { echo "FAIL: not back"; exit 1; }
z type '^mls~' run 300 text | grep -i 'hello' || { echo "FAIL: no directory"; exit 1; }
echo "PASS: esxdos"
