# F1 Manager Professional Recomp

Independent static recompilation research project targeting native Linux and Windows x86-64. The original game logic is to be preserved rather than rewritten. Users must supply their own original game files. No original binaries or assets are distributed here.

## Progress

**Status** — The initial eleven startup fragments from a privately supplied LE executable ran as compiled C++17 on Linux x64 with simulated DOS, DOS/4G and DPMI responses. An explicitly bound DS save slot allowed the ninth fragment to reach offset 482 with read-only code. A separate restore probe recovered DS. A separate native probe now runs all nine entries, verifies the caller state and reaches the application at 0x1251c through startup options, configuration and version reads, the banner and simulated device detection. CI uses synthetic inputs only. No playable game build exists.

| Milestone | Progress |
|---|---:|
| Binary analysis and reproducible inventory | 30% |
| LE loader and fixups | 50% |
| x86 static translation | Eleven startup fragments and a separate nine-initializer probe |
| DOS runtime compatibility | DOS version, simulated time, DOS/4G detection and DPMI base lookup |
| Graphics, audio and input | 0% |
| Linux build and validation | Native tools and startup probe |
| Windows build and validation | Native tools and synthetic tests |
| Original-game parity | 0% |

## Roadmap

1. Inspect user-supplied ISO and verify executable headers, hashes and dependencies.
2. Implement and test LE object/page loading and relocation handling if confirmed by inspection.
3. Recover control flow and translate x86 instructions while preserving flags, memory and floating-point semantics.
4. Implement required DOS and hardware interfaces, using SDL3 where appropriate.
5. Build with CMake on Linux and Windows; compare behavior against the original game.

Static recompilation feasibility is not yet established. No working game build exists.

## Native C++ tooling

The Python prototypes have been replaced by C++17 source. No Python or third-party library is required for the default build. Zydis 4 is an optional dependency.

- `include/recomp/le.hpp`: public LE analysis API.
- `src/le.cpp`: MZ/LE header inspector, unrelocated page loader and fixup page-table validator.
- `src/sha256.cpp`: portable SHA-256.
- `src/fixups.cpp`: bounded, read-only internal-record decoder.
- `src/main.cpp`: unified CLI.
- `tests/test_le.cpp`: forty-three synthetic tests.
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
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

### Usage

```sh
./build/le-tool inspect program.exe
./build/le-tool fixups program.exe
./build/le-tool records program.exe
./build/le-tool load program.exe output
./build/le-tool relocate program.exe relocated-output
```

The Windows executable may be located at `build/Release/le-tool.exe` with a multi-configuration generator.

