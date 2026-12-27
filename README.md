# frank-spectrum

A cycle-accurate ZX Spectrum for the RP2350: the 48K, 128K, +2, +2A and +3, the Pentagon, the Scorpion and
the Timex machines, on HDMI, VGA or composite, with tapes, disks and snapshots from an SD card, and with a network card, from the internet.
Accuracy is measured, not claimed: [docs/ACCURACY.md](docs/ACCURACY.md) says what is compared with a real machine, and what still
differs. The boards (frank-sdk board files, 504 MHz; the Fruit Jam at its own clock):

| Board | Image | Sound | USB keyboard, mouse, pads | Tested |
|---|---|---|---|---|
| FRANK M2 (Murmulator 2.0) | `m2_frank-spectrum_A_BB.uf2` | HDMI, I2S DAC | native port | yes |
| FRANK PGA rev A | `pa_frank-spectrum_A_BB.uf2` | HDMI, I2S DAC | native port | yes |
| FRANK PGA rev B | `pb_frank-spectrum_A_BB.uf2` | HDMI, I2S DAC | native port | built, not run |
| FRANK M1 (Murmulator 1.x, Pico 2) | `m1_frank-spectrum_A_BB.uf2` | HDMI (PIO), I2S DAC | native port | built, not run |
| FRANK Next rev A (the master) | `na_frank-spectrum_A_BB.uf2` | HDMI, codec | native port | built, not run |
| FRANK Next rev B (the master) | `nb_frank-spectrum_A_BB.uf2` | HDMI, codec | native port | built, not run |
| FRANK Z0 | `fz_frank-spectrum_A_BB.uf2` | HDMI, codec | PIO-USB | built, not run |
| FRANK Nano | `fn_frank-spectrum_A_BB.uf2` | HDMI | PIO-USB | built, not run |
| Waveshare RP2350-PiZero | `z0_frank-spectrum_A_BB.uf2` | HDMI (PIO), an I2S module | native and PIO-USB | yes |
| Olimex PICO-PC, Pico 2 | `op_frank-spectrum_A_BB.uf2` | HDMI, PWM | native port | built, not run |
| Olimex RP2350pc | `ol_frank-spectrum_A_BB.uf2` | HDMI, codec | native port | built, not run |
| Adafruit Fruit Jam | `af_frank-spectrum_A_BB.uf2` | HDMI, codec | PIO-USB | built, not run |
| FRANK M2, VGA | `m2_frank-spectrum_vga_A_BB.uf2` | VGA, I2S DAC | native port | yes |
| FRANK M1, VGA | `m1_frank-spectrum_vga_A_BB.uf2` | VGA (PIO), I2S DAC | native port | built, not run |
| FRANK PGA rev B, VGA | `pb_frank-spectrum_vga_A_BB.uf2` | VGA, I2S DAC | native port | built, not run |
| Olimex PICO-PC, Pico 2, VGA | `op_frank-spectrum_vga_A_BB.uf2` | VGA, PWM | native port | built, not run |
| FRANK PGA rev B, composite from one pin | `pb_frank-spectrum_cvbs_A_BB.uf2` | composite (NTSC), I2S DAC | native port | yes |
| FRANK M2, composite | `m2_frank-spectrum_composite_A_BB.uf2` | composite (PAL), I2S DAC | native port | built, not run |

![Welcome screen](screenshots/welcome.png)
![File browser](screenshots/files.png)
![ULA128 Timing Test: the letters run from the paper into the border](screenshots/ula128.png)
![Menu](screenshots/menu.png)
![Settings](screenshots/settings.png)
![The debugger, back at who wrote to an address](screenshots/debugger.png)
![The beam, and the T-states the ULA held the CPU for](screenshots/beam.png)
![A PAL television](screenshots/pal.png)
![Moon Rabbit, a gopher browser, on the network card](screenshots/moonrabbit.png)

From an M2's HDMI; the last one is from the desktop build.

| | |
|---|---|
| CPU | RP2350 at 504 MHz (1.65 V), both cores: the machine on one, picture and sound on the other |
| Memory | 520 KB SRAM, 8 MB PSRAM |
| Machines | 48K (issue 2 and 3), 128K, +2, +2A, +3, Pentagon 128, 512 and 1024SL, Scorpion ZS-256 and Turbo+, TC2048, TC2068 |
| Video | 720x576 at 50 Hz with the whole border, 640x480 at 50 or 60 Hz |
| Sound | beeper, AY, TurboSound, TurboSound FM, Covox, SounDrive, SAA1099, General Sound; over HDMI or the board's DAC |
| Input | USB and PS/2 keyboard, USB and NES or SNES pads, Kempston mouse |
| Files | TAP, TZX, PZX, CSW; SNA, Z80, SZX; RZX; TRD, SCL, FDI, UDI, DSK; MDR, ROM, DCK, AY, POK; ZIP; on a FAT32 or exFAT SD card |
| Network | with a FRANK Netcard: archives in the browser, FTP and SFTP, ZiFi for programs, ZX Net |

