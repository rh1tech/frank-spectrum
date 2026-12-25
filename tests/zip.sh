#!/bin/bash
# ZIP files made here: stored, deflated, in folders, with a comment
# SPDX-License-Identifier: GPL-3.0-or-later
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
mkdir -p "$D/a/games/deep"; cp roms/48.rom "$D/a/games/one.sna"; cp roms/plus3.rom "$D/a/games/deep/two.dsk"; : > "$D/a/empty.tap"
head -c 70000 /dev/zero > "$D/a/zeros.tap"
(cd "$D/a" && zip -q -r ../d.zip . && zip -q -0 -r ../s.zip . && zip -q -r ../c.zip . && echo "a comment" | zip -q -z ../c.zip)
build-host-tests/test_zip "$D/d.zip" "$D/s.zip" "$D/c.zip"
