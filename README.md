<p align="center">
  <img src="docs/logo.png" alt="F1 Manager Professional Remastered" width="720">
</p>

# F1 Manager Professional Recomp

<a href="https://recomplauncher.com/game/f1-manager-professional-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Static recompilation of the DOS game *F1 Manager Professional* (Software 2000, 1997) into a native 64-bit program for Windows and Linux. The game's own code is converted, not rewritten.

You need an image of your own copy of the game's CD, in Italian or in English. The launcher converts it and installs a program that carries the game's data inside, so it runs without the disc. For the same reason, **do not share the installed program**: it contains the whole game. No game file, and nothing generated from one, belongs in this repository.

## Status

The game speaks the language of its disc: the texts, the data and even the program are different. The launcher recognizes by itself whether a disc is Italian or English and refuses other languages, which are not supported. This choice has nothing to do with the language of the launcher and of the F10 menu, which you can change.

The converted game starts, plays its films with sound and plays a whole race weekend: practice, qualifying, warm-up and race, with the 3D view. **Expect problems**: there is no music, and only the first race of a season has been tried.

| Part | State |
|---|---|
| Conversion of `F1.EXE` to x64 | Complete, with the hints in `hints/f1` (Italian) and `hints/f1-english` |
| Conversion of the 3D drivers in `3D.RSC` | Complete, with the hints in `hints/drivers` |
| Startup, files, memory (DOS and DPMI calls) | Enough for a race weekend; anything missing stops the program with a message |
| Video (VESA 640x480, VGA 320x200) | Working |
| Window, mouse, keyboard | Working on Windows and Linux; keyboard barely tested |
| Timer | Working |
| Sound of films and effects | Working |
| Menu with screen settings and saved games (F10) | Working, also during a race weekend and in the 3D view |
| Launcher | Working on Linux, and on Windows under Wine |
| 3D view in the size of the window, with high-definition textures | Working, needs Vulkan |
| Ray tracing in the 3D view | Working, tried on a GeForce RTX 4050 under Proton; not yet on a Radeon |
| DLSS and FSR 4 in the 3D view | FSR 3.1 works on a GeForce RTX 4050 under Proton. DLSS and FSR 4 are not confirmed yet on the cards they are for |
| Editor for people, teams, engines, sponsors, circuits, past seasons, liveries and backgrounds | Working |
| Music | To do. It is on audio tracks of the CD, which an ISO file cannot hold; the launcher copies them from a BIN/CUE image |

## Launcher

`f1-launcher` is one file with everything needed to make the game: no compiler and no terminal. It asks for four things:

1. **The disc**: an ISO file, or a BIN file with its CUE sheet. A BIN/CUE image also has the music, which goes to the folder `music` as WAV files. The game does not play them yet.
2. **The HD graphics**, optional: the [high-definition backgrounds, letters and buttons](#high-definition-graphics). *Download* gets the file for the language of your disc, about 240 MB, and puts it into the game's folder. *Choose file* takes an `f1-hd.dat` that you already have.
3. **The HD films**, optional: the [restored films](#high-definition-films), about 540 MB, with the same two buttons. The file is called `f1-film.dat` and works with either language.
4. **The folder** to install to. Saved games in it stay when you install again, for example with a newer launcher.

At the end it lets the graphics driver compile the game's shaders, which are kept in `f1-data/shaders.bin`. The game renews them by itself after a change of driver or graphics card.

After that you are on its first page, as the next time you open it. The launcher stays open while you play; until the game ends it cannot install or update it. The launcher itself has nothing of the game inside, so it can be shared.

### Updates

*Check for updates* at the top looks for a newer release on GitHub, only when you press it. If there is one, the launcher first shows what is new, from the text of the release and of those in between; *Install* then downloads it, checks it against the SHA-256 that GitHub gives, and puts it in the place of the launcher you opened, with the same file name. The new launcher opens by itself and makes the game again in every folder where you installed it. It needs no disc image, because the installed game has the disc inside. Saved games, options and what you changed in the editor are in `f1-data`, which it does not touch. If you use the HD graphics, it also takes those of the new release; it only skips the download when the file you have is exactly the same, by its SHA-256. If something fails, the launcher or the game of before stays.

A launcher that you downloaded by hand finds the game of an older one too: the first page then has the button *Update the game to* with its version. Launchers before 0.10.5 do not have these buttons. Under RecompLauncher, which updates by itself, the check is off.

Each run of the *Native x64* workflow on GitHub keeps a launcher for Linux and one for Windows under *Artifacts*. On Linux, make the file executable; it needs SDL 2 (`sdl2-compat` on Arch Linux, `libsdl2-2.0-0` on Ubuntu) and a system at least as new as the one that built it. File dialogs come from `kdialog` or `zenity`; without them the launcher shows its own.

The launcher, its editor and the game's F10 menu speak Italian and English: Italian on an Italian system, otherwise English. The button at the top right of the launcher changes that, also for the installed game. The game itself keeps the language of its disc.

### DLSS and FSR 4

The page *DLSS and FSR 4* gets the makers' libraries for enlarging pictures with AI, if you want them. The game uses them for the 3D view: switch them on under **F10 > 3D view > AI upscaling**, after a restart of the game if it was running.

- **DLSS 4.5**, for NVIDIA GeForce RTX cards: on Windows and Linux, about 59 MB, from [NVIDIA/DLSS](https://github.com/NVIDIA/DLSS).
- **FSR 4**, for AMD cards (FP8 on the RX 9000, INT8 on the RX 7000 and 6000), with FSR 3.1 for all other cards that have ray tracing: only on Windows, about 36 MB, from AMD's [FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK). AMD has no version for Linux.

The game only has DLSS when it was [built with it](#dlss), as the launchers of a release and of GitHub's checks are. Without it, or without its file, NVIDIA's cards use FSR on Windows.

The files come directly from the makers, in a fixed version whose checksum the launcher knows, and go to `upscaling` in the game's folder with their license, which you accept by downloading them. *Remove* deletes them again. They are not part of this repository, of the launcher or of the releases.

### RecompLauncher and other launchers

`recomplauncher.json` tells [RecompLauncher](https://github.com/elripalda/RecompLauncher) how to set up the game: the player chooses the CD image, and *Play* starts the game without our launcher's window. Everything stays in the folder that RecompLauncher gives. Our editor is still in our launcher, which RecompLauncher opens with *Skip Easy Setup*.

It uses these options of `f1-launcher`, which any script can use too:

```sh
f1-launcher --prepare --folder=FOLDER --game=DISC [--backgrounds=f1-hd.dat | --download-backgrounds] \
    [--films=f1-film.dat | --download-films] [--download-dlss] [--download-fsr]
f1-launcher --play --folder=FOLDER [options of the game]
```

`--prepare` installs without a window and prints its progress. Without `--game` it makes the game again from the installed one, which has the disc inside, for example after an update. When nothing changed it does nothing. `--download-backgrounds` gets the HD graphics like the button *Download*, `--download-films` the HD films, `--download-dlss` and `--download-fsr` the [libraries](#dlss-and-fsr-4) (the second only on Windows); in RecompLauncher they are ticks that start off. `--play` ends with code 20 when there is no game in the folder.

When a release is published on GitHub, the workflow *Release files* builds a zip for Windows and an AppImage for Linux with `packaging/package.sh`, but does not attach them. Download `release-windows` and `release-linux` under *Artifacts* on the page of the run in *Actions* (GitHub keeps them for 90 days), unpack these two archives, and upload the `-Windows-x64.zip` and the `-Linux-x64.AppImage` inside to the release without renaming them: *Check for updates* only finds them with these endings. Both have `recomplauncher.json` inside, which RecompLauncher needs, so do not replace them with files packed by hand.

## Menu

Press **F10** at any time. The game stands still while the menu is open.

- **Save game / Load game**: six places, in any screen of the game. These are separate from the game's own saves, which still work.
- **Screen**: window or full screen, size of the window, and the shape of the picture: widescreen (see below), the original 4:3, or stretched to fill the window. The game itself still draws 640x480.
- **Filter**, in the same place: how that picture is enlarged. *HD* removes the dots of the 256-colour palette and keeps edges sharp. *Soft* only blends pixels, *None* shows them as squares.
- **3D view**: its size, *Widescreen*, *Original* (as wide as in the original game) or *Full screen* (see below), and ray tracing, which is off at first:
  - *Ray tracing*: only for graphics cards with hardware for it, such as GeForce RTX, Radeon RX 6000 and Intel Arc or newer ones. On others it cannot be chosen.
  - *Light and shadows*: the sun, shadows of everything around the track, and darkness in corners and under cars. Clouds make it weaker, rain takes the sun away.
  - *Reflections*: on cars, windows, water, and on the track when it rains.
  - *Ray tracing quality*: how many rays there are. *Low* is the fastest.
  - *AI upscaling*: DLSS on GeForce RTX cards, FSR 4 on Radeon RX 6000 and newer ones, FSR 3.1 on others, once the [launcher](#dlss-and-fsr-4) has downloaded it. The graphics card draws the view with fewer pixels, and the library makes the large picture, with a neural network in DLSS and FSR 4. If the driver refuses it, the page says why. It works with and without ray tracing.
  - *DLSS mode* or *FSR mode*: how much smaller the view is drawn, across and down: *Quality* 1.5 times, *Balanced* 1.7, *Performance* 2, *Ultra performance* 3. *Native* draws all pixels and only smooths them, which is the best picture and the slowest.
- **Cheats**: cheats, for the team of the player whose turn it is.
  - *Money*: type the exact amount of money you want, up to 999,999,999. The difference is booked under *Banca* in the balance sheet, which only lists what came in and went out during the season.
  - *Instant development*, *Instant production*: new designs and ordered parts are ready at once. An open list of orders shows it only when it is opened again.
  - *Component experience*: every design always has all its experience points, also while you spend them in *ridisegna*. Such a design gets five stars.
  - *Driver morale*, *Staff morale*: motivation of the drivers, and motivation and happiness of the five departments, always at 100.
- **Lingua / Language**: Italian or English, for this menu only.
- **Quit the game**: with or without saving first.

The cheats stay on until you turn them off, also after a restart. Development, experience and production go back to normal when the game's lists are nearly full (300 designs, 850 parts), because the game does not check for their end.

The page **Screen** also says what draws the window: Vulkan with the name of the graphics card, or the processor.

Saves and settings are in `f1-data/menu` next to the program. A save also loads in later versions, with their fixes: on Linux since version 0.9.1, on Windows since 0.10.0. It does not load in the other edition, nor on the other system.

### 3D view of the track

With the widescreen shape and `f1-hd.dat`, the monitor with the track takes the whole width of the window, and its camera sees more at the sides. The orange button to its right, or **F11**, makes the track fill the window. A bar at the bottom then has:

- *TV*, *Overhead*, *Driver* (press it again to look back) and *Trackside*, whose arrows go from one camera to the next;
- the followed car with its driver and place, and arrows for the car in front and the one behind;
- *Normal view*, to go back.

Keys: **left** and **right** change the car, **F11**, **Esc** or the right mouse button go back. When the game shows something that needs an answer, the normal screen comes back by itself. All this needs Vulkan and the *HD* filter; otherwise the 3D view looks as in the original game.

## Editor

*Editor* on the launcher's first page changes the installed game, further than the game's own editor does. It has taken the place of that one: *Editor* in the game's start menu closes the game and opens it (`runtime/new_editor.cpp`). Only a game that finds no launcher, for example after you deleted it, still has the old one.

| Page | What |
|---|---|
| **Drivers** | Photo, name, contract, abilities and career of all 59 drivers |
| **Engineers** | The same for the 76 engineers |
| **Teams** | Logo, name, colour, engine, drivers, engineers, buildings and mechanics. Choosing somebody who works for another team makes the two change places |
| **Engines** | Photo and logo, name, top speed, power, reliability, price and technical data. The top speed changes the whole curve of the engine. Some engines share a maker and its logo; the page says which |
| **Sponsors** | Name and logo, which also goes on the car, the helmet and the clothes; a second, wide logo is optional and goes to the wide places, as with many sponsors of the game. White around a logo is left out, also when the picture has no transparency |
| **Circuits** | Country, description and the podium of the year before. The game finds its races by the names of the circuits, so those cannot change |
| **Seasons** | The first year of new games, and the statistics of the two seasons before it: races, pole positions, fastest laps, results and points. Points follow from the results and can be changed. **Points system**, below the seasons, sets what a race gives to the first ten drivers, also in the races of new games. The rank of a team in the last season is on its own page |
| **3D cars** | The livery of the cars on the track: one for each of the twelve teams, and sixteen for teams without their own, by their colour. Drag the car to turn it |
| **Backgrounds** | The [high-definition backgrounds](#high-definition-graphics), each with a picture of your own |

Pictures can be PNG, JPEG or BMP files of any size, also dropped on the window. The game shows photos and logos in high resolution and all their colours; for its own small copies, which it still reads, the editor fits them to the game's sizes and colours. Photos and logos chosen with an older launcher stay small until you choose them again. *Export* writes the present one to a file, to start from. *Restore original* takes one entry back to what is on the disc, *Restore all* all of them.

A livery is one square picture with all parts of the car, seen from above, from below and from the side. *Export* it, paint on it without moving the parts, and choose it with *Change livery*; with `f1-hd.dat` it has 2048 x 2048 pixels. Parts that are empty in the original stay empty. Without Vulkan the game shows a small copy in its own colours.

Data and logos are read when a new game starts, so saved games keep most of what they had, also their year. The first year can be from 1950 to 2100; dates of races stay as they are. Liveries are read when you leave for a race, also in saved games; one saved with F10 during a race weekend keeps those it had until the next. Seasons, backgrounds, and photos and logos in high resolution, need a game installed with this launcher or a newer one: use *Reinstall or update* once. Backgrounds change in all games. Keep the buttons of a background where they are, because the game only draws some of them itself. A changed copy of an exported background with the same size keeps its areas in the team's colour.

The changes are in `f1-data` next to the program: the game's own files `DATA97_I/*.DAT`, `USER_I.RSC`, `F1_I.RSC` and `3D.RSC` (the first ones with an `E` for the `I` in the English game), `STORICO/HISTORY.DAT` with the past seasons, which the runtime copies to `SAVE` for each new game, and to `SAVE/STAGIONI.*` with each of the game's own saves (`runtime/seasons.cpp`), `STORICO/PUNTI.DAT` with the points of a race, copied the same way, `sfondi` with the backgrounds, named after the checksum of the picture they replace (`include/recomp/backgrounds.hpp`), and `immagini` with the photos, logos and liveries in high resolution (`include/recomp/large_images.hpp`). `editor` has the code for them, `launcher/editor_page.cpp` the page. Files with the game's graphics must not be published.

## High-definition graphics

With a file `f1-hd.dat` next to the program, the backgrounds appear in high definition and fill a wide screen. The game still draws its own picture: where that shows a known background, the large one is used instead, and what the game draws on it stays visible, without the piece of the old background that it brings along around some people and things. Areas in the colour of the player's team keep changing with the team, also in the pits, where the game always shows a yellow car. Films such as the milling machine in the factory have large frames, and the notification icons move to the corner of the wide screen. Screens that are not in the file look as before.

The same file can hold letters, buttons and other small images four times as large as the game's. The program keeps a list of what the game draws and where (`runtime/draw.cpp`), and shows the large image for as long as the small one is still in the game's picture (`runtime/sprites.cpp`). Without `f1-hd.dat`, only the photos, logos and liveries of the editor are large.

Textures of the cars, the circuits and the sky are there too. The runtime notes what the game's 3D drivers draw (`runtime/scene.asm`, `runtime/scene.cpp`), and the graphics card draws the same view again in the size of the window, with smooth edges. That also works without the file, with the game's own textures. The processor cannot do it: without Vulkan the 3D view looks as before. The game leaves out everything beyond a short distance; the runtime makes it draw the whole circuit. For the wide view it also widens the game's camera (`scene::widen`, called from `corrections.sci` when the game chooses a camera). `runtime/track.cpp` has the full screen view: its bar presses the game's own buttons.

Rays need more than the picture: what the camera does not see also throws shadows and is mirrored. The game keeps the whole circuit with its cars in memory, as a tree of things with their models. `runtime/world.cpp` reads that for each picture, and `runtime/rays.cpp` gives it to the graphics card (Vulkan's acceleration structures and ray queries). The card draws the view as before; the shaders `trace.comp`, `light.comp`, `smooth_light.comp` and `compose.comp` then find the light and the reflections for each of its pixels.

DLSS and FSR (`runtime/enlarger.cpp`, `runtime/enlarger_dlss.cpp`) make the large picture out of several small ones, each drawn a part of a pixel off its place. They need to know how far away each pixel is and where it was in the picture before. Rays find that out too, in `trace.comp`, also while ray tracing is off in the menu; so only cards with ray tracing can do it, which all those with DLSS or FSR 4 have. When the view stands still it is drawn again some more times, until it is sharp. When a library fails, the view goes back to its full size.

The file holds graphics made from those of the game, so it is not in this repository; the releases have it as a separate download. `tools/hd/pack.py` makes it from a folder of pictures and describes that folder; `tools/hd/pack_sprites.py` then adds the small images and the textures in the same way. A file made for one language also works with the other, but leaves faint traces of the other texts in some panels.

## High-definition films

With a file `f1-film.dat` next to the program, the 27 films of the game appear restored, in 1280x720. The game still plays its own film, with its sound: each frame that it shows is recognized by a checksum, and the restored one is shown instead (`runtime/films.cpp`). So skipping a film and saving during one work as before, and a film that is not in the file looks as it always did. In the widescreen shape the films also use the room left and right of the 4:3 picture; in the original shape only their middle shows.

The films are compressed as H.264, which the processor decodes on a thread of its own. `tools/films/pack.py` makes the file from the disc and a folder of MP4 files, and says what these must be like. The films belong to the game, so the file is a separate download and not in this repository.

## Drawing

The window is drawn by the graphics card through Vulkan, on a thread of its own, so the game does not wait for it. The program finds the Vulkan library of the system when it starts and prints which card it uses. On Linux that needs the Vulkan driver of the card (on Arch Linux `vulkan-radeon`, `vulkan-intel` or `nvidia-utils`), and nothing more to build it.

Without Vulkan, or when it stops working, the processor makes the same picture, which is much slower with the HD filter in a large window. `--no-vulkan` chooses that on purpose.

`runtime/gpu.cpp` draws, with the shaders in `runtime/shaders`. They are compiled into `spirv.inc`, which is in the repository: run `runtime/shaders/compile.sh` after changing one. They do the same as `runtime/upscale.cpp` and `Scenery::blend`, which are for computers without Vulkan: keep both alike.

## How it works

The runtime, which stands in for DOS and the PC hardware, is compiled once and is the same for everybody. The launcher adds the game to it:

1. It takes `F1.EXE` and `3D.RSC` out of your disc image and checks that they are the supported versions.
2. [SR](https://github.com/M-HT/SR), in `third_party/sr`, disassembles `F1.EXE` and writes x64 assembly. It reads hints from `hints/f1`, or from `hints/f1-english` for the English disc.
3. `installer/near_jumps.cpp` gives every branch room for the longer x64 code.
4. [NASM](https://www.nasm.us/), in `third_party/nasm`, assembles the result.
5. `installer/link.cpp` gives the result its addresses. Converted code calls the runtime for every interrupt and port access; those places are filled in when the game starts.
6. The installed program is the runtime, the converted game and the ISO image, one after the other, about 500 MB.

SR and NASM are command line programs, but they are compiled into the launcher, which starts itself again to run them. The converted code is the same on Windows and Linux.

The program reads the game files from its own copy of the disc and never changes it. Whatever the game writes goes to `f1-data` next to the program, and those files then take priority over the disc.

The menu stops the game between two of its instructions, where all its registers are on its own stack. A saved game holds the game's memory and the state of the runtime at that moment, so it works in any screen. Everything it can point to must be at the same address when it is loaded: the converted game always is, and so are the few places in the runtime that the game knows (`runtime/entries.hpp`).

This also holds from one version to the next, as long as the game's own code does not move. Changes to it therefore go into `corrections.sci`: the changed instructions become a jump to a section of its own, and everything else stays in its place (`installer/corrections.hpp`). `hints-tests` fails when another file with hints changes, and a build with `F1_ISO` fails when the converted game differs from that of version 0.9.1 in its layout. New state of the runtime goes to the end of the save, and has to be optional (`runtime/snapshot.cpp`).

Converted code uses 32-bit addresses, some of them fixed: DOS memory at `80000h` and the VGA window at `A0000h`. The program is therefore linked at a low fixed address, with free space where the converted game goes (`include/recomp/game_image.hpp`). On Windows the program itself covers the DOS memory too (`runtime/entry.asm`), because Windows and other software may put something there before a program runs.

The game draws the track with a 3D library that loads its drivers from `3D.RSC` while the game runs. They are x86 code too, so they are converted in advance: `installer/link_drivers.cpp` joins the four of them into one executable, which then goes through steps 2 to 4. When the game loads a driver, the runtime points it to the converted code. The library also relies on failing divisions being skipped, which the runtime does with a signal or exception handler.

The game mixes its own sound with the Miles Sound System 3.50. The runtime takes the place of that library's Sound Blaster 16 driver and sends the mixed sound to the system.

### Hints

| File | Purpose |
|---|---|
| `fixup_interpret_as_code.sci`, `fixup_do_not_interpret_as_code.sci` | Addresses in the code segment that hold code and data. Generated by `tools/find_code_data.py`. |
| `instruction_replacements.sci` | Instructions SR cannot convert, code that must behave differently outside DOS, and fixes for mistakes of the game that DOS let pass. Since version 0.9.1 this file must not change, because that would move code. |
| `corrections.sci` | All later changes to the game's code, with the same syntax, sorted by address. `ORIGINAL` stands for the instructions as they were. They must take at least 5 bytes and may not contain jumps, calls or their targets. |
| `global_aliases.sci` | Names for addresses the runtime uses. They are how it finds the game's variables in either edition. |

Addresses are for `F1.EXE` loaded at `0x10000`. Its SHA-256 is `7fa367e78a3ed20ddbb4aecf52e1b88bfa7422e178b7274ea076e1039507be25` for `hints/f1` and `30e5ae68e4a0592f709a4a9b918d2d2315a05ad663494ceedb3c43aa66891ccb` for `hints/f1-english`. The two programs have nearly the same code at slightly different addresses, so a change to the hints of one belongs in the other too. `3D.RSC` is the same on both discs. Those in `hints/drivers` are for the executable that `installer/link_drivers.cpp` makes from `3D.RSC`. Some addresses marked as data may be code that is only reached in ways the script cannot follow; running into one crashes the program. A program that crashes writes the address, the registers and the top of the game's stack to its error output, which the launcher keeps in `f1.log`.

## Build

You need CMake 3.20, a C++20 compiler for x86-64, and [NASM](https://www.nasm.us/), which assembles a few files of the runtime. This makes the launcher. No image of the game is needed for that.

### Linux

These steps were tested on Ubuntu 24.04, and the parts without SDL also with the compiler, C library and NASM version of Arch Linux.

1. Install the tools.

   Arch Linux:

   ```sh
   sudo pacman -Syu --needed base-devel git cmake nasm sdl2-compat
   ```

   Ubuntu 24.04 or later:

   ```sh
   sudo apt update
   sudo apt install git build-essential cmake nasm libsdl2-dev
   ```

2. Get the source:

   ```sh
   git clone https://github.com/napcos/F1-Manager-Professional-Recomp.git
   cd F1-Manager-Professional-Recomp
   ```

3. Build and test:

   ```sh
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build --parallel
   ctest --test-dir build --output-on-failure
   ```

4. Install the game and play:

   ```sh
   ./build/f1-launcher
   ```

   You can move `build/f1-launcher` wherever you like; it needs no other file.

### Windows

Run this in a Visual Studio developer prompt:

```sh
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The result is `f1-launcher.exe` in `build/Release`. Copy it wherever you like; it needs no other file.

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
   cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release
   cmake --build build-windows --parallel
   ```

The result is `build-windows/f1-launcher.exe`. Copy that one file to the Windows PC; it needs no DLL and no other file.

### Links to the HD graphics and films

The launcher only has the button *Download* when it is compiled with links to the files, separately for each file. Without them everything else works, and *Choose file* stays. Give your own links, which must start with `https://`:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    -DF1_HD_ITALIAN_URL=https://example.com/f1-hd.dat -DF1_HD_ENGLISH_URL=https://example.com/f1-hd-english.dat \
    -DF1_FILMS_URL=https://example.com/f1-film.dat
```

or put `-C packaging/hd-links.cmake` right after `cmake` for the links of our own releases. For a new release with new graphics, upload the files first, then change the links in that file and the version in `CMakeLists.txt`. The films are in a release of their own with the tag `hd-movies`, which does not change.

*Check for updates* works in launchers compiled with `F1_RELEASES_URL`, the address of the list of releases in GitHub's API, which that file has as well. It takes the highest version among releases that have a tag made of numbers, such as `0.10.6`, are no prerelease, and have a file whose name ends with `-Linux-x64.AppImage` or `-Windows-x64.zip`. The HD graphics come from the newest release up to the launcher's own version that has `f1-hd.dat` or `f1-hd-english.dat`; the links are for when GitHub's list cannot be read. So upload changed files to the release before you publish it. What it shows of a release's text is the section under a heading such as *Novità* or *What's new*; an English part comes after a heading *English*. On Linux the download uses the system's libcurl, on Windows WinHTTP.

### DLSS

The game has DLSS only when it is built with `-DF1_DLSS=ON`:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DF1_DLSS=ON
```

This downloads the interface of the [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS), about 200 KB on Linux and 4 MB on Windows, and by using the option you accept [NVIDIA's license](https://github.com/NVIDIA/DLSS/blob/v310.9.16/LICENSE.txt) for it. It works on Linux and with Visual Studio on Windows. MinGW cannot link NVIDIA's library, so a Windows program built from Linux has no DLSS. FSR needs no option.

### Without the launcher

For development, `-DF1_ISO=/path/to/F1_PRO.iso` (or a CUE file) also makes the finished game, `f1`, in the build directory each time.

### Without the SDL package

On Linux, `-DF1_STATIC_SDL=ON` downloads SDL 2 and builds it into the launcher and the game, which then need no SDL package on the player's computer. The files of a release are made like this. `.github/workflows/release-files.yml` lists the packages it needs.

### Options and tools

These are options of the game, `f1`.

`--full-screen` or `--window`, `--shape=wide`, `original` or `stretched`, and `--filter=hd`, `soft` or `none` take the place of the settings in the F10 menu. `--prepare-shaders` only compiles the shaders and ends. `--no-vulkan` draws without the graphics card, and `--slow-vulkan` accepts a Vulkan driver that is itself a program, such as Mesa's llvmpipe, for tests. `--trace` prints every DOS call. `--screenshot file.bmp` keeps saving the picture. `--record file.wav` saves the sound instead of playing it. With `--screenshot`, the game also runs where there is no desktop.

The tests convert and run a tiny DOS program and read a tiny CD, both made for the purpose, so they need no game file.

`le-tool` inspects DOS LE executables: `le-tool inspect F1.EXE`.

## License

Copyright (C) 2026 Napcos

The code of this project is free software under the [GNU General Public License, version 3](LICENSE). It comes without any warranty. If you distribute a changed version, you must publish its source under the same license. An [additional permission](LICENSE-EXCEPTION.md) allows to combine it with the NVIDIA DLSS SDK.

The license does not cover:

- **The game.** *F1 Manager Professional*, its program, graphics, sound and trademarks belong to their owners. Nothing here gives you rights to them, so do not share the installed game, or your ISO. The graphics in `f1-hd.dat` and the films in `f1-film.dat` are made from those of the game and are not covered either.
- **DLSS and FSR 4**, which the launcher can download. They belong to NVIDIA and AMD and have their own licenses. NVIDIA, GeForce RTX and DLSS are trademarks of NVIDIA Corporation in the U.S. and other countries; AMD, Radeon and FidelityFX are trademarks of Advanced Micro Devices, Inc.
- **Third-party code**, which keeps its own licenses, listed below.

## Third-party code

See `third_party/sr/README.md` for the origin and licenses of SR and udis86, `third_party/nasm/README.md` for NASM, `third_party/vulkan/README.md` for the Vulkan headers, `third_party/fidelityfx/README.md` for those of AMD's FidelityFX SDK (MIT), `third_party/openh264/README.md` for OpenH264, which decodes the films (BSD 2-Clause), and `third_party/dlss/README.md` for NVIDIA DLSS and the software in it. The menu uses stb_truetype, the high-definition graphics use stb_image and the editor uses stb_image_write, all from [stb](https://github.com/nothings/stb) (public domain or MIT). SDL 2 (zlib license) is part of the Linux files of a release, and the AppImage starts with the [AppImage runtime](https://github.com/AppImage/type2-runtime) (MIT). The menu's font is [Barlow Condensed](https://github.com/jpt/barlow) (SIL Open Font License, in `third_party/barlow/OFL.txt`).

The letters and buttons in our `f1-hd.dat` are drawn with the fonts [Jost](https://github.com/indestructible-type/Jost), [Michroma](https://github.com/googlefonts/Michroma-font) and [Liberation Sans](https://github.com/liberationfonts/liberation-fonts) (all SIL Open Font License), and other images are enlarged with [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) (BSD 3-Clause). None of these is part of this repository or of the programs.
