# On the board

M2 (RP2350B, the bench's `PGA`), 2026-12-25, UART console through the probe: `./build.sh M2 -uart -clean`.

Done:
- boots, 504 MHz, PSRAM and card found; picture right at 720x576;
- `~C selftest~` (300 frames, 48K and 128K): the same checksums as `zxrun MODEL ROM selftest` on the Mac;
- frame time, of 20 ms: BASIC 3.3, the FPGA48 demo 5.1, the ULA128 test 3.9, the same while it snows 7.2;
- ULA128 test in the snow for 9 minutes, sound on HDMI: no late frames, no sound events lost;
- TAP through the ROM's loader, a Z80 snapshot, both from the card;
- HDMI sound (`~C aout hdmi~`): AY notes and the tape are there. The capture stick's pitch is off by up to a fifth
  (frank-sdk's gotcha), the rate is the firmware's own counter's;
- all eleven boards compile; M1, Z0, FN linted. Only M2 has run.
- demos from the card, on HDMI with sound: Shock, Overscan, Eye Ache 2, Mescaline, Aeon, Refresh, Rage; Atari Player.
  Worst frame 9.3 ms. Shock needs 48 mode with the paging open (128 BASIC, `RANDOMIZE USR 0`, `LOAD ""`): SPACE in the
  first part returns to BASIC, and it has overwritten the 128's workspace. `DEMOS-2/a/aeon.tap` reads a TR-DOS disk and
  cannot work from tape; `Demo+3/AEON.TAP` does;
- `~C ls DIR~`, `~C fast 0|1~` (tapes at once, on by default).
- disks: `~C open X.trd~` starts one in TR-DOS (needs `/spectrum/trdos.rom`; `/spectrum/pentagon.rom` is used if there),
  `~C disk B FILE~` only puts it in, `~C boot~` starts again. Shock (128K), D!Halt 2012, Just Scroll, IRIS (Pentagon).
- `~C open X.ay~`: Heresy Demo Epilog.
- all twelve machines (`~C model NAME~`): BASIC takes 3.6 to 4.8 ms a frame, a Pentagon 1024SL at 7 MHz 5.4, a
  Scorpion Turbo+ in turbo 6.9; no late frames. `~C selftest NAME~` agrees with the Mac on plus2, plus3, pentagon1024,
  scorpion, scorpiontp, tc2068. `/spectrum/scorpion.rom` (64 KB: 128, 48, service, TR-DOS), `tc2048.rom` (16 KB),
  `tc2068.rom` (24 KB: home, EXROM), and `profrom.rom` (256 KB) if there is one, have to be on the card;
- a Timex in 512 across (`OUT 255,62`): a line's build 16 us of the 32 there are, no late line IRQs;
- a +3 disk from the card, BraveStarr;
- the menus (`~C key f12 down*2 enter~` presses a PC keyboard's keys): welcome screen, browser with previews, menu, settings.
  They are a 640x480 window in the mode that is there, so the display does not lose the picture; a line's build is 12 us;
- the machine goes on after them where it was. Settings are there again after a restart, and a file starts at boot;
- 640x480 at 50 and 60 Hz: no late frames;
- saving: a program into a TRD (in its place), an SCL (a new TRD beside it), a +3 DSK; each loaded again from the card.

- 2026-12-25, second session, HDMI captured, sound measured from HDMI:
  - RZX: a recording of 10,895 frames to its end; the menu's "Stop the recording";
  - TurboSound FM, SAA1099, Covox: heard, at the right pitch (the capture's 1.12 allowed for);
  - General Sound with 512 KB and with 2 MB: a sample plays, its Z80 is never behind (`~C stat~` says), BASIC-like frames
    take 4 to 5 ms. During its memory test after a reset frames are late (26 ms at worst), for 2.5 or 10 seconds;
  - divMMC: esxDOS boots, SAVE, LOAD, `.ls`, F6's browser, the file still there after a restart;
  - Multiface One, 128 and 3; the Scorpion's monitor; TR-DOS's button (with no disk in it leaves dots on the screen, it
    uses that as its buffer; the same on the Mac);
  - Interface 1: a new cartridge, FORMAT, SAVE, CAT, and LOAD from its file; Interface 2 `.rom`, and Reset with one in;
  - ULAplus: a line 13 us, in 512 across 7 us; Gigascreen: 13 us, found by itself, 3.4 ms a frame;
  - ZIP folders; a disk in one written to and opened again; the printout; F4 and `~C dbg~`; the Extras page.
  - the release image `m2_frank-spectrum_0_01.uf2`: starts, ULA128 test right; while it snows a frame is 10.4 ms now (7.2 was
    measured before; not looked into further: all of that code is in SRAM, half the frame is left).

- 2026-12-25, third session:
  - the history is always on: BASIC on a 48K takes 4.6 ms a frame with it (3.3 before);
  - a recording with F7 in it, 1260 frames, ends on the same screen on the Mac. The card took 13 ms at the longest: no late frame;
  - the debugger: steps back, the last write to an address (FRAMES: the ROM's interrupt), the beam;
  - run ahead: 9.2 ms on a 48K. ULA128 Timing Test in the snow takes 10.9 ms a frame: it is left out there, as it should be;
  - PAL: a line 18 us of 32, no late frames;
  - ZX Net with the Mac over the probe: a program to the Mac, a program's picture (28 packets) from it;
  - the console comes in by interrupts now.

- 2026-12-25, the internet, on the PGA with its Netcard:
  - Virtual TR-DOS in the browser, a game from it that starts by itself; a folder of 777 names; the card's restart when its memory is used up;
  - Add and Forget a server in the menu; ftp.gnu.org in the browser; SFTP with test.rebex.net: list and file, 1.3 s each;
  - ZiFi: a page by HTTP and HTTPS on a 48K, Moon Rabbit on a 128 with esxDOS; the time.

Seen once and not again: General Sound with 2 MB silent on HDMI for two measurements, 4 s and more after `~C aout hdmi~`,
while the Spectrum's program ran. Not explained. Replays of its steps one by one (512 KB to 2 MB
while running, by way of a +3 with a Multiface, the first change from I2S to HDMI after a start) were all heard. If it comes back: `~C stat~` shows its PC,
volumes and samples.

Still to do:
- ZX Net between two boards (so far the other one was a Mac);
- ZX Net by Wi-Fi, end to end: the PGA's Netcard joins, looks for networks and sends, but nothing has come back to it yet, as no relay
  could be reached. Two emulated cards do it on the Mac;
- MRF (a TR-DOS terminal for ZiFi) was not at hand; run-ahead and going back while a program is on the network;
- a real recorder, on a PA, NA, NB or PB: a generic M2 has no tape input. Its level and polarity at the pin are not known;
- saving a UDI (tested on the Mac only), a full card, a card taken out;
- the menus with a real keyboard and a pad; the menus on the boards without HSTX (640x480 lines through the PIO);
- the I2S DAC, by ear;
- USB and PS/2 keyboards, the pad as Kempston (so far keys only came from `~C type~`);
- the USB-console image; the other boards.
- SounDrive (four channels) and F10 held; a Kempston mouse with a real mouse.

On the bench card for these tests, not to be given away: `if1.rom`, `mf1.rom`, `mf128.rom`, `mf3.rom`, `esxmmc.bin`, `gs105b.rom`,
`esxdos.img` in `/spectrum`.