A frame has 20 ms. Measured on the M2 and the PGA:

| | ms a frame |
|---|---|
| BASIC, 48K | 4.6 |
| BASIC, Pentagon | 5.0 |
| ULA128 Timing Test in the snow | 10.9 |
| Run ahead, 48K | 9.2 |

## Installing

1. Put tapes, snapshots and disks on the SD card, anywhere; the browser starts in `/ZX` if there is one.
2. Flash your board's image: hold BOOTSEL, plug in, copy the UF2 to the drive. There is no release yet: see *Building*.
3. ROMs of the machines and extras that are not in the image go into `/spectrum`: see *Machines and their ROMs*.

The settings are in `/spectrum/settings.ini`, states, pictures and recordings beside it.

## Using it

| Key | Pad | |
|---|---|---|
| F11 | the menu's Files | the file browser: ENTER loads and runs, INS only inserts, TAB chooses the drive, letters jump |
| F12 | SELECT+START, or Home | the menu: tape, disks, reset, TR-DOS, settings |
| F9 | | start or stop the tape |
| F5, F8 | SELECT+R, SELECT+L | save and load the quick state; eight more are in the menu |
| F7 | | two seconds back, and again, up to 48 |
| F10 | | as fast as it goes, while it is held |
| F6 | | the button of a Multiface, divMMC, Beta Disk or Scorpion |
| F4 | | the debugger |
| Print Screen | | a PNG into `/spectrum/pictures` |
| | SELECT | a keyboard on the screen |
| CTRL, ALT | | SYMBOL SHIFT |
| ESC, TAB | | BREAK, extended mode |

