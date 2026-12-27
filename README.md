# F1 Manager Professional Recomp

Independent static recompilation research project targeting native Linux and Windows x86-64. The original game logic is to be preserved rather than rewritten. Users must supply their own original game files. No original binaries or assets are distributed here.

## Progress

Implementation: **0%**. Percentages are indicative and will be updated with verified milestones.

| Milestone | Progress |
|---|---:|
| Binary analysis and reproducible inventory | 0% |
| LE loader and fixups | 0% |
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
