#!/bin/sh
# frank-spectrum: the menus' screens as PNG files, through the firmware's own drawing code, no board
# needed: build-host-tests/ui/ (or the directory given). Needs python3 with Pillow for the PNGs.
#   SD=/path/to/card DIR=/folder FILES=n KBD=1 host/render.sh [OUT_DIR]
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/.."
OUT=${1:-build-host-tests/ui}; mkdir -p "$OUT"
grep -E "^static const char \*const (dac|gs|cart)_opts" src/frank/menus.c > "$OUT/extras.inc"
sed -n "/^static const si_item_t extras/,/^};/p" src/frank/menus.c >> "$OUT/extras.inc"
${CC:-cc} -std=gnu11 -O1 -g -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -I"$OUT" -Ihost/ui -Isrc/ui -Isrc/ui/fonts -Isrc/media -Isrc/net \
    host/render.c src/ui/*.c src/media/zxinfo.c src/media/tapefile.c src/media/inflate.c src/media/rzxinfo.c src/media/zip.c -lm -o "$OUT/render"
SD=${SD:-testdata} "$OUT/render" "$OUT"
python3 - "$OUT" <<'PY'
import glob, os, sys
from PIL import Image
for p in glob.glob(os.path.join(sys.argv[1], "*.ppm")):
    Image.open(p).save(p[:-4] + ".png")
    os.remove(p)
PY
