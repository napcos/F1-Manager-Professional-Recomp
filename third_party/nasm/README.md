# NASM

The Netwide Assembler, version 2.16.01, from `nasm_2.16.01.orig.tar.xz` of Ubuntu (SHA-256 `c77745f4802375efeee2ec5c0ad6b7f037ea9c87c92b149a9637ff099f162558`), which is the release of <https://www.nasm.us/>. It is part of the launcher, which assembles the converted game with it.

- Included: what the assembler needs to write ELF64 objects. Left out: the disassembler, the other object formats, documentation and tests, and the scripts that generated some of the sources.
- Added: `config/config.h`, written by hand for GCC and Clang on Linux and Windows. Upstream makes it with its `configure` script. Visual C++ uses upstream's `config/msvc.h`.
- License: 2-clause BSD, see `LICENSE`.
