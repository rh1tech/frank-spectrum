# Where this is from

[z80-core](https://github.com/rh1tech/z80-core) 41224d5 with the changes that this emulator needs and that are not published there
yet: the time of every bus access (`Z80_BUS_TIME`), and `r_moved`, which counts opcode fetches over `LD R,A`. Without its test
suite, but for what `tests/run.sh` here takes from `tests/m33`. Once that repository has them, this directory becomes a submodule.
`Z80_CORE=<dir>` builds with another checkout.
