# Accuracy

What is compared with a real Spectrum, and what is still open. Run it all with `tests/run.sh`
(a few seconds; the test data is in `testdata/`, outside git).

## Passing

| Area | Test | Result |
|---|---|---|
| Z80 | z80test 1.2a in the emulated 48K, loaded from tape: ccf, doc, docflags, flags, full, memptr | all pass (NEC and ST variants skipped by the program: this is a Zilog NMOS CPU) |
| Z80 | z80-core's own suite: SingleStepTests, FUSE with the T-state of every access, zexall | all pass |
| 48K, 128K, +2 contention, ports, floating bus | `test_timing`: the Sinclair wiki's tables, most of its 1,152,028 cases | all agree |
| +2A, +3 contention (banks 4 to 7, memory only, 129 T-states a line) | `test_timing`, against the pattern two emulators took from photographs of Rak's Timing Test | all agree |
| What each machine has of its own | `test_machines`: paging, locks, port decoding, ROMs, ProfROM planes, even M1, turbo, the SCLD's modes and cartridges, 16 colours, the +3's bus | 608 of 608 |
| +3 disk controller | its authors' tests (`upd765_test`, `dsk_test`); +3DOS saves a program, loads it after NEW, lists the disk | all pass |
| Scorpion Turbo+ with its own TR-DOS | formats, saves, loads after NEW | 2544 of 2544 sectors good |
| 48K timing, cold ULA | Richard Butler's suite (zxspectrum4.net), floating bus cases included | 72 of 72 |
| 48K timing, warm ULA | the same suite's second table | 68 of 72 |
| Border against paper, 48K and 128K | ULA48 and ULA128 Timing Test: letters that run from the paper into the border | no step anywhere, cold or warm; moving the border by +2 or -3 T-states breaks them |
| ULA snow, 48K, 128K, +2 | `test_snow`: Weiv's table, taken from films of real machines, 26,112 fetches | all agree |
| Snow in a program | ULA128 Timing Test loaded from the 128's Tape Loader (bank 7 at #C000, I at #FE) and from 48 BASIC (bank 0) | cells shown twice; the clean picture |
| Beta Disk (WD1793) | `test_disk`, by the ports: step, turn and index times, errors, single and multiple sectors, READ ADDRESS and READ TRACK, writing; TRD, SCL, FDI, UDI | 25 of 25 |
| Beta Disk with TR-DOS 5.03 | formats a blank disk, saves a program, has it again after a reset | 2544 of 2544 sectors good |
| Whole games | `tests/rzx.sh`: 17 recordings from rzxarchive.co.uk (Spectaculator, SPIN, Fuse; 48K, 128K), 1,238,915 frames. Every IN and every opcode fetch has to come where it did | all to the last frame |
| Tapes | `test_tape`: TZX, PZX, CSW, TAP | 17 of 17 |
| Snapshots | `test_szx`: each machine goes on after loading exactly as it did after saving, a disk transfer half done included | 15 of 15 |
| divMMC | `tests/esxdos.sh`: esxDOS 0.8.x boots, saves, loads, lists | pass |
| Interface 1, Multiface, ZX Printer, ULAplus | `tests/devices.sh`, with their own ROMs: FORMAT, SAVE, LOAD, CAT; the menus; LPRINT and COPY | pass |
| General Sound | `test_gs`: its firmware 1.05b finds its memory, takes a sample, plays it | pass |
| Debugger | `test_debug`: a frame in single steps is the same frame, on a 48K, 128K, +3 | the same |
| Going back | `test_history`: 48K, 128K, +3, Pentagon: 40 steps back, over a frame's edge too, each the same machine as it was; who wrote to an address, and when a breakpoint was last met; a search that finds nothing leaves the machine as it is | the same |
| Recording | `test_history`: 299 frames with F7 twice in them, played again, by the rule for unknown players too; one of 1260 frames from the M2, played on the Mac | all to the last frame, the same machine |
| Run ahead | `test_ahead`: 1200 frames with and without it: memory, CPU, picture and sound; and each of 1012 foreseen frames against the one that came | the same |
| ZX Net | `tests/net.sh`: two machines with the Interface 1's own ROM: a program, and 6912 bytes in 27 packets, to a station and to everybody; and the M2 with the Mac, both ways; the same by two emulated Netcards and the relay | byte for byte |
| ZiFi | `tests/zifi.sh`: a BASIC program fetches a page through the 16550; `atemu_test`; on the PGA the same from the internet, HTTP and HTTPS, and Moon Rabbit 1.6 through the ZX-Uno's UART | the page |
| Servers | `tests/remote.sh`: FTP and SFTP servers made for it, wrong passwords, changed and unverifiable host keys, a card out of memory; `ONLINE=1`: the archives | byte for byte |
| A real recorder | `test_cassette`: the ROM loads from times of edges at 95, 100 and 105 % of the speed, unevenly | loads |
| AY files | `test_aytune`: two songs made for it, broken files | all pass |
| Sound | `test_sound`: pitch, envelope, panning, samples a frame | all pass |
| M2 board | `~C selftest~`, 300 frames of 48K, 128K, +2, +3, Pentagon 1024SL, both Scorpions, TC2068; ULA128 Timing Test; Butler's suite finds "TYPE1 (Early) timings" | the Mac's checksums; the right picture |
| The board's assembly core | `test_lockstep`: whole machine in QEMU against the C core, 1700 frames, 700 more of a disk through TR-DOS | the same |

