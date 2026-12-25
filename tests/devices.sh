#!/bin/bash
# what one plugs in, with its own ROMs: the ZX Printer, a microdrive, the Multifaces, ULAplus
# SPDX-License-Identifier: GPL-3.0-or-later
cd "$(dirname "$0")/.."
X=build-host-tests/zxrun; R=testdata/roms; O=build-host-tests/out; mkdir -p $O; bad=0
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; bad=1; fi; }
$X 48 roms/48.rom printer run 120 type '10`c^phello^p~' run 10 type 'r~' run 200 type '10p~' run 10 type 'z~' run 900 paper $O/p.pbm > $O/p.log
ok "LPRINT and COPY: 8 lines and 176" 'grep -q "^184 lines" $O/p.log'
if [ -f $R/if1-v2.rom ]; then
    $X 48 roms/48.rom if1 $R/if1-v2.rom - run 120 type '`^0^pm^p^o1^o^pfrank^p~' run 3000 text type '10p7^b6~' run 20 type 's^b^pm^p^o1^o^phello^p~' run 1500 text mdr $O/a.mdr > $O/mdr1.log
    $X 48 roms/48.rom if1 $R/if1-v2.rom $O/a.mdr run 120 type 'j^b^pm^p^o1^o^phello^p~' run 1500 type 'r~' run 50 text type '`^91~' run 1500 text > $O/mdr2.log
    ok "FORMAT, SAVE, LOAD on a microdrive" 'grep -q "^42" $O/mdr2.log'
    ok "CAT" 'grep -q "^frank" $O/mdr2.log && grep -q "^hello" $O/mdr2.log'
fi
mf() { $X $1 $2 mf $R/$3.rom run 400 nmi run 100 text | grep -q -i 'multiface'; }
[ -f $R/mf1.rom ] && { ok "Multiface One" 'mf 48 roms/48.rom mf1'; ok "Multiface 128" 'mf 128 roms/128.rom mf128'; ok "Multiface 3" 'mf plus3 roms/plus3.rom mf3'; }
# OUT 48955,15: OUT 65339,28: OUT 48955,64: OUT 65339,1: paper 7 is red then
$X 48 roms/48.rom ulaplus run 120 type '10`^o48955^n15^z`^o65339^n28^z`^o48955^n64^z`^o65339^n1~' run 10 type 'r~' run 60 shot $O/plus.ppm > /dev/null
ok "ULAplus: the paper is red" 'python3 -I -c "
d=open(\"$O/plus.ppm\",\"rb\").read()
h,b=d.split(b\"255\n\",1)
w=int(h.split()[1])
p=(100*w+w//2)*3
raise SystemExit(b[p:p+3]!=bytes((255,0,0)))"'
ok "an Interface 2 cartridge" '$X 48 roms/48.rom rom roms/48.rom until "1982 Sinclair" 200 > /dev/null'
[ $bad = 0 ] && echo "PASS: devices"; exit $bad
