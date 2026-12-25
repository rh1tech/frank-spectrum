/* frank-spectrum: the ROMs Amstrad lets emulators carry
 * SPDX-License-Identifier: GPL-3.0-or-later (this file, not the ROMs) */
    .section .rodata.roms, "a"
    .balign 4
    .global rom_48, rom_128, rom_plus2, rom_plus3
rom_48:  .incbin "48.rom"
rom_128: .incbin "128.rom"
rom_plus2: .incbin "plus2.rom"
rom_plus3: .incbin "plus3.rom"
