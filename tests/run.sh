#!/bin/bash
# frank-spectrum: every test that needs no board, side by side. Builds first.
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/.."
host/build.sh
Z=${Z80_CORE:-z80-core}; [ -d "$Z" ] || Z=../z80-core
B=build-host-tests; O=$B/out; T=testdata; rm -rf $O; mkdir -p $O
names=()
job() { local n=$1; shift; names+=("$n"); { if "$@" > "$O/$n.txt" 2>&1; then echo 0; else echo 1; fi > "$O/$n.status"; } & }
rak() { [ -f "$1" ] || { echo "SKIP: no $1"; return; }
        $B/zxrun 48 roms/48.rom run 120 tape "$1" type 'j^p^p~' until "Result" 60000 text > "$2.log"
        grep "Result: all tests passed" "$2.log" || { grep -i fail "$2.log"; return 1; }; }
job timing $B/test_timing
job timing48 $B/test_timing48 roms/48.rom $T/timing48
job snow $B/test_snow
job sound $B/test_sound
job disk $B/test_disk
job previews $B/test_zxinfo
job tapes $B/test_tape
job szx $B/test_szx
job aytune $B/test_aytune
job gs $B/test_gs
job esxdos tests/esxdos.sh
job devices tests/devices.sh
job net tests/net.sh
job zifi tests/zifi.sh
job remote tests/remote.sh
job cassette $B/test_cassette
job debug $B/test_debug
job zip tests/zip.sh
job mix $B/test_mix
job history $B/test_history
job ahead $B/test_ahead
job upd765 $B/upd765_test
job dsk $B/dsk_test
# TR-DOS 5.03 formats a blank disk, saves a program on it and, after a reset, has it again
trdos() { $B/zxrun pentagon $T/roms/pentagon.rom trdos $T/roms/trdos.rom boot run 300 disk - type '`^0^pt^p~' until '2544/2544' 9000 \
        run 50 type 'y~' run 100 type '10e hello~' run 20 type 't`l15616~' run 200 type 's^phi^p~' run 400 type 'y~' run 50 type 'a~' run 200 \
        type 't`l15616~' run 200 type 'j^phi^p~' run 300 type 'y~' run 50 type 'k~' run 100 text | grep '10 REM  hello'; }
[ -f $T/roms/trdos.rom ] && job trdos trdos
# the same on a Scorpion Turbo+, with the TR-DOS that is in its ROM
scorpion() { $B/zxrun scorpiontp $T/roms/scorpion.rom boot run 300 disk - type '`^0^pt^p~' until '2544/2544' 9000 \
        run 50 type 'y~' run 100 type '10e hello~' run 20 type 't`l15616~' run 200 type 's^phi^p~' run 400 type 'y~' run 50 type 'a~' run 200 \
        type 't`l15616~' run 200 type 'j^phi^p~' run 300 type 'y~' run 50 type 'k~' run 100 text | grep '10 REM  hello'; }
[ -f $T/roms/scorpion.rom ] && job scorpion scorpion
# +3DOS saves a program, NEW, loads it and lists the disk; ENTER first takes a report away
plus3() { $B/zxrun plus3 roms/plus3.rom dsk - run 400 type '_6~' run 150 type '10print 7^b6~' run 60 type 'save ^p' run 9 type 'hello^p~' run 600 \
        type '~' run 50 type 'new~' run 400 type '_6~' run 150 type 'load ^phello^p~' run 700 type '~' run 50 type 'run~' run 100 text \
        type '~' run 50 type 'cat~' run 400 text > $O/plus3.log; grep '^42' $O/plus3.log && grep 'HELLO.*1K' $O/plus3.log && grep '172K free' $O/plus3.log; }
