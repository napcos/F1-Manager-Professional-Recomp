# F1 Manager Professional Recomp

Static recompilation of the DOS game *F1 Manager Professional* (Software 2000, 1997) into a native 64-bit program for Windows and Linux. The game's own code is converted, not rewritten.

You need an ISO image of your own copy of the game to build it. The finished program carries the game's data inside, so it runs without the ISO. For the same reason, **do not share the program you build**: it contains the whole game. No game file, and nothing generated from one, belongs in this repository.

## Status

The converted game starts, plays its films with sound and plays a whole race weekend: practice, qualifying, warm-up and race, with the 3D view. **Expect problems**: there is no music, and only the first race of a season has been tried.

| Part | State |
|---|---|
| Conversion of `F1.EXE` to x64 | Complete, with the hints in `hints/f1` |
| Conversion of the 3D drivers in `3D.RSC` | Complete, with the hints in `hints/drivers` |
| Startup, files, memory (DOS and DPMI calls) | Enough for a race weekend; anything missing stops the program with a message |
| Video (VESA 640x480, VGA 320x200) | Working |
| Window, mouse, keyboard | Working on Windows and Linux; keyboard barely tested |
| Timer | Working |
| Sound of films and effects | Working |
| Menu with screen settings and saved games (F10) | Working, also during a race weekend and in the 3D view |
| Music | To do. It is on audio tracks of the CD, which an ISO file cannot hold |

## Menu

Press **F10** at any time. The game stands still while the menu is open.

- **Salva partita / Carica partita**: six places, in any screen of the game. These are separate from the game's own saves, which still work.
- **Schermo**: window or full screen, size of the window, and the shape of the picture: widescreen (see below), the original 4:3, or stretched to fill the window. The game itself still draws 640x480.
- **Filtro**, in the same place: how that picture is enlarged. *HD* removes the dots of the 256-colour palette and keeps edges sharp. *Morbido* only blends pixels, *Nessuno* shows them as squares.
- **Trucchi**: cheats, for the team of the player whose turn it is.
  - *Soldi*: type the exact amount of money you want, up to 999,999,999. The difference is booked under *Banca* in the balance sheet, which only lists what came in and went out during the season.
  - *Sviluppo istantaneo*, *Produzione istantanea*: new designs and ordered parts are ready at once. An open list of orders shows it only when it is opened again.
  - *Esperienza componenti*: every design always has all its experience points, also while you spend them in *ridisegna*. Such a design gets five stars.
  - *Morale dei piloti*, *Morale dello staff*: motivation of the drivers, and motivation and happiness of the five departments, always at 100.
- **Esci dal gioco**: with or without saving first.

The cheats stay on until you turn them off, also after a restart. Development, experience and production go back to normal when the game's lists are nearly full (300 designs, 850 parts), because the game does not check for their end.

The page **Schermo** also says what draws the window: Vulkan with the name of the graphics card, or the processor.

Saves and settings are in `f1-data/menu` next to the program. A save holds the memory of the running program, so it only fits the same conversion of the game: a build with different hints in `hints/f1`, and on Windows any other build, may refuse it. Linux and Windows saves cannot be exchanged.

## High-definition backgrounds

With a file `f1-hd.dat` next to the program, the backgrounds appear in high definition and fill a wide screen. The game still draws its own picture: where that shows a known background, the large one is used instead, and what the game draws on it stays visible. Areas in the colour of the player's team keep changing with the team, films such as the milling machine in the factory have large frames, and the notification icons move to the corner of the wide screen. Screens that are not in the file look as before.

The file holds graphics made from those of the game, so it is not in this repository and must not be published. `tools/hd/pack.py` makes it from a folder of pictures and describes that folder.

## Drawing

The window is drawn by the graphics card through Vulkan, on a thread of its own, so the game does not wait for it. The program finds the Vulkan library of the system when it starts and prints which card it uses. On Linux that needs the Vulkan driver of the card (on Arch Linux `vulkan-radeon`, `vulkan-intel` or `nvidia-utils`), and nothing more to build it.

Without Vulkan, or when it stops working, the processor makes the same picture, which is much slower with the HD filter in a large window. `--no-vulkan` chooses that on purpose.

`runtime/gpu.cpp` draws, with the shaders in `runtime/shaders`. They are compiled into `spirv.inc`, which is in the repository: run `runtime/shaders/compile.sh` after changing one. They do the same as `runtime/upscale.cpp` and `Scenery::blend`, which are for computers without Vulkan: keep both alike.

## How it works

