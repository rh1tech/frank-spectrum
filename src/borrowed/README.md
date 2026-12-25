# Borrowed code

From [pico-speccy](https://github.com/drewpo28/pico-speccy.git) (GPL-3.0, as this repository is), last changed there in `173a3470 2026-10-13`:

| File | What | Changed here |
|---|---|---|
| `Upd765.cpp/.h` | the uPD765A disk controller as a +3 has it | the time of a byte: 113 T-states, not 112 |
| `DskImage.cpp/.h` | DSK and EDSK images | nothing |

And at `5fb5470c 2026-10-29`:

| File | What | Changed here |
|---|---|---|
| `OpnFm.cpp/.h` | the YM2203's FM half, for TurboSound FM | its debug and board headers are gone, `IRAM_ATTR` is empty; what comes out has 14 bits, not 8 |
| `SAASound.cpp/.h` | the SAA1099, after Dave Hooper's SAASound | the same; a sample buffer of 64; no global objects |

And at `658eabd5 2026-10-12`:

| File | What | Changed here |
|---|---|---|
| `AtEmuCore.cpp/.h` | Espressif's AT commands, for ZiFi | connections of type SSL; the version text; no build guards |
| `Ssh.cpp/.h`, `Sftp.cpp/.h` | an SSH and SFTP client on Mbed TLS | reading only, into a sink; sizes in lists; only host keys whose signature is checked (RSA with SHA-256, ECDSA nistp256) |

`ssh_port.h` and `ssh_mbedtls.h` are ours. The test of the first is `tests/atemu_test.cpp`. The catalogue of the archives, which
`src/net/remote.c` reads, is pico-speccy's as well.

What else its files say about where they come from stays in them. The rules for where INT falls in an RZX (`src/media/rzx.c`)
are from its `Rzx.cpp`, as facts, not as code.

Its authors say in the files what they took from [Fuse](https://fuse-emulator.sourceforge.net/)'s `upd_fdc.c`.
Their tests are `tests/upd765_test.cpp` and `tests/dsk_test.cpp`; only the include paths differ. The sound chips are in our `tests/test_sound.c`.