It opens TAP, TZX, PZX, CSW; SNA, Z80, SZX; RZX recordings; TRD, SCL, FDI, UDI, DSK (the +3's); MDR, ROM (Interface 2, 16 KB),
DCK, AY and POK. A ZIP is a folder: what is opened in it is put into `/spectrum/unzipped` first. What a program writes to a disk goes into its
file on the card about two seconds later. An SCL or FDI is never changed: a TRD is made beside it (a UDI, if the disk is
in a format of its own). The settings are in `/spectrum/settings.ini`; `~C set~` on the console lists them, `~C set KEY VALUE~` changes one.

### Machines and their ROMs

48K (issue 2 and 3), 128K, +2, +2A and +3 have their ROMs in the image, as Amstrad allows. The others want a
file on the card: `/spectrum/scorpion.rom` (64 KB) or `profrom.rom` (256 KB), `tc2048.rom` (16 KB), `tc2068.rom`
(24 KB: home, then EXROM), `trdos.rom` (16 KB) for the Beta Disk. The Pentagons use `pentagon.rom` (32 KB) if it is there.

### What can be plugged in

Settings, Sound and Extras: TurboSound and TurboSound FM, Covox and SounDrive, SAA1099, General Sound (its Z80 too), a
Kempston mouse, ULAplus, a ZX Printer, and at the back one of these. None of the ROMs is in the image; they go into `/spectrum`:

| | Files |
|---|---|
| General Sound | `gs105b.rom` (32 KB) |
| divMMC with esxDOS | `esxmmc.bin` (8 KB) and `esxdos.img`, the image of an SD card with esxDOS's folders on it |
| Multiface One, 128, 3 | `mf1.rom`, `mf128.rom`, `mf3.rom` (8 KB) |
| Interface 1, and its microdrives | `if1.rom` (8 KB) |

The divMMC sees the image, never the card itself. The image may be shorter than its file system says: it grows when it is
written to. With 2 MB the General Sound tests its memory for 10 seconds after a reset, as the real one does.

The ZX Printer is not there while a Covox is at the same port.

How exact each one is, and what is not known: [docs/ACCURACY.md](docs/ACCURACY.md).

### Going back, and recordings

The last 48 seconds are kept, every IN with them (Settings, Media, "Going back"). F7 goes back two seconds. The debugger goes
back by single instructions. Not on machines with more than 128 KB; with an Interface 1 or a Multiface there is only F7.

"Record from here" in the menu writes an RZX into `/spectrum/recordings`, for other emulators too. F7 while it records takes the
recording back as well: what went wrong is not in it. Tapes load at their own speed meanwhile. A reset, a cheat, a changed
setting, a loaded state, or a step back in the debugger end it; so does the menu.

### The debugger

F4 stops the machine. Its keys, besides the ones on the page:

| | |
|---|---|
| S or right, O, R, F, G | a step, over a CALL, to the return, a frame, go on |
| left, P | a step back; back to the frame's start |
| L | asks for an address, and goes back to the last instruction that wrote to it |
| U | back to the last time that it was at a breakpoint |
| T | the beam: where it is, and what the frame has done until then: T-states that the ULA held the CPU for in red, writes to the screen in green, to the border in yellow, to the AY and the beeper in cyan, paging in magenta |

### A picture sooner, and an old one

Settings, Controls, "Run ahead" shows the next frame already, and takes it back: a program that answers a key a frame later answers at
once. It needs a second frame's time; where there is not enough, it is left out. Settings, Picture, "Tube" has scanlines, and a PAL
television's colours.

### A real cassette recorder

On PA, NA, NB and PB, which have a tape input: Settings, Media, "Real recorder", then `LOAD ""`.

### Two boards on ZX Net

With an Interface 1 in each (`if1.rom`) and "ZX Net" on: one's console TX to the other's RX, both ways, and GND to GND. Then as the
Interface 1's manual has it: `FORMAT "n";1` here, `FORMAT "n";2` there, `SAVE *"n";2` and `LOAD *"n";1`. The images of
`release.sh` have the console on the UART. Station 0 is everybody. On the desktop `zxrun` is a station too: `tests/net.sh`.

#### By Wi-Fi

With a [FRANK Netcard](https://github.com/rh1tech/frank-netcard) in each board, the two need no wire. In Settings, Network:

- "ZX Net" is Wi-Fi. "Netcard's pins": the board's own socket (PA and PB: GPIO 38 and 39), or any two pins with a hardware UART that
  the board does not use, TX to the card's RX and the next one to its TX. Pins that a gamepad has too can be the card's, not both.
- "Look for networks" lists what the card hears; choose one and type the password, on a keyboard or with a pad. Both are kept in
  `/spectrum/wifi.txt`: the name in the first line, the password in the second, not encrypted.
- "Relay": the card's firmware cannot be called by another card, so a computer that both reach passes the packets on:
  `python3 tools/zxnet-relay.py`, UDP port 1982. At home, or on the internet; its firewall has to let that port in.
- "Room": two machines with the same one are connected; a third is told that it is full. The packets are not encrypted.

`~C esp~` says how the card is, and `~C esp AT+VER~` sends it a line.

### The internet

With a FRANK Netcard and Settings, Network, "Netcard" on (network and password as above; no relay is needed):

- **Files.** The browser (F11) has a folder "Internet" at the card's root: Virtual TR-DOS, World of Spectrum, ZX-Art and others, by the
  public catalogue of pico-speccy. A game starts from there; what was fetched stays in `/spectrum/online`.
- **Your own server.** "Add a server": `ftp://` or `sftp://`, address, folder, user, password. They are kept in `/spectrum/servers.txt`,
  not encrypted. Reading only. SFTP wants a password login and an RSA or ECDSA (nistp256) host key; a server that has only Ed25519 is refused.
  The key seen first is kept in `/spectrum/known_hosts.txt`, and another one later is refused.
- **ZiFi.** A network card for the Spectrum's own programs, with Espressif's AT commands: ZiFi's and the 16550's ports at #EF, and the
  ZX-Uno's UART at #FC3B/#FD3B. With an Interface 1 only the last, as #EF is the Interface's. Moon Rabbit (a gopher browser; 128K, esxDOS)
  works. Programs that wait to be called, as BridgeZX does, cannot: the card's firmware takes no calls.
- **The clock** is set from pool.ntp.org, the board's clock chip too. "Time zone" is yours to set; there is no summer time.

The card does not check the certificates of HTTPS servers. After some twenty HTTPS connections it is short of memory; it is then
restarted by itself, which takes about ten seconds.

`~C online~` tells the state, `~C online net:/PLACE/FOLDER~` lists a folder.

## Building

Needs the Pico SDK 2.2.0 (`~/pico/pico-sdk` or `PICO_SDK_PATH`), the Arm GNU toolchain 14, CMake and Ninja.

```
git clone --recursive https://github.com/rh1tech/frank-spectrum
cd frank-spectrum
./build.sh M2          # USB is the console (CDC): build-m2/m2_frank-spectrum.uf2
./build.sh M2 -uart    # USB is the host for keyboard, mouse and pads; the console is on the UART
./flash.sh M2          # flashes it with nobody at the board
./release.sh [A.BB]    # the -uart images of every board, in release/
```

Boards: M2 M1 PA PB NA NB FZ FN Z0 OP OL AF. `-clean` starts afresh. The option stays with the build directory: `-usb` goes back.
The board code is [frank-sdk](https://github.com/rh1tech/murr) (the submodule; `FRANK_SDK=<dir>` builds against another checkout).

## How it works

- **The Z80** ([z80-core](https://github.com/rh1tech/z80-core), Cortex-M33 assembly here, C on a computer) says at which T-state
  each access is on the bus. Memory that the ULA contends has no pointer in the page tables, so only those accesses cost a call.
- **The ULA** runs behind the CPU and catches up to the exact T-state at a write to the screen, an OUT to the border or the paging, a
  read of the floating bus. Multicolour, border effects, the floating bus and snow all come from that one model.
- **Each machine** is a table: clock, lines, contention, paging, ports, what is at the back (`src/core`, `src/media`). This code
  knows nothing of the board, and is the same in the tests on a computer.
- **Sound** is a queue of register writes with their T-states, rendered on the other core.
- **Going back** keeps the machine now and then and every IN between, and runs it again from there.

## Development and testing

```
tests/run.sh           # every test that needs no board, side by side
tests/rzx.sh           # whole games from RZX recordings, to their last frame
host/build.sh          # zxrun, the machine without a window: build-host-tests/zxrun
host/render.sh         # the menus' screens as pictures
```

The test data is other people's and not in the repository: `testdata/`, described in [docs/ACCURACY.md](docs/ACCURACY.md). A test without
its data fails or is skipped, and says which. The assembly core is compared with the C core in QEMU (`qemu-system-arm`).

The console answers `~C help~`; some of its commands:

| | |
|---|---|
| `open FILE`, `disk [A-D] FILE`, `model NAME` | run a file, put a disk in, change the machine |
| `type TEXT`, `key KEY...`, `pad BUTTON...` | the Spectrum's keys, a PC keyboard's, a pad's |
| `set [KEY VALUE]` | the settings |
| `stat`, `selftest`, `bootinfo` | frame time, checksums to compare with `zxrun`, why it started |
| `esp`, `online` | the network card, the internet |
| `~BOOT~`, `~RST~` | into BOOTSEL, restart |

What has been tried on a board and what has not: [docs/BOARD_TODO.md](docs/BOARD_TODO.md).

`tools/install-hooks.sh`, once per clone, sets the git hooks.

## Credits

The machines
- **Sinclair Research**, **Amstrad**, **Timex**; **Technology Research** (Beta Disk, TR-DOS); the makers of the Pentagon and the Scorpion

Code
- **[pico-speccy](https://github.com/drewpo28/pico-speccy)** (drewpo28 and its other authors): the uPD765A and DSK images, the YM2203's FM,
  ESP's AT commands, SSH and SFTP, and the public catalogue of the archives. What was changed: [src/borrowed](src/borrowed/README.md)
- **Dave Hooper**: SAASound, the SAA1099
- **[Fuse](https://fuse-emulator.sourceforge.net/)**: parts of the disk controller, by way of pico-speccy; its tests of the Z80
- **Rasmus Andersson** and the Inter Project Authors: the font Inter
- **Raspberry Pi Ltd**: the [Pico SDK](https://github.com/raspberrypi/pico-sdk); **Mbed TLS**, for SFTP
- [frank-sdk](https://github.com/rh1tech/murr): clocks, PSRAM, the console, HDMI and its sound, the codecs, the microSD, USB and PS/2;
  its own credits are in its README

Tests and measurements of real machines
- **Patrik Rak** (z80test), **Richard Butler** (the 48K timing suite), **Weiv** (the snow), the authors of the ULA48 and ULA128 Timing
  Tests, the Sinclair wiki, rzxarchive.co.uk

RP2350 emulator
- **Mikhail Matveev** ([rh1.tech](https://rh1.tech), xtreme@rh1.tech): the emulator, z80-core, the menus (from frank-c64)

## Licenses

- Our code is **GPL-3.0-or-later** ([LICENSE](LICENSE)). Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>.
- `z80-core` is GPL-3.0-or-later; `src/ui`, from frank-c64, is GPL-2.0-or-later; `src/borrowed` is GPL-3.0, its files say whose.
- Inter is under the SIL Open Font License (`src/ui/fonts/OFL.txt`).
- `frank-sdk` (the submodule) is MIT; its third-party code keeps its own licences, listed in its LICENSE.
- `roms/`: the ROMs of the 48K, 128K, +2 and +3 are copyright Amstrad plc. Amstrad has kindly given its permission for their
  distribution with emulators, and keeps the copyright. They are not under the GPL.
- TR-DOS, esxDOS, General Sound, Interface 1, Multiface, Scorpion and Timex ROMs, and games, are not included.