1. CMake takes `F1.EXE` and `3D.RSC` out of your ISO and checks that they are the supported versions.
2. [SR](https://github.com/M-HT/SR), in `third_party/sr`, disassembles `F1.EXE` and writes x64 assembly. It reads hints from `hints/f1`.
3. `near-jumps` gives every branch room for the longer x64 code.
4. NASM assembles the result into one object file.
5. The object is linked with `runtime`, which stands in for DOS and the PC hardware. Converted code calls it for every interrupt and port access.
6. `attach-disc` adds the ISO to the end of the program, which makes it about 500 MB.

The program reads the game files from its own copy of the disc and never changes it. Whatever the game writes goes to `f1-data` next to the program, and those files then take priority over the disc.

The menu stops the game between two of its instructions, where all its registers are on its own stack. A saved game holds the game's memory and the state of the runtime at that moment, so it works in any screen. Everything it can point to must be at the same address when it is loaded: on Linux the linker puts those sections at fixed addresses.

Converted code uses 32-bit addresses, some of them fixed: DOS memory at `80000h` and the VGA window at `A0000h`. The program is therefore linked at a low fixed address. On Windows it starts itself a second time when something already occupies that memory.

The game draws the track with a 3D library that loads its drivers from `3D.RSC` while the game runs. They are x86 code too, so they are converted in advance: `link-drivers` joins the four of them into one executable, which then goes through steps 2 to 4. When the game loads a driver, the runtime points it to the converted code. The library also relies on failing divisions being skipped, which the runtime does with a signal or exception handler.

The game mixes its own sound with the Miles Sound System 3.50. The runtime takes the place of that library's Sound Blaster 16 driver and sends the mixed sound to the system.

### Hints

| File | Purpose |
|---|---|
| `fixup_interpret_as_code.sci`, `fixup_do_not_interpret_as_code.sci` | Addresses in the code segment that hold code and data. Generated by `tools/find_code_data.py`. |
| `instruction_replacements.sci` | Instructions SR cannot convert, and code that must behave differently outside DOS. |
| `global_aliases.sci` | Names for addresses the runtime uses. |

Addresses are for the `F1.EXE` with SHA-256 `7fa367e78a3ed20ddbb4aecf52e1b88bfa7422e178b7274ea076e1039507be25`, loaded at `0x10000`. Those in `hints/drivers` are for the executable that `link-drivers` makes from `3D.RSC`. Some addresses marked as data may be code that is only reached in ways the script cannot follow; running into one crashes the program.

## Build

You need CMake 3.20, a C++20 compiler for x86-64, and [NASM](https://www.nasm.us/). NASM 2.15.03 to 2.15.05 have a bug that breaks SR's output.

### Linux

These steps were tested on Ubuntu 24.04, and the parts without SDL also with the compiler, C library and NASM version of Arch Linux.

1. Install the tools.

   Arch Linux:

   ```sh
   sudo pacman -Syu --needed base-devel git cmake nasm sdl2-compat
   ```

   Ubuntu 24.04 or later (22.04 ships one of the NASM versions that do not work):

   ```sh
   sudo apt update
   sudo apt install git build-essential cmake nasm libsdl2-dev
   ```

2. Get the source:

   ```sh
   git clone https://github.com/napcos/F1-Manager-Professional-Recomp.git
   cd F1-Manager-Professional-Recomp
   ```

3. Build and test. Give the path to your ISO, here `F1_PRO.iso` in the folder above:

   ```sh
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DF1_ISO=../F1_PRO.iso
   cmake --build build --parallel
   ctest --test-dir build --output-on-failure
   ```

4. Play:

   ```sh
   ./build/f1
   ```

   You can move `build/f1` wherever you like; it needs no other file of the game.

### Windows

Run this in a Visual Studio developer prompt:

```sh
cmake -S . -B build -A x64 -DF1_ISO=C:/path/to/F1_PRO.iso
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The result is `f1.exe` in `build/Release`. Copy it wherever you like; it needs no other file.

### Windows from Linux

MinGW-w64 builds the same Windows program without leaving Linux. These steps were tested on Arch Linux and Ubuntu 24.04, and the result under Wine.

1. Install the tools. SDL is not needed here.

   Arch Linux:

   ```sh
   sudo pacman -Syu --needed base-devel git cmake nasm mingw-w64-gcc
   ```

   Ubuntu 24.04 or later:

   ```sh
   sudo apt update
   sudo apt install git build-essential cmake nasm g++-mingw-w64-x86-64
   ```

2. In the source directory, build into a directory of its own:

   ```sh
   cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release -DF1_ISO=../F1_PRO.iso
   cmake --build build-windows --parallel
   ```

The result is `build-windows/f1.exe`. Copy that one file to the Windows PC; it needs no DLL and no other file.

### Options and tools

`--no-vulkan` draws without the graphics card, and `--slow-vulkan` accepts a Vulkan driver that is itself a program, such as Mesa's llvmpipe, for tests. `--trace` prints every DOS call. `--screenshot file.bmp` keeps saving the picture. `--record file.wav` saves the sound instead of playing it. With `--screenshot`, the game also runs where there is no desktop.

With `-DF1_TOOLS_ONLY=ON`, only the tools, the runtime and the tests are built, without an ISO. The tests convert, assemble, link and run a tiny DOS program made for the purpose, so they need no game file.

`le-tool` inspects DOS LE executables: `le-tool inspect F1.EXE`.

## License

Copyright (C) 2026 Napcos

The code of this project is free software under the [GNU General Public License, version 3](LICENSE). It comes without any warranty. If you distribute a changed version, you must publish its source under the same license.

The license does not cover:

- **The game.** *F1 Manager Professional*, its program, graphics, sound and trademarks belong to their owners. Nothing here gives you rights to them, so do not share the program you build, your ISO or `f1-hd.dat`.
- **Third-party code**, which keeps its own licenses, listed below.

## Third-party code

See `third_party/sr/README.md` for the origin and licenses of SR and udis86, and `third_party/vulkan/README.md` for the Vulkan headers. The menu uses stb_truetype and the high-definition backgrounds use stb_image, both from [stb](https://github.com/nothings/stb) (public domain or MIT). The menu's font is [Barlow Condensed](https://github.com/jpt/barlow) (SIL Open Font License, in `third_party/barlow/OFL.txt`).
