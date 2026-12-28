cmake_minimum_required(VERSION 3.16)
project(RecompTools LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Recomp requires a 64-bit compiler target; 32-bit builds are not supported.")
endif()
include(CheckCXXSourceCompiles)
check_cxx_source_compiles([=[
#if defined(_M_ARM64EC) || (!defined(__x86_64__) && !defined(_M_X64))
#error Native x86-64 target required
#endif
static_assert(sizeof(void*) == 8, "64-bit pointers required");
int main() { return 0; }
]=] RECOMP_NATIVE_X64)
if(NOT RECOMP_NATIVE_X64)
    message(FATAL_ERROR "Recomp requires a native x86-64 compiler target.")
endif()
add_library(recomp_le STATIC src/le.cpp src/sha256.cpp src/fixups.cpp)
target_include_directories(recomp_le PUBLIC include)
target_compile_features(recomp_le PUBLIC cxx_std_17)
set_target_properties(recomp_le PROPERTIES CXX_EXTENSIONS OFF)
add_executable(le-tool src/main.cpp)
target_link_libraries(le-tool PRIVATE recomp_le)
include(CTest)
if(BUILD_TESTING)
    add_executable(disc-tests tests/test_disc.cpp)
    target_compile_features(disc-tests PRIVATE cxx_std_17)
    add_test(NAME disc-tests COMMAND disc-tests)
    add_executable(host-tests tests/test_host.cpp)
    target_include_directories(host-tests PRIVATE include)
    target_compile_features(host-tests PRIVATE cxx_std_17)
    add_test(NAME host-tests COMMAND host-tests)
endif()
if(BUILD_TESTING)
    add_executable(le-tests tests/test_le.cpp)
    target_link_libraries(le-tests PRIVATE recomp_le)
    add_test(NAME le-tests COMMAND le-tests)
endif()

# Generic x86 analysis interface; Zydis is opt-in and not fetched automatically.
add_library(recomp_x86 STATIC src/x86.cpp src/flow.cpp)
target_include_directories(recomp_x86 PUBLIC include)
target_compile_features(recomp_x86 PUBLIC cxx_std_17)
set_target_properties(recomp_x86 PROPERTIES CXX_EXTENSIONS OFF)

if(BUILD_TESTING)
    add_executable(x86-tests tests/test_x86.cpp)
    target_link_libraries(x86-tests PRIVATE recomp_x86)
    add_test(NAME x86-tests COMMAND x86-tests)
    add_executable(flow-tests tests/test_flow.cpp)
    target_link_libraries(flow-tests PRIVATE recomp_x86)
    add_test(NAME flow-tests COMMAND flow-tests)
endif()

option(RECOMP_WITH_ZYDIS "Build the optional Zydis 4 x86 decoder" OFF)
if(RECOMP_WITH_ZYDIS)
    find_package(zydis 4 CONFIG REQUIRED)
    add_library(recomp_zydis STATIC src/x86_zydis.cpp)
    target_link_libraries(recomp_zydis PUBLIC recomp_x86 PRIVATE Zydis::Zydis)
    add_executable(x86-tool src/x86_main.cpp)
    target_link_libraries(x86-tool PRIVATE recomp_zydis)
    if(BUILD_TESTING)
        add_executable(zydis-tests tests/test_zydis.cpp)
        target_link_libraries(zydis-tests PRIVATE recomp_zydis)
        add_test(NAME zydis-tests COMMAND zydis-tests)
    endif()
endif()

# Checked 32-bit logical addresses, hosted in a native x86-64 process.
add_library(recomp_memory STATIC src/memory.cpp)
target_include_directories(recomp_memory PUBLIC include)
target_compile_features(recomp_memory PUBLIC cxx_std_17)
set_target_properties(recomp_memory PROPERTIES CXX_EXTENSIONS OFF)
if(BUILD_TESTING)
    add_executable(memory-tests tests/test_memory.cpp)
    target_link_libraries(memory-tests PRIVATE recomp_memory)
    add_test(NAME memory-tests COMMAND memory-tests)
endif()

# Generic x86 architectural state and ALU helpers; no instruction execution.
add_library(recomp_cpu STATIC src/cpu.cpp)
target_link_libraries(recomp_cpu PUBLIC recomp_memory)
target_compile_features(recomp_cpu PUBLIC cxx_std_17)
set_target_properties(recomp_cpu PROPERTIES CXX_EXTENSIONS OFF)
if(BUILD_TESTING)
    add_executable(cpu-tests tests/test_cpu.cpp)
    target_link_libraries(cpu-tests PRIVATE recomp_cpu)
    add_test(NAME cpu-tests COMMAND cpu-tests)
    add_executable(dispatch-tests tests/test_dispatch.cpp)
    target_link_libraries(dispatch-tests PRIVATE recomp_cpu)
    add_test(NAME dispatch-tests COMMAND dispatch-tests)
endif()

# Compare the generic byte shift/rotate helpers with the host CPU on Linux.
# The asm oracle is optional; the portable tests run on Windows/MSVC as well.
if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    add_executable(cpu-native-tests tests/test_cpu_native.cpp)
    target_link_libraries(cpu-native-tests PRIVATE recomp_cpu)
    target_compile_options(cpu-native-tests PRIVATE -mno-red-zone)
    add_test(NAME cpu-native-tests COMMAND cpu-native-tests)
endif()

# Explicit x87 data format and checked stack state; no floating-point ALU.
add_library(recomp_x87 STATIC src/x87.cpp src/x87_math.cpp)
target_include_directories(recomp_x87 PUBLIC include)
target_compile_features(recomp_x87 PUBLIC cxx_std_17)
set_target_properties(recomp_x87 PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(recomp_cpu PUBLIC recomp_x87)
if(BUILD_TESTING)
    add_executable(x87-tests tests/test_x87.cpp)
    target_link_libraries(x87-tests PRIVATE recomp_x87)
    add_test(NAME x87-tests COMMAND x87-tests)
endif()
if(BUILD_TESTING)
    add_executable(x87-math-tests tests/test_x87_math.cpp)
    target_link_libraries(x87-math-tests PRIVATE recomp_x87)
    add_test(NAME x87-math-tests COMMAND x87-math-tests)
endif()
if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    add_executable(x87-native-tests tests/test_x87_native.cpp)
    target_link_libraries(x87-native-tests PRIVATE recomp_x87)
    add_test(NAME x87-native-tests COMMAND x87-native-tests)
endif()

# Ahead-of-time translation demo. Only fixed synthetic examples are built.
add_executable(x86-emit src/emit.cpp)
target_link_libraries(x86-emit PRIVATE recomp_x86)
if(RECOMP_WITH_ZYDIS)
    target_link_libraries(x86-emit PRIVATE recomp_zydis)
    target_compile_definitions(x86-emit PRIVATE RECOMP_CHECK_ZYDIS)
endif()
if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    function(translated_fixture target fixture hex)
        set(output "${CMAKE_CURRENT_BINARY_DIR}/generated_${target}.cpp")
        add_custom_command(OUTPUT "${output}"
            COMMAND x86-emit ${ARGN} "${hex}" "${output}"
            DEPENDS x86-emit VERBATIM)
        add_executable(${target} "${fixture}" "${output}")
        target_link_libraries(${target} PRIVATE recomp_cpu)
        add_test(NAME ${target} COMMAND ${target})
    endfunction()
    translated_fixture(translated-tests tests/test_translated.cpp
        "b8 00 00 00 00 85 c9 74 05 01 c8 49 75 fb c3")
    translated_fixture(translated-calls tests/test_calls.cpp
        "8b 44 8b fc e8 04 00 00 00 89 43 08 c3 50 e8 04 00 00 00 5a 01 d0 c3 40 c3")
    translated_fixture(translated-return tests/test_return.cpp
        "e8 01 00 00 00 c3 89 04 24 c3")
    translated_fixture(translated-alu tests/test_alu.cpp
        "01 44 8b fc 83 6b 08 ff 03 43 04 81 73 08 78 56 34 12 8d 54 8b fc 39 02 c3")
    translated_fixture(translated-carry tests/test_carry.cpp
        "13 03 83 d9 00 83 e1 0f 81 c9 80 00 00 00 f7 03 00 00 00 80 8d 93 00 10 00 00 c3")
    translated_fixture(translated-widths tests/test_widths.cpp
        "b4 80 00 c4 88 23 66 8b 4b 01 66 83 c1 ff 66 89 4b 01 d0 ec 66 c1 7b 01 02 d3 e2 c3")
    translated_fixture(translated-products tests/test_products.cpp
        "f6 e3 f6 f1 66 f7 2e 66 f7 7e 02 c3")
    translated_fixture(translated-wide tests/test_wide.cpp
        "f7 e3 f7 f1 c3")
    translated_fixture(translated-rotate tests/test_rotate.cpp
        "d0 03 c0 d4 01 66 d1 da d3 ce c3")
    translated_fixture(translated-imul tests/test_imul.cpp
        "66 6b 0b fd 69 53 02 00 01 00 00 0f af c6 c3")
    translated_fixture(translated-dos tests/test_dos.cpp
        "fa a2 00 10 00 00 66 a3 01 10 00 00 a3 03 10 00 00 a0 00 10 00 00 66 a1 01 10 00 00 a1 03 10 00 00 fb cd 21")
    translated_fixture(translated-fragment tests/test_fragment.cpp
        "fa 66 3d 00 00 75 07" --fragment)
    translated_fixture(translated-segments tests/test_segments.cpp
        "66 8c ee 8c 07 8e 27 8c e1 66 8c db 66 b8 06 00 cd 31")
    translated_fixture(translated-es tests/test_es.cpp
        "66 26 8b 43 06 26 89 03 c3")
    translated_fixture(translated-scan tests/test_scan.cpp
        "66 26 8c 5b 04 3e b8 07 00 00 00 fc f3 ae c3")
    translated_fixture(translated-slot tests/test_slot.cpp
        "66 26 8c 5b 02 8e d8 66 2e 8e 1d 02 00 00 00 c3")
    translated_fixture(translated-strings tests/test_strings.cpp
        "f3 a4 a4 aa b9 01 00 00 00 f3 aa c3")
    translated_fixture(translated-environment tests/test_environment.cpp
        "26 66 8e 1b 8b 06 0d 20 20 20 20 80 3e 00 ac 75 fa 1f c3")
    translated_fixture(translated-clear tests/test_clear.cpp
        "24 f0 f3 ab e8 10 00 00 00" --fragment)
    translated_fixture(translated-indirect tests/test_indirect.cpp
        "06 1e 07 c6 03 02 ff d1" --fragment)
    translated_fixture(translated-call-memory tests/test_call_memory.cpp
        "ff 54 8b fc" --fragment)
    translated_fixture(translated-fpu-control tests/test_fpu_control.cpp
        "d9 3b db e3 d9 3c 24 25 ff 00 00 00 c3")
    translated_fixture(translated-fpu-compare tests/test_fpu_compare.cpp
        "66 52 9b db e3 d9 e8 d9 e0 d9 ee de f9 d9 c0 d9 e0 de d9 df e0 9e d9 2c 24 66 87 1c 24 66 59 c3")
    translated_fixture(translated-fpu-binary64 tests/test_fpu_binary64.cpp
        "dd 03 dd 43 08 dd 43 10 d9 c9 d8 f1 de c9 de e9 dc 5b 18 df e0 c3")
    translated_fixture(translated-segment-loop tests/test_segment_loop.cpp
        "0f a0 0f a8 8e e0 8e e8 26 80 38 00 0f 84 06 00 00 00 40 e9 f0 ff ff ff 26 3a 10 0f 85 01 00 00 00 40 a8 03 e9 01 00 00 00 40 0f a9 0f a1 c3")
    translated_fixture(translated-dos-time tests/test_dos_time.cpp
        "f8 b4 2c cd 21" --fragment)
    translated_fixture(translated-rep-copy tests/test_rep_copy.cpp
        "f2 a5 b9 01 00 00 00 f2 a4 ff 03 c3")
    translated_fixture(translated-frame tests/test_frame.cpp
        "c8 84 00 00 0f b6 cc 88 0c 24 0f b6 85 7c ff ff ff c9 c3")
    translated_fixture(translated-cleanup-return tests/test_cleanup_return.cpp
        "6a ff 59 0c 80 66 36 89 47 02 c2 04 00" --fragment)
    translated_fixture(translated-al-immediate tests/test_al_immediate.cpp
        "2c 61 0f b6 d0 04 41 c3")
    translated_fixture(translated-movsd tests/test_movsd.cpp "a5 c3")
    translated_fixture(translated-startup-words tests/test_startup_words.cpp
        "0f b7 ca 0f b7 43 01 05 ff 7f ff ff c3")
    translated_fixture(translated-sub-eax tests/test_sub_eax.cpp "2d 96 00 00 00 c3")
    foreach(bad IN ITEMS "2d960000" "05ff7fff" "0fb7" "0fb743" "04" "2c" "66368947" "c204" "c20400" "6a" "0c" "c88400" "c8000001c3" "0fb6" "0fb604" "0fb6850000" "ff04" "ff050000" "f2" "0f85ff0000" "e9010000" "268038" "a8" "dd44" "dc1d0000" "d8f8c3" "decac3" "668704" "d92c" "def8c3" "dfe1c3" "db" "d93c" "d9ffc3" "25ff00" "ff14" "ff548b" "ff15000000" "ff13c3" "8ec8c3" "8ed0c3" "8cf0c3" "668e04"
        "cd" "66a30102" "a00000" "663d00" "3c" "3d000000"
        "0faf" "660faf04" "6b03" "69c00200" "c00b"
        "66" "66b801" "6681c001" "f6" "66f774" "c1e0" "d3f0c3" "66d1"
        "8dc0c3" "834304" "8103000000" "f7030102" "f713c3" "8b04" "8b45" "8b050000" "8b8400" "b801" "eb7f" "90" "e87f000000c3" "ebff" "ffd0c3")
        add_test(NAME reject-${bad} COMMAND x86-emit "${bad}")
        set_tests_properties(reject-${bad} PROPERTIES WILL_FAIL TRUE)
    endforeach()
endif()

# Private integration test. Default builds never read a game executable.
set(RECOMP_INITIALIZER_EXE "" CACHE FILEPATH "Local F1.EXE for the nine-initializer probe")
if(RECOMP_INITIALIZER_EXE)
    if(CMAKE_CROSSCOMPILING OR NOT EXISTS "${RECOMP_INITIALIZER_EXE}")
        message(FATAL_ERROR "The initializer probe requires a native build and a local F1.EXE")
    endif()
    add_executable(initializer-gen probes/generate.cpp src/emit.cpp)
    target_compile_definitions(initializer-gen PRIVATE RECOMP_PROBE_GENERATOR)
    target_link_libraries(initializer-gen PRIVATE recomp_x86 recomp_le)
    set(probe_source "${CMAKE_CURRENT_BINARY_DIR}/private_initializers.cpp")
    add_custom_command(OUTPUT "${probe_source}"
        COMMAND initializer-gen "${RECOMP_INITIALIZER_EXE}" "${probe_source}"
        DEPENDS initializer-gen "${RECOMP_INITIALIZER_EXE}" VERBATIM)
    add_executable(initializer-probe probes/initializers.cpp "${probe_source}")
    target_include_directories(initializer-probe PRIVATE probes)
    target_link_libraries(initializer-probe PRIVATE recomp_cpu recomp_le)
    if(BUILD_TESTING)
        add_test(NAME initializer-probe COMMAND initializer-probe "${RECOMP_INITIALIZER_EXE}")
    endif()
endif()
