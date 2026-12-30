# OpenH264 (decoder)

From <https://github.com/cisco/openh264>, version 2.6.0, by Cisco Systems. `runtime/films.cpp` reads the restored films with it.

- Included: the decoder and what it needs of the common code. Left out: the encoder, the assembly code, tests and build files. The folders are `codec/api/wels` (`api`), `codec/common` and `codec/decoder` with `core` and `plus` together.
- Local change in `decoder/src/rec_mb.cpp`, marked "F1 Manager": in B frames, blocks of 16x8 and 8x16 that mix two pictures got only the second one, and the lower or right half was written to the wrong place. The films of x264 are full of them.
- License: 2-clause BSD, see `LICENSE`. That license is about copyright; patents on H.264 are a separate matter, and Cisco's agreement about them only covers the binaries that Cisco itself distributes.