Fixup inspection reports boundaries and record byte counts. The records command decodes plain internal object references with 8/16-bit object ordinals, 16/32-bit encoded target offsets, selector-only forms, signed source offsets and source lists. Imported targets, chains, additive forms and entry-table references are not implemented and fail explicitly. The records command is read-only. Record field layout reference: [IBM OS/2 LX format description, section 3.13](https://www.os2site.com/sw/dev/info/lxomf.pdf); only the shared internal-record subset is implemented and LE-specific validation remains incomplete. The load command keeps the original unrelocated behavior. The separate relocate command applies the supported flat subset. Portable LE unit tests use synthetic data; no native game executable or actual game compatibility has been verified. This is format-generic tooling, not a reconstruction of game logic or assets. Keep original input and generated object images out of Git.

## Optional x86 instruction scanner

The new `recomp_x86` module provides a bounded, backend-independent linear scanner for explicit byte buffers. It validates instruction length, 32-bit address ranges and instruction limits. The optional control-flow analysis below groups reachable instructions into basic blocks. The scanner and graph builder feed the separate demo emitter below.

`RECOMP_WITH_ZYDIS=ON` selects an adapter to the installed Zydis 4 CMake package. No source download or vendoring is performed automatically. The adapter uses the documented 32-bit protected mode and mnemonic decoder API ([Zydis 4.1.1 documentation](https://doc.zydis.re/v4.1.1/html/Decoder_8h_source)).

With CMake and Zydis 4 development files installed:

```sh
cmake -S . -B build-zydis -DRECOMP_WITH_ZYDIS=ON
cmake --build build-zydis
ctest --test-dir build-zydis --output-on-failure
./build-zydis/x86-tool "90 b8 01 00 00 00 c3"
```

The 12 generic scanner tests use a fake backend to exercise the interface; they do not validate actual x86 decoding. Ubuntu 24.04 CI now installs libzydis-dev and verifies the actual decoder with NOP, MOV, RET and truncated input. This check is separate from the default Windows and Linux builds.

## Native x86-64 architecture requirement

All supported build targets must use a native x86-64 ABI with 64-bit pointers. The CMake configuration checks the compiler target and pointer width; the shared public headers also reject i386, x32 and non-x86-64 architectures. 32-bit addresses used in LE metadata are guest values stored in fixed-width integers, not host pointers. No 32-bit compatibility library is intended to be required. Dependencies such as Zydis must be built for x64 too.

Local GCC verification: LE tool and all three test executables are ELF64 x86-64; the LE tool links against the native 64-bit system libraries reported by ldd. An attempted -m32 syntax-only compilation of the host guard correctly failed. Both Windows x64 and Linux x64 build and test jobs for commit 9da27ce succeeded in GitHub Actions run 52167805158. The optional Zydis backend has since passed the dedicated Ubuntu CI job. The GitHub Actions matrix configures Linux and Windows x64 builds with the default dependency-free tools and tests; results must be checked before claiming Windows validation.

## Checked logical memory model

The new `recomp_memory` C++17 library uses a sparse map of 32-bit logical addresses with native x64 storage. It supports explicit zero-initialized or data-initialized regions, read-only/read-write permissions, little-endian 8/16/32-bit accesses, adjacent-region accesses, unmapping, and a configurable memory budget. Out-of-range, overlapping, unmapped, and prohibited accesses fail explicitly; writes are preflighted so an invalid cross-region write does not partially modify memory. No guest address is reinterpreted as a native pointer and no executable host memory is allocated.

The 13 new synthetic tests passed locally via GCC on x86-64, also with address and undefined-behavior sanitizers (leak detection disabled due to the execution environment). The previous 39 checks also passed. Linux and Windows CI for the memory revision succeeded in GitHub Actions run 52168099612. It is an independent generic component and has not been connected to any proprietary game code or execution engine.

## Generic x86 CPU state

The `recomp_cpu` C++17 library models the eight legacy 32-bit general-purpose registers, EIP, EFLAGS storage and partial-register access. It provides width-masked 8/16/32-bit addition and subtraction with explicit carry/borrow inputs, INC/DEC preserving carry, AND/OR/XOR, and 32-bit stack helpers backed by checked logical memory. The implemented arithmetic flags are CF, PF, AF, ZF, SF and OF; unrelated flags are preserved. Logical operations preserve AF as a deterministic policy because the architectural value is undefined. Stack helpers use flat, 32-bit modular address arithmetic and update ESP only after successful memory access.

The 19 new local tests passed with GCC and with address/undefined-behavior sanitizers (leak detection disabled due to the execution environment). One test exhaustively checks all 8-bit operand pairs with both carry/borrow inputs for addition and subtraction (262,144 operations). The earlier 52 checks passed previously. Linux and Windows x64 CI for the initial CPU revision succeeded in GitHub Actions run 52168538606. This component is architectural state and arithmetic only, not an instruction dispatcher, a complete emulator, or a game recompiler. Segmentation, interrupts, instruction decoding integration, and native game output are not implemented; x87 data-state is now modeled separately below.

## Shifts, rotates and branch predicates

The CPU helpers now include SHL, SHR, SAR, ROL, ROR, RCL, RCR, CMP and TEST, for 8/16/32-bit operand widths. All sixteen Jcc predicates are evaluated from the modeled flags without changing EIP or executing instructions. Counts are masked to five bits; rotations additionally use the appropriate operand or carry-ring width. Undefined flag values use a deterministic preserve policy and are not represented as hardware guarantees. See [Intel instruction-set reference, volume 2](https://cdrdv2-public.intel.com/789581/325383-sdm-vol-2abcd.pdf) for shift/rotate rules.

Sixteen additional portable tests passed with GCC and with ASan/UBSan (leak detection disabled due to the execution environment). A Linux-only native x86-64 oracle independently compared 114,688 byte shift/rotate operations with the host hardware, checking results and defined flags only; all comparisons matched, including in an optimized build. The native oracle excludes undefined OF for nonzero masked counts that produce a zero-bit through-carry rotation. It is not a Windows/MSVC test. The shift/rotate revision passed Linux and Windows x64 CI in GitHub Actions run 52169018095. This remains a generic arithmetic model, not an instruction dispatcher or a native game build.

## Integer multiply/divide and x87 data-state

Generic 8/16/32-bit MUL/IMUL and DIV/IDIV helpers use fixed-width integers for double-width products and dividends. The accumulator forms model AX, DX:AX and EDX:EAX, including partial-register preservation. MUL/IMUL update CF/OF, preserving undefined arithmetic flags by software policy; DIV/IDIV preserve undefined flags and reject zero divisors and quotient overflow before modifying registers. Signed division uses unsigned magnitudes to avoid native signed overflow even at INT64_MIN / -1. The emitter also uses the low half of the signed product for two- and three-operand IMUL.

The separate `recomp_x87` library stores the extended-precision payload as an explicit 64-bit significand plus 16-bit sign/exponent, with 10-byte little-endian serialization, physical register tags, TOP, control word storage, and checked push/pop. It does not depend on host `long double`. The control word reset value and tag layout follow [Intel's x87 architecture description](https://cdrdv2-public.intel.com/671200/325462-sdm-vol-1-2abcd-3abcd.pdf). The checked stack is not an implementation of architectural FLD/FST, exception masks, or x87 floating-point arithmetic. The separate arithmetic helpers are described below.

The 13 additional CPU tests and 11 x87 data-state tests passed locally via GCC and UBSan. The CPU test includes every pair of 8-bit inputs for signed and unsigned multiplication (131,072 operations). This revision passed CI in run 52169446273. No native game executable has been generated.

## Finite x87 arithmetic

The C++17 helpers in `src/x87_math.cpp` operate on explicit Extended80 values. They support addition, subtraction, multiplication and division for normalized finite inputs and signed zeros. The implementation uses bounded integer intermediates and selects 24, 53 or 64 significand bits and four rounding directions from the control word. It also converts signed 64-bit integers in both directions. The checked stack helper updates ST(0) only after a successful operation.

Unsupported operands, division by zero, reserved precision and results outside the normalized range raise C++ errors. NaNs, infinities, subnormals, architectural exception handling and x87 status flag updates remain open. No instruction dispatch or game execution is included.

Fifteen portable tests passed with GCC and UBSan. The Linux x64 hardware comparison checked the 10-byte result of 12,288 operations across all supported precision and rounding settings, with a fixed seed and moderate exponents. All matched. This checks result bytes only. The optional native comparison uses GNU-style inline assembly and runs on Linux x86-64.

## Flat LE relocation support

The relocate command builds new object images at their preferred bases. It applies ordinary internal absolute 32-bit and self-relative 32-bit fixups, including source lists and matching duplicate records for page crossings. The input file stays unchanged. Source and target boundaries, object ownership and conflicting writes are checked before output. The library accepts ordinary selector fixups when the caller provides a selector vector indexed by object ordinal minus one. The CLI has no selector table and rejects these records. Alias selectors, segmented pointers, chains, imports and additive forms remain unsupported. Targets outside the declared object are rejected. Only use fresh output directories and keep generated images private.

The 43 synthetic LE checks include 17 relocation tests. The command produces analysis data only. It does not execute or translate code.

A local read-only inspection of the supplied LE sample counted 71,200 records across 352 nonempty pages (71,196 absolute offset records and four selectors). All three object images were assembled in temporary memory using synthetic selectors for a structural check. Actual DOS selector allocation and equivalence remain unverified. No original binary or relocated image is distributed.

## Control-flow analysis

With Zydis enabled, run `./build-zydis/x86-tool --cfg "75 01 90 c3"`. The conditional branch at byte 0 leads to byte 3 or falls through to byte 2. Both paths reach the return at byte 3.

The graph starts at the first byte of a supplied 32-bit code buffer. It follows direct near jumps and calls, assumes calls may return, splits blocks at reachable targets and skips unreachable bytes. Returns and selected traps end a path. External targets are reported, indirect and far transfers remain unresolved, and overlapping instruction streams are rejected. The default budget is 100,000 instructions. The analysis does not infer a complete program or resolve jump tables.

Fourteen backend-independent checks cover graph structure and invalid inputs. The optional Zydis test also exercises conditional branches, backward jumps, direct calls and unresolved indirect jumps.

## First ahead-of-time translation demo

Build the default CMake project with testing enabled. CMake runs `x86-emit` on a fixed 15-byte, register-only 32-bit test function, compiles the resulting `generated_translated-tests.cpp` with the native compiler and links it with the CPU helpers. Run the demonstration from the project root using

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release -R 'translated-|reject-' --output-on-failure
```

On Linux the following command prints the generated source without writing files.

```sh
./build/x86-emit "b8 00 00 00 00 85 c9 74 05 01 c8 49 75 fb c3"
```

The example sums 1 through ECX into EAX modulo 2^32. The test compares inputs 0 through 256 and 100000 with expected results, verifies register preservation and checks a block execution budget. Thirty-eight negative cases cover truncated operands, targets outside the buffer, missing returns, indirect calls and overlapping instructions.

The emitter accepts a restricted set of encodings for 32-bit register MOV, immediate MOV, LEA, ADD, ADC, SUB, SBB, AND, OR, XOR, CMP, TEST, INC, DEC, short JMP/Jcc, NOP and near RET. It generates direct C++ operations and labels from reachable blocks. An outer RET ends the synthetic function and returns EAX. The optional Zydis build cross-checks instruction boundaries and control flow. Cross-compilation skips running the build-time generator. Only synthetic examples are used.

## Checked memory and near calls in synthetic functions

The emitter also handles register PUSH/POP, 32-bit MOV loads and stores (8B/89, ModR/M with optional SIB and displacement), direct E8 calls within the input buffer and C3 returns. Addresses are unsigned 32-bit offsets in caller-supplied GuestMemory. The original two-argument wrapper uses empty memory. Callers must map the required data and stack and initialize ESP when using the three-argument version.

The generated code stores each continuation on the logical stack and checks it against a separate list of expected returns before popping. A return with no pending call ends the test function. The block budget bounds loops and recursion. No native pointer is derived from a logical address.

- `translated-calls` uses two nested calls to compute 2*x+1 modulo 2^32, verifies both return sites and ESP, and checks missing and read-only mappings.
- `translated-return` overwrites the synthetic return slot and verifies rejection before ESP moves.
- `translated-alu` checks indexed arithmetic, wraparound and denied writes spanning adjacent mappings.
- `translated-carry` checks ADC and SBB with both carry inputs, bitwise operations, TEST on read-only data and LEA with an unmapped result.
- `translated-widths` checks AH, CX, unaligned memory, signed shifts and counts from 0 to 63.
- `translated-products` checks byte division faults and signed word arithmetic with a negative remainder.
- `translated-wide` checks EDX:EAX against an independent 64-bit calculation.
- `translated-rotate` chains carry across byte and word rotates, then checks dword rotation for 64 CL values.
- `translated-imul` checks signed immediate extension, read-only sources, partial destinations and overflow.
- `translated-dos` checks direct accumulator transfers, virtual IF and DOS version responses.
- `translated-fragment` checks both exits of a short conditional jump.
- `translated-segments` checks selector transfers, DOS/4G queries and successful and failed DPMI base requests.
- `translated-es` checks bounded ES loads and stores, including invalid selectors and address overflow.
- `translated-scan` checks ES selector stores, forward and reverse byte scans, zero count and budget exhaustion.
- `translated-slot` checks opt-in DS save and restore with read-only code and a bounded CS window.
- `translated-strings` checks MOVSB and STOSB, REP, reverse traversal, partial faults and overlapping copies.
- `translated-environment` checks DS selection, LODSB, POP DS, a bounded scan and a segment fault.
- `translated-clear` checks reverse dword stores, partial faults and the call boundary.
- `translated-indirect` checks register call exits, segment stack slots and immediate stores.
- The Zydis CI job builds all twenty generated fixtures and checks decoder agreement.

The emitter accepts byte, word and dword MOV, arithmetic and comparisons in both ModR/M directions, group 1 immediates (80, 81 and sign-extended 83), immediate register MOV (B0–BF), and TEST (84, 85 and F6/F7 /0). A single 66 prefix selects word operands for supported wide forms. Addresses remain 32-bit and byte register codes 4–7 select AH through BH.

The emitter supports implicit accumulator forms of MUL, IMUL, DIV and IDIV (F6/F7 /4–7). IMUL also supports 16- and 32-bit register destinations with a register or memory source (0F AF), plus immediate forms (69 and sign-extended 6B). A zero divisor or quotient overflow raises DivideError before updating the accumulator pair. ROL, ROR, RCL, RCR, SHL, SHR and SAR accept counts of one, CL or an immediate byte (D0–D3, C0/C1). All three operand widths use the same x64 runtime.

LEA computes the effective address without reading memory. A failed read-modify-write leaves the destination and flags unchanged for that instruction. Earlier instructions remain committed.

Automatic indirect call dispatch, alternate return destinations, most segment overrides and full program translation remain unsupported. The examples exercise synthetic functions only.

## Fragment boundaries and DOS version probe

`x86-emit --fragment "fa 66 3d 00 00 75 07"` emits a synthetic fragment. A direct short jump or conditional exit outside the supplied bytes raises GuestBranch with a relative target offset modulo 2^32. Without this option, external branches are rejected. Incomplete straight-line blocks are rejected. Only fragment mode accepts a direct external E8 call ending exactly at the input boundary.

INT imm8 ends the fragment with GuestInterrupt carrying the vector and the next offset. CLI and STI update only the virtual interrupt flag. There is no host interrupt delivery, timing model or automatic resumption. Callers must dispatch exits explicitly and cannot resume a pending translated call stack across fragments. Direct accumulator memory transfers A0–A3 and immediate comparisons 3C/3D support byte, word and dword operands with flat 32-bit addresses.

`recomp::dos::reply_version` handles INT 21h with AH=30h and AL=0 or 1. The caller supplies major, minor, OEM and flags. The serial number is zero. Unknown requests return false without modifying the CPU.

## Selector and extender probes

The emitter supports 8C selector reads and 8E loads into DS, ES, FS and GS. Memory transfers use two bytes. A 32-bit register destination is zero-extended. Selectors are guest values only. Descriptor validation, privilege checks, automatic segment bases and interrupt delivery remain outside this model.

- [DOS/4G installation check](https://fd.lod.bz/rbil/interrup/dos_extenders/21ff00dx0078.html) uses INT 21h, AX=FF00h and DX=0078h. Pass std::nullopt to reply_dos4g for absent or a GS selector for present, including zero.
- [DPMI segment base](https://www.delorie.com/djgpp/doc/dpmi/api/310006.html) uses INT 31h, AX=0006h and BX as an exact selector key. The caller supplies the base table. Success clears CF and returns CX:DX. A missing or null selector sets CF and AX=8022h.

The private probe used synthetic selectors 8, 16 and 24, DS=24, ESP from the LE stack object and the DOS profile {6,22,255,0}. With DOS/4G present and GS set to either 0 or 32, the tested fragment offsets relative to the LE entry were 0, 159, 250, 308, 318, 322 and 346. A simulated DS base of zero led to the eighth fragment at offset 357. A synthetic ES window (selector 40, base 0x4000, inclusive limit 255) supplied a test word at offset 44 and execution reached offset 397. Explicit ES overrides support memory MOV 88–8C and 8E with either 66 and 26 prefix order. With DOS/4G absent the fifth fragment branched to offset 374. These observations depend on the simulated environment. Original bytes, relocated images and generated game code stay local.

The emitter supports CLD, STD, REPE SCASB, and an inert DS prefix on immediate register MOV. Each scan comparison consumes one extra budget unit. Two explicit ES windows allow selector changes. In a private probe with an empty command tail, the ninth fragment attempted a selector write to read-only object 1 at offset 0x119cd9. Default permissions rejected it. Allowing just that word in a separate guest copy reached 0x119be6. The loader remains unchanged pending verification of the original DOS mapping.

## Optional DS save slot

A separate routine at object offset 0x119cd0 reads the same word through CS to restore DS. A second private experiment kept the entire code object read-only. After verifying the pair, the harness bound the relocated word with `CpuState::bind_ds_slot`. An ES store of DS to that exact address saves the selector in CPU state. A matching CS load (66 2E 8E 1D plus disp32) uses it after checking the CS window and mapping. Running the restore routine separately after clearing DS recovered selector 24 while the original word remained zero.

This is an opt-in model for a dedicated slot. Ordinary reads still see the original bytes. Reset `saved_ds` before changing images or mappings. The probe does not establish that all possible accesses use this pair. Neither the loader nor ordinary guest write permissions are changed.

## Command tail probe

MOVSB reads DS:ESI and writes ES:EDI. STOSB writes AL to ES:EDI. Both use the configured selector windows. REP consumes one budget unit per completed transfer. On a fault, registers reflect the completed prefix only.

An isolated Linux x64 probe appended a synthetic RET immediately after the second STOSB to inspect the result before continuing startup. An empty command tail yielded two zero bytes. A space followed by AB yielded AB followed by two zero bytes. This check covers the copy step only.

## Environment scan

The next private Linux x64 test ran the argument copy and environment scan together without the test RET. Both command tails and both simulated DOS/4G GS values reached object offset 0x119c4f. The synthetic environment contained X=Y and NO87=1. The probe checked EBP=1, restoration of ESP and DS, and the copied name A.EXE after one NUL separator.

An optional DS window enables selector-based data addressing, including LODSB. Ordinary DS operands otherwise retain flat addressing. ESP and EBP based stack addresses stay flat. POP DS uses a four-byte stack slot. The emitter also accepts OR EAX,imm32 and ES-prefixed MOV into a supported segment register. These are limited startup semantics and do not implement protected-mode descriptor checks.

## Startup clearing and call boundary

STOSD and REP STOSD check the entire four-byte destination before each write. Each completed REP iteration consumes one budget unit. The emitter also accepts AND AL,imm8. An external call ending a fragment raises GuestCall before pushing a return address. Both offsets are relative to the fragment start. No callee runs automatically.

The private Linux probe ran the eleventh fragment at relative offset 587 for both command tails, two simulated GS values and environments with NO87=1 or XO87=1. All eight cases cleared exactly 4096 prefilled bytes with the adjacent sentinels intact. EBP reflected the NO87 setting. The next direct call targets object offset 0x12d5d2 with continuation 0x119c8c. The probe stopped before executing the call.

## Initializer selection

Fragment mode reports FF /2 register and 32-bit memory calls as GuestIndirectCall before modifying the stack. The target is a guest address, while next_offset is relative to the fragment. The emitter does not cast targets to host pointers or automatically invoke them. Memory calls read the guest pointer at runtime using DS for data or flat stack addressing for ESP/EBP bases. A synthetic indexed table test checks target changes and stack preservation. Ordinary mode still rejects indirect calls. Immediate MOV C6/C7 /0 and selector PUSH ES, PUSH DS and POP ES are supported. Segment pushes use zero-extended four-byte guest slots.

In the private Linux probe a harness explicitly entered the routine at object offset 0x12d5d2. It selected a priority-1 entry from nine records. All eight configurations selected guest address 0x14c122. After checking that the target was a single RET, the harness simulated the call stack transition, ran the translated RET and checked the return address. The translated continuation marked the first entry complete and selected priority 2 at guest address 0x13d6b1 (object offset 0x12d6b1). Execution stopped before that second call. This is a manually connected probe, not general indirect dispatch.

## Second initializer probe

The emitter supports FNINIT, FNSTCW m16 and AND EAX,imm32. Each CpuState owns its x87 state. A synthetic test checks both control words, adjacent bytes and reset tags.

On Linux x64 a standalone probe translated the first 47 bytes at object offset 0x12d6b1 from a private executable. With synthetic flat memory and the detection byte cleared, the probe observed AX = 3 after reading the reset control word and reached the call to object offset 0x12d676. Three nonzero inputs branched to 0x12d6f9 without resetting the FPU. Both exits preserved the saved EDX on the stack. The probe stopped at these boundaries and did not execute the nested detection routine or use a fully relocated game image.

### Nested FPU detection and return

A later private Linux x64 harness manually linked six translated fragments, including the detection routine at object offset 0x148a06. It explicitly pushed and verified guest return addresses. All 16 combinations of two control words, four initial detection bytes and two suppression flags returned with ESP, EBX and EDX restored. With detection enabled and no prior result, the routine distinguished opposite infinities and recorded type 3 in both bytes. This uses synthetic flat memory and standalone fragment entry points. The initializer dispatcher has not yet been connected to this return path.

The emitter now handles the tested x87 stack operations, control word load, status transfer, SAHF, word register pushes and pops, and word memory exchange. FWAIT assumes synchronous execution. FDIVP ST(1),ST(0) uses the finite arithmetic model and additionally handles masked normal division by signed zero. FCOMPP supports canonical normals, zeros and infinities. Unsupported comparisons and unmasked division by zero throw before stack writeback. Deferred exceptions and multiprocessor atomicity are not modeled.

### Initializer dispatch through priority 3

The optional dispatch helper in include/recomp/dispatch.hpp follows registered fragment entries only. GuestCall and GuestBranch use wrapping relative offsets. GuestIndirectCall supplies an absolute guest target. Calls require registered destinations and continuations before a guest return address is pushed. Nested returns check ESP and the saved address. A top-level RET exits the helper. Transition and per-fragment block limits are separate. Exceptions stop execution without rolling back guest state.

A private Linux x64 harness entered the translated initializer loop at guest address 0x13d5d2 with relocated LE objects and simulated selectors. The loop called priorities 1 and 2, resumed at 0x13d611 after each, marked exactly those two records complete and selected priority 3 at 0x161a1f (object offset 0x151a1f). A stop callback intercepted that entry before its first instruction. With a priority ceiling of 2 the loop returned with ESP and ES restored. Both paths passed with the original relocated data and in 16 additional cases varying the ceiling and detection bytes. This probe starts at the loop, not at program entry.

### Priority 3 arithmetic check

The emitter handles FLD and FCOMP with binary64 memory operands, FXCH, FDIV ST(0),ST(i), FMULP ST(1),ST(0) and FSUBP ST(1),ST(0). Binary64 conversion preserves finite values, signed zeros and infinities without host floating-point conversion. NaNs are rejected. Arithmetic retains the finite model's limits, including incomplete x87 exception flags.

In the private Linux x64 initializer-loop harness, priority 3 returned with an empty FPU stack. With the original relocated data, the arithmetic check left the flag at guest address 0x194878 clear. With a synthetic negative threshold it set bit zero. Both scenarios were tested with ceilings 3 and 255. Sixteen additional cases varied detection bytes and ceiling. At ceiling 3 the loop restored ESP and ES. At 255 it marked exactly three entries complete and reached the first priority-32 callback at 0x163d83 (object offset 0x153d83), where a stop callback intercepted execution.

### Environment initialization at priority 32

The translator supports FS/GS selector pushes and pops in four-byte slots, near Jcc and JMP with signed 32-bit displacements, TEST AL,imm8 and ES byte comparisons (3A and 80 /7). A synthetic scan exercises both segment bounds and selector restoration.

The private Linux x64 loop harness registered the fourth initializer at 0x163d83 and its translated memory-fill helpers. It supplied a synthetic DOS environment and simulated allocation and release callbacks. The original heap manager remains untested. The 48 cases combined ceilings 3, 32 and 255 with 0, 1, 3 or 8 strings and four modes (success, either allocation failing, or a pre-existing table). Ceiling 3 skipped this initializer. Higher ceilings marked four records complete and reached 0x158864 (object offset 0x148864), where execution stopped before the fifth initializer. Checks included allocation sizes, copied strings, pointer termination, zeroed flags, FS restoration and release after a failed second allocation.

## Run the nine-initializer probe locally

This optional C++17 target requires the original LE executable with SHA-256
`7fa367e78a3ed20ddbb4aecf52e1b88bfa7422e178b7274ea076e1039507be25`.
Use a separate private build directory. Keep the executable, generated C++ and compiled probe local.

```sh
cmake -S . -B build/probe -DCMAKE_BUILD_TYPE=Release -DRECOMP_INITIALIZER_EXE="/absolute/path/to/F1.EXE"
cmake --build build/probe --config Release --target initializer-probe
(cd build/probe && ctest -C Release -R '^initializer-probe$' --output-on-failure)
```

The generator validates the input, relocates the LE objects with simulated selectors and translates selected ranges. The probe starts at guest address 0x129c82, enters the original loop at 0x13d5d2 and checks the caller state at 0x129c8c before resuming execution. It checks all nine completion bytes, ESP, ES and FS. It does not execute the entire program from its LE entry point.

| Entry | Guest address | Additional check |
|---|---|---|
| 5 | 0x158864 | Five linked descriptor nodes in the expected order |
| 6 | 0x13e888 | Two function addresses stored in guest data |
| 7 | 0x13d6fb | Argument count, strings, program pointer and null terminator |
| 8 | 0x13cf72 | Hundredths since midnight |
| 9 | 0x13ce2f | Four polls per simulated second |

The 3,840 cases combine two clock start times (including midnight rollover), two environment sizes, four environment setup modes, ten command tails including quoted arguments, two DPMI responses, two DOS cleanup outcomes, three simulated open limits and two physical page counts. The DOS clock advances 25 hundredths per read. The calibration result validates loop behavior only. The heap uses separate guest mappings with simulated allocation and release callbacks. The original heap and real timing remain unverified.

The new emitter paths include CLC, INC dword memory and repeated MOVSB/MOVSD. The dispatch interrupt callback is optional. Unhandled requests still raise GuestInterrupt. Default builds require no game data.

### Application entry and cleanup

After validating the nine entries, the probe supplies a synthetic stack boundary and resumes the translated caller. It exercises the DPMI absent and present paths, including a simulated version query and lock request on the latter. The application at guest address 0x1251c receives the argument count and vector in EAX and EDX. The probe verifies both values in the new frame after the first subroutine returns.

The DOS interrupt handler accepts six specific temporary-file pointers in sequence. It never accesses the host filesystem for these requests. Each run simulates either six successful removals or six file-not-found responses and checks the translated error conversion in the latter case. Execution resumes at 0x12536 after the cleanup checks. The emitter now handles ENTER with nesting level zero, LEAVE and MOVZX from byte to 32-bit register.

### Configuration stream loops

The probe checks guest state at 0x12592 after twenty binary read-open attempts for the same configuration path and twenty calls to the stream close wrapper. The translated code parses the mode, allocates and recycles stream records, checks the active list and issues DOS position and close requests. The harness simulates low-level open, the device query, the heap and DOS responses. These preliminary loops do not read configuration bytes.

Limits of 0, 15 and 20 successful opens exercise failure, partial success and full success. The probe checks the result array, two position requests per valid handle, handle close order, descriptor state, restoration of the active list head and the guest stack. The next instruction starts checking the command-line argument count.

The emitter supports sign-extended PUSH imm8, OR AL,imm8, flat SS word stores and RET imm16 in standalone fragments. The dispatcher checks the saved stack pointer and return address before removing argument bytes.

### Command-line switches and memory threshold

The translated parser recognizes whole arguments NOVIDEO and NORAMCHECK regardless of ASCII case. NOVIDEO sets the flag at 0x18c130. NORAMCHECK clears the local guard at EBP-16. The probe checks both switches individually and together, repeated arguments, unrelated arguments and nonmatching prefixes or suffixes. The new ADD AL,imm8 and SUB AL,imm8 paths have a synthetic test covering all 256 byte inputs.

The guest still queries memory with NORAMCHECK. The probe supplies a simulated register-block response at 0x13e4aa with 1,774 or 1,775 physical pages of 4 KiB. At these inputs the guest computes 6,920 or 6,930 respectively and compares against 6,930. With the guard enabled, the lower case stops at 0x12626 before the insufficient-memory message. Other cases verify two 307,200-byte allocation requests and a DPMI alias request, then resume at 0x1266f. Allocation and selector services are simulated. The video flag is checked in memory only. No video playback or display is exercised.

### Configuration input

The optional probe accepts a second argument pointing to a local 28-byte F1.CFG. Without it, the probe uses a deterministic synthetic input. The original guest open and read wrappers run with simulated low-level open, unbuffered stream setup and DOS file services. Guest path strings cannot open host files.

Of the 3,840 cases, 2,496 pass the memory guard. These read 28 bytes, close the stream, execute seven standalone MOVSD instructions and compare both guest copies with the supplied bytes. The guest then calls 0x12019 to load the version information. An extra simulated open failure reaches the read wrapper with a null stream. The probe stops before dereferencing it. This does not establish that the original game can recover from a missing file.

### Version and date

To test the two data files from your installation, run the private probe with explicit paths after building it for the same executable.

```sh
build/probe/initializer-probe /path/to/F1.EXE /path/to/save/F1.CFG /path/to/save/VERSION.INF
```

The optional third input must be exactly 14 bytes. Without it, a synthetic version and date are used. The translated code requests four bytes and then ten bytes from the same simulated DOS handle. The probe checks both fields, the two zero writes, stream closure and stack restoration at 0x126c0. This is the checkpoint before the startup banner. File data comes from explicit local inputs or synthetic fixtures. Guest-selected paths are never used for host filesystem access.

### Banner, mouse, delay and CD-ROM checks

The probe resumes at 0x126c0. The emitter supports ADD EAX,imm32 and MOVZX r32,r/m16. The following four stages use translated guest control flow with simulated host services.

1. Capture the startup banner in memory. A limited formatter accepts literal text and the observed string substitutions. The probe checks message order, version, date and the optional NOVIDEO line.
2. Run the mouse reset query through the guest interrupt wrapper. The simulated INT 33h response selects either a detected driver or the original failure path.
3. Translate the calibrated delay loop using the simulated DOS clock. Verify the number of polls without sleeping in real time.
4. Run the MSCDEX installation query with simulated INT 2Fh responses for zero, one or two drives. Check the first drive letter and status. Successful runs resume CD initialization at guest address 0x213b7.

Of 3,840 cases, 2,496 pass the RAM guard. Device profiles rotate across these cases. There are 624 expected exits for an absent mouse, 624 for absent MSCDEX and 1,248 successful detections. Exit requests stop at the runtime exit entry. The probe does not access physical devices, mount a CD-ROM, render the banner on screen or execute the full game.

### Read-only disc probe

The optional fourth argument is a local, single-data-track ISO 9660 image. Supply the executable and both startup files first.

```sh
build/probe/initializer-probe /path/to/F1.EXE /path/to/save/F1.CFG /path/to/save/VERSION.INF /path/to/F1_PRO.iso
```

The probe reads the primary volume descriptor and the directory records for MOVIE/WON.MOV. It checks the file extent without decoding the movie. Only the explicit ISO argument is opened on the host. A missing ISO argument models an empty drive. Unsupported descriptors and invalid directory bounds cause a probe error.

Four stages follow the MSCDEX installation check.

1. Run the translated disc status loop with simulated device responses, including delayed readiness and the ten-attempt limit.
2. Build the DOS path with a restricted formatter and check the requested binary/text mode and drive path against the ISO lookup. The guest requests text mode here.
3. Exercise the translated open, close and failure branches for present and missing media files.
4. Model one data track from the ISO length. Translate minute/second/frame conversion and check the starting sector, lead-out and return to 0x21453. The emitter now handles SUB EAX,imm32.

With the tested ISO, 1,248 MSCDEX detections yield 312 simulated no-media exits, 312 missing-file exits and 624 successful track checks. Without an image all 1,248 cases take the no-media path. The probe does not infer extra audio tracks from a flat ISO. CD packet transport, DOS handles and device timing remain simulated.