## Open

- **ZX Net** is exact to the packet, not to the T-state: the sender has its answer before the packet is over there, so a SAVE to a
  station that does not listen ends, where a real one waits. Up to four packets wait; one that is refused eight times is dropped.
  A program with network routines of its own works only if it writes to #EF before each byte, as the ROM does.
- **ZiFi** has 115200 baud whatever a program asks for, and no server mode (`AT+CIPSERVER=1`): the Netcard takes no calls.
- **Going back** does not take back what a disk drive was doing, nor a tape's place. In the debugger that shows only in the
  middle of a transfer.

- **Warm ULA, 4 cases** of Richard Butler's suite: without contention 7 (PUSH/POP) and 34 (RST 18), with it 12 (rotates)
  and 27 (BIT/RES/SET (HL)). "Warm" is the ULA a T-state later and INT seen for 33 T-states instead of 32 (any more than
  33 gives the same). What was tried, all of it without success: INT of 32 to 40 T-states, the ULA 0 to 4 later, 142
  different starts in the frame. With the ULA not later at all, 12 and 27 pass and 3 (NOP, LD r,r) fails instead.
  Test 7 never touches contended memory, so no ULA timing can change it; it needs the measured time to be 5 T-states
  longer, and tests 2, 6, 10, 13, 14, 19, 21 and 35 need exactly none. So the table disagrees with itself there. The
  model stays as documented, and is not bent to it. A photograph of the suite on a warm 48K would settle it.
- **Snow, which R**: the address has R as it is on the bus during the refresh, before it counts, as the Z80's timing
  diagrams have it. Two other emulators take it after. The difference is one cell in where the rubbish is from.
- **The 128K's first contended T-state** is 14361 here (the wiki, FUSE); one other project has 14362.
- **The border** is known to its step of 4 T-states, by the two tests above; its place inside that step makes no
  difference to them. Their picture is judged by eye and then held by a checksum.
- **The Pentagon's** numbers: only its frame length and the absence of contention are tested.
- **The +2A's and +3's picture and bus.** The waits are sure. The first byte is on the bus at 14367 here, as in BadZX,
  whose author ran Float+3 and Hikaru's test on it; Xpeccy-plus has a T-state less, and the same test as its witness.
  The picture is 3 T-states after a 128K's, by Xpeccy-plus; BadZX has them alike. Neither test program has been run here.
- **Pentagon**: a cell is read every 4 T-states (before, two and two in 8, as the ULA does it). The first read's place,
  3 T-states before the picture, is a guess. INT is 32 T-states here; FUSE and Xpeccy-plus have 36.
- **Pentagon 1024SL**: after a reset it runs at 3.5 MHz until a program writes to #EFF7, though 0 there means 7 MHz.
  No waits at 7 MHz. Its clock (#BFF7, #DFF7) is missing. The 512 is the common kind, bank bits 6 and 7 of #7FFD.
- **Scorpion**: from the schematics as Xpeccy-plus's author read them. Nothing measured on a real one was run. The
  Turbo+'s waits at 7 MHz give 7578 turns of a loop where 3.5 MHz gives 4424; nobody has a real figure to compare. SMUC
  is missing.
- **Timex**: contention from FUSE's one number (14321); no program that measures it was found. Whether the SCLD's picture
  suffers snow is not known; here it does not. The 60 Hz TS2068 is missing. The TC2068's second joystick is missing.
- **+3 disks** work by sectors, so READ DIAGNOSTIC (whole track) gives data without its gaps. DSK images with
  protection are not tried here, though its authors say several pass.
- `z80ccfscr` shows its result as a pattern; nobody has compared it with the right one.
- `FPGA48all`, `BorderTr` load and draw sensible pictures; not compared with a reference.
- Not found for download: fusetest, btime/stime/ptime, floatspy, ulatest3.

- **Beta Disk**: no program that measures a real drive has been run against it; copy-protected disks (UDI, FDI) not tried.
  Times are in steps of 32 us, a byte. The interface is the plain one: the motor never stops, density is not looked at.

- **Extras**: made from their documentation and tried with their own software; none was compared with a real one. A microdrive has
  no speed of its own: bytes come as fast as the ROM asks. ULAplus's colours are the last ones of a frame for all of it.
- **Gigascreen** shows two frames at once only where 8 neighbouring pixels have no more than two colours in each. In a
  Spectrum's own modes that is always so.
- **States** do not have the memory of a divMMC, Multiface, Interface 1 or General Sound.

Known and accepted:

- An `LD I,A` starts or stops the snow at the end of that line, not at once.
- The +2 is a late machine by default, the 48K and 128K are early ones: so were all that have been measured.
- Some 128Ks crash when it snows. Nobody knows how; not emulated.

## Sources

Beside `src/borrowed/README.md`, which is about code: Sinclair wiki (Contended memory, Contended I/O, Floating bus); FUSE's `libspectrum/timings.c`; ZEsarUX's `contend.c`;
github.com/MrKWatkins/EmulatorTestSuites (the timing suite); github.com/raxoft/z80test; for snow, docs/contention.md of github.com/jonsole/zx-spectrum-emulator (Weiv's table) and
the documentation of github.com/nihirash/xpeccy-plus, compared with github.com/tmjamc/BadZX.
