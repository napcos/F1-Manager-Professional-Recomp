# F1 Manager Professional Recomp

Independent static recompilation research project targeting native Linux and Windows x86-64. The original game logic is to be preserved rather than rewritten. Users must supply their own original game files. No original binaries or assets are distributed here.

## Progress

**Status:** preliminary generic LE tooling; 26 synthetic tests passed on Linux with GCC (C++17); CMake and Windows builds are not yet verified. Percentages are estimates of research milestones, not game compatibility.

| Milestone | Progress |
|---|---:|
| Binary analysis and reproducible inventory | 30% |
| LE loader and fixups | 30% |
| x86 static translation | 0% |
| DOS runtime compatibility | 0% |
| Graphics, audio and input | 0% |
| Linux build and validation | 0% |
| Windows build and validation | 0% |
| Original-game parity | 0% |

## Roadmap

1. Inspect user-supplied ISO and verify executable headers, hashes and dependencies.
2. Implement and test LE object/page loading and relocation handling if confirmed by inspection.
3. Recover control flow and translate x86 instructions while preserving flags, memory and floating-point semantics.
4. Implement required DOS and hardware interfaces, using SDL3 where appropriate.
5. Build with CMake on Linux and Windows; compare behavior against the original game.

Static recompilation feasibility is not yet established. No working game build exists.

## Native C++ tooling

The Python prototypes have been replaced by C++17 source. No Python or third-party library is required for the tools.

- `include/recomp/le.hpp`: public LE analysis API.
- `src/le.cpp`: MZ/LE header inspector, unrelocated page loader and fixup page-table validator.
- `src/sha256.cpp`: portable SHA-256.
- `src/fixups.cpp`: bounded, read-only internal-record decoder.
- `src/main.cpp`: unified CLI.
- `tests/test_le.cpp`: twenty-six synthetic tests.
- `CMakeLists.txt`: cross-platform build configuration.

### Build on Linux (Arch/CachyOS)

```sh
sudo pacman -S --needed base-devel cmake
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

If CMake is unavailable, the tested direct compiler command is:

```sh
mkdir -p build
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -Iinclude src/le.cpp src/sha256.cpp src/fixups.cpp src/main.cpp -o build/le-tool
```

### Build on Windows (Visual Studio C++ toolchain)

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

### Usage

```sh
./build/le-tool inspect program.exe
./build/le-tool fixups program.exe
./build/le-tool records program.exe
./build/le-tool load program.exe output
```

The Windows executable may be located at `build/Release/le-tool.exe` with a multi-configuration generator.

Fixup inspection reports boundaries and record byte counts. The records command decodes plain internal object references with 8/16-bit object ordinals, 16/32-bit encoded target offsets, selector-only forms, signed source offsets and source lists. Imported targets, chains, additive forms and entry-table references are not implemented and fail explicitly. The decoder does not modify any executable or apply fixups. Record field layout reference: [IBM OS/2 LX format description, section 3.13](https://www.os2site.com/sw/dev/info/lxomf.pdf); only the shared internal-record subset is implemented and LE-specific validation remains incomplete. The loader only supports ordinary and zero-filled pages and does not apply relocations. All tests use synthetic data; no native game executable or actual game compatibility has been verified. This is format-generic tooling, not a reconstruction of game logic or assets. Keep original input and generated object images out of Git.
