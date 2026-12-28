# SR (static recompiler)

Copied from <https://github.com/M-HT/SR>, commit `ac690ddf3010bc3d2c875cb1b5e8da4f53a8d5b3`, by Roman Pauer.

- Included: the `SR` directory without the Judy containers, and the parts of udis86 1.6 that SR compiles.
- Local change: `OUTPUT_TYPE` in `SR_defs.h` can be set from the compiler command line. This project builds with `OUT_X64`.
- License: SR is MIT (see the header of each file), also offered under GPLv2+ and LGPLv2.1+. udis86 is BSD, see `udis86-1.6/LICENSE`.

To update, copy the same files from upstream and apply the change above again.
