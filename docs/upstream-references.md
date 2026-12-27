# Upstream architecture references

Scope: generic executable-analysis and compatibility tooling. These are research references, not integrated dependencies. Do not copy game-specific metadata, game code, assets, generated translations, or proprietary libraries.

| Project | Relevant generic technology | Assessment |
|---|---|---|
| [M-HT/SR](https://github.com/M-HT/SR) | DOS executable analysis, static translation pipeline, intermediate representation, platform separation | Primary architecture reference. Upstream README describes MIT for its own source, subject to exceptions for dependencies; review each candidate file and its notices before reuse. |
| [Awis13/x86recomp](https://github.com/Awis13/x86recomp) | Zydis-based instruction decoding, basic-block abstraction, CPU state and x87 testing | Secondary architecture reference. Its documented input is Windows PE, not DOS LE; do not assume compatibility. Verify its license before any reuse. |
| [Zydis](https://github.com/zyantific/zydis) | C x86/x86-64 instruction decoder | Candidate generic MIT-licensed dependency; evaluate API version, platform build and synthetic tests before adopting. |
| [SDL](https://github.com/libsdl-org/SDL) | Cross-platform host audio, graphics, and input | Candidate later for generic runtime services; not a CPU translator or DOS implementation. |

## Development implications

- Keep the existing C++17 LE tools independent of translation and runtime services.
- Separate binary format validation, CPU instruction decoding, and host compatibility interfaces.
- Evaluate an established decoder instead of implementing every x86 instruction encoding manually.
- Validate on original synthetic or openly licensed executable fixtures, with unsupported formats/instructions reported explicitly.
- Record upstream versions, license terms and required notices before adding third-party code. Keep external components optional until cross-platform builds have passed.

No external source code has been imported, and no new dependency or game-specific translation has been added by this research step.
