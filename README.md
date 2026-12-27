# F1 Manager Professional Recomp

Independent static recompilation research project targeting native Linux and Windows x86-64. The original game logic is to be preserved rather than rewritten. Users must supply their own original game files. No original binaries or assets are distributed here.

## Progress

**Status:** preliminary generic LE tooling; 8 synthetic unit tests passed on Python 3.12. Percentages are estimates of research milestones, not game compatibility.

| Milestone | Progress |
|---|---:|
| Binary analysis and reproducible inventory | 30% |
| LE loader and fixups | 20% |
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

## Planned layout

`analysis/`, `recompiler/`, `runtime/`, `platform/`, `tools/`, `tests/`, `docs/`. Generated files and original game data stay local.

## Current tools

- `python3 tools/inspect_le.py program.exe`: inspect MZ/LE headers and object metadata.
- `python3 tools/inspect_fixups.py program.exe`: validate fixup page offsets and summarize record bytes. Individual relocation records are not decoded or applied yet.
- `python3 tools/load_le.py program.exe output`: extract unrelocated object images locally; keep the output outside Git.
- `python3 -m unittest discover -s tests -v`: run synthetic tests for header, ordinary pages, zero-fill and malformed fixup tables.

The tests use only generated fixtures, not the original game. No native game executable or actual game compatibility has been verified. This tooling is format-generic and does not recreate game logic or assets.