job plus3disk plus3
# the same program put in memory by tape_fast_frame(): BASIC, its variables and all its code have to be right
fast() { $B/zxrun 48 roms/48.rom fast run 120 tape $T/z80/rak/$1.tap type 'j^p^p~' until "Result" 60000 text | grep "Result: all tests passed"; }
job fasttape fast z80ccf
job boot48 $B/zxrun 48 roms/48.rom until "1982 Sinclair" 200
job boot128 $B/zxrun 128 roms/128.rom until "Tape Loader" 300
job bootpentagon $B/zxrun pentagon $T/roms/pentagon.rom until "TR-DOS" 300
job bootplus2 $B/zxrun plus2 roms/plus2.rom until "1982 Amstrad" 300
job machines $B/test_machines
job bootplus3 $B/zxrun plus3 roms/plus3.rom until "A: and M: available" 500
job bootplus2a $B/zxrun plus2a roms/plus3.rom until "M: available" 500
for m in scorpion scorpiontp; do job boot$m $B/zxrun $m $T/roms/scorpion.rom until "1992-94  Scorpion" 400; done
job boottc2048 $B/zxrun tc2048 $T/roms/tc2048.rom until "1982 Sinclair" 300
job boottc2068 $B/zxrun tc2068 $T/roms/tc2068.rom until "1983 Timex" 400
# the whole machine on the board's assembly core, in QEMU, against the C core here
lockstep() {
    local cc="arm-none-eabi-gcc -mcpu=cortex-m33 -mthumb -mfloat-abi=soft -O2 -w -Isrc/core -I$Z/include -I$Z/src" gs= f
    for f in src/core/gs.c $Z/src/z80.c $Z/src/z80_run_m33.S; do
        $cc -DZ80_CONFIG_H='"gs_config.h"' -c $f -o $O/gs_$(basename $f).o || return 1
        gs="$gs $O/gs_$(basename $f).o"
    done
    $cc -DZ80_CONFIG_H='"z80_config.h"' -Isrc/media -Isrc/borrowed -fno-exceptions -fno-rtti $(ls src/core/*.c | grep -v /gs.c) src/core/*.cpp src/media/*.c \
        src/media/*.cpp $(ls src/borrowed/*.cpp | grep -vE "/(Ssh|Sftp)\.cpp") tests/test_lockstep.c $Z/src/z80.c $Z/src/z80_run_m33.S $gs \
        $Z/tests/m33/start.c -T $Z/tests/m33/an505.ld -nostartfiles --specs=rdimon.specs -Wl,--no-warn-rwx-segments,--defsym=__exidx_start=0,--defsym=__exidx_end=0 -lstdc++ -lm -o $O/lock.elf || return 1
    $B/test_lockstep > $O/lock.host || return 1
    qemu-system-arm -M mps2-an505 -display none -serial none -monitor none -semihosting-config enable=on,target=native \
        -kernel $O/lock.elf > $O/lock.qemu || return 1
    cmp $O/lock.host $O/lock.qemu && echo "$(wc -l < $O/lock.host) checksums agree"
}
if command -v arm-none-eabi-gcc >/dev/null && command -v qemu-system-arm >/dev/null; then job lockstep lockstep
else echo "SKIP: lockstep (needs arm-none-eabi-gcc and qemu-system-arm)"; fi
for n in z80ccf z80doc z80docflags z80flags z80full z80memptr; do job $n rak $T/z80/rak/$n.tap $O/$n; done
# the ULA timing tests' pictures: letters that run from the paper into the border without a step
picture() { $B/zxrun "${@:3}" shot $O/$1.ppm && [ "$(shasum < $O/$1.ppm | cut -c1-12)" = $2 ] && echo "the known picture"; }
if [ -f $T/ula/ula48.tap ]; then
    job ula48 picture ula48 22fe85a82497 48 roms/48.rom run 120 tape $T/ula/ula48.tap type 'j^p^p~' run 14000
    # from 48 BASIC, with bank 0 at the top. The 128's tape loader leaves bank 7 there, and with I at #FE it snows:
    # cells shown twice, by Weiv's rule. The second sum only says that nothing has changed.
    job ula128 picture ula128 172b131943fc 128 roms/128.rom run 250 type '_6_6_6~' run 100 tape $T/ula/ula128.tap type 'j^p^p~' run 9500
    job ula128snow picture ula128snow 9891c6161a8b 128 roms/128.rom run 250 tape $T/ula/ula128.tap type '~' run 9500
fi
wait
bad=0
for n in "${names[@]}"; do
    if [ "$(cat $O/$n.status)" = 0 ]; then echo "$n: $(tail -1 $O/$n.txt)"; else bad=1; echo "FAIL $n"; tail -20 $O/$n.txt; fi
done
[ $bad = 0 ] && echo "ALL PASSED" || { echo "FAILED"; exit 1; }
