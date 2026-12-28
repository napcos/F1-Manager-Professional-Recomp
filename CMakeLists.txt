cmake_minimum_required(VERSION 3.20)
project(F1ManagerRecomp LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "A 64-bit x86 compiler is required.")
endif()
set(CMAKE_CXX_EXTENSIONS OFF)
include(CTest)
include(cmake/ConvertExecutable.cmake)

# DOS executable inspection
add_library(recomp_le STATIC src/le.cpp src/sha256.cpp src/fixups.cpp)
target_include_directories(recomp_le PUBLIC include)
target_compile_features(recomp_le PUBLIC cxx_std_17)
add_executable(le-tool src/main.cpp)
target_link_libraries(le-tool PRIVATE recomp_le)

# SR, the static recompiler
file(GLOB sr_sources CONFIGURE_DEPENDS third_party/sr/*.c third_party/sr/udis86-1.6/libudis86/*.c)
add_executable(sr ${sr_sources} third_party/sr/container_helpers.cpp)
target_include_directories(sr PRIVATE third_party/sr/udis86-1.6)
target_compile_definitions(sr PRIVATE OUTPUT_TYPE=OUT_X64)
target_compile_features(sr PRIVATE cxx_std_20)
if(MSVC)
    target_compile_definitions(sr PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sr PRIVATE /w)
else()
    target_compile_options(sr PRIVATE -w)
endif()
add_executable(near-jumps tools/near_jumps.cpp)
target_compile_features(near-jumps PRIVATE cxx_std_17)

# Converted code holds 32-bit pointers, so programs that contain it are linked
# at a fixed address below 2 GiB.
enable_language(ASM_NASM)
set(sr_asm third_party/sr/x64-support)
find_package(Threads REQUIRED)
add_library(guest_entry OBJECT runtime/entry.asm runtime/interrupts.cpp)
target_include_directories(guest_entry PRIVATE ${sr_asm})
target_compile_features(guest_entry PRIVATE cxx_std_17)
add_library(guest_link INTERFACE)
target_include_directories(guest_link INTERFACE runtime)
target_compile_features(guest_link INTERFACE cxx_std_17)
target_sources(guest_link INTERFACE $<TARGET_OBJECTS:guest_entry>)
target_link_libraries(guest_link INTERFACE Threads::Threads)
if(WIN32)
    target_link_libraries(guest_link INTERFACE gdi32 user32 winmm)
else()
    find_package(SDL2 REQUIRED) # window, input and sound
endif()
if(MSVC)
    # The stack is larger than the space below the program, so Windows cannot
    # put it on the addresses that memory::map_low needs.
    target_link_options(guest_link INTERFACE
        /BASE:0x200000 /STACK:0x200000 /DYNAMICBASE:NO /FIXED /HIGHENTROPYVA:NO /INCREMENTAL:NO
        /SECTION:cseg01,ERW /SECTION:cseg02,ERW)
else()
    target_compile_options(guest_entry PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-pie;-Wall;-Wextra>)
    target_compile_options(guest_link INTERFACE $<$<COMPILE_LANGUAGE:CXX>:-fno-pie>)
    target_link_options(guest_link INTERFACE -no-pie -Wl,--no-warn-rwx-segments)
    if(NOT WIN32)
        # Saved games only fit a program with the game at the same addresses.
        # Changing these numbers makes existing saves unusable. Not done on
        # Windows, which refuses programs with gaps between sections.
        target_link_options(guest_link INTERFACE -Wl,--section-start=gentry=0x1000000
            -Wl,--section-start=cseg01=0x1010000 -Wl,--section-start=cseg02=0x12f0000
            -Wl,--section-start=dseg03=0x1300000 -Wl,--section-start=garena=0x2000000)
    endif()
endif()

# Stands in for DOS and the PC hardware. Always built, so CI compiles it.
add_library(runtime OBJECT runtime/main.cpp runtime/canvas.cpp runtime/dos.cpp runtime/files.cpp runtime/input.cpp
    runtime/memory.cpp runtime/menu.cpp runtime/snapshot.cpp runtime/sound.cpp runtime/video.cpp runtime/window.cpp runtime/font.asm
    ${sr_asm}/asm_int.asm ${sr_asm}/asm_inout.asm)
target_include_directories(runtime PRIVATE include runtime ${sr_asm} third_party/stb third_party/barlow)
set_source_files_properties(runtime/font.asm PROPERTIES
    OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/barlow/BarlowCondensed-SemiBold.ttf")
if(NOT WIN32)
    target_link_libraries(runtime PRIVATE SDL2::SDL2)
endif()
target_compile_features(runtime PRIVATE cxx_std_17)
if(MSVC)
    target_compile_definitions(runtime PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(runtime PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-pie;-Wall;-Wextra>)
endif()

# The game itself. The ISO is the user's own copy; it and everything generated
# from it stay in the build directory.
set(F1_ISO "" CACHE FILEPATH "Path to the ISO image of the game")
option(F1_TOOLS_ONLY "Build only the tools and tests, which need no ISO image" OFF)
if(NOT F1_TOOLS_ONLY)
    if(NOT F1_ISO)
        message(FATAL_ERROR "The ISO image of the game is needed: add -DF1_ISO=/path/to/game.iso "
            "(or -DF1_TOOLS_ONLY=ON to build only the tools and tests).")
    endif()
    get_filename_component(iso "${F1_ISO}" ABSOLUTE)
    if(NOT EXISTS "${iso}")
        message(FATAL_ERROR "There is no ${iso}")
    endif()
    set(disc_files "${CMAKE_CURRENT_BINARY_DIR}/disc")
    file(ARCHIVE_EXTRACT INPUT "${iso}" DESTINATION "${disc_files}" PATTERNS F1.EXE)
    if(NOT EXISTS "${disc_files}/F1.EXE")
        message(FATAL_ERROR "There is no F1.EXE in ${iso}")
    endif()
    file(SHA256 "${disc_files}/F1.EXE" f1_hash)
    if(NOT f1_hash STREQUAL "7fa367e78a3ed20ddbb4aecf52e1b88bfa7422e178b7274ea076e1039507be25")
        message(FATAL_ERROR "The F1.EXE in this ISO is not the supported version (SHA-256 ${f1_hash}).")
    endif()
    convert_executable(f1 "${disc_files}/F1.EXE" "${PROJECT_SOURCE_DIR}/hints/f1")
    add_executable(f1 "${f1_OBJECT}" $<TARGET_OBJECTS:runtime>)
    target_link_libraries(f1 PRIVATE guest_link)
    if(NOT WIN32)
        target_link_libraries(f1 PRIVATE SDL2::SDL2)
    endif()
    # The finished program carries the disc, so it needs no other file.
    add_executable(attach-disc tools/attach_disc.cpp)
    target_include_directories(attach-disc PRIVATE include)
    target_compile_features(attach-disc PRIVATE cxx_std_17)
    add_dependencies(f1 attach-disc)
    set_target_properties(f1 PROPERTIES LINK_DEPENDS "${iso}")
    add_custom_command(TARGET f1 POST_BUILD COMMAND attach-disc "$<TARGET_FILE:f1>" "${iso}"
        COMMENT "Adding the disc to the program" VERBATIM)
endif()

if(BUILD_TESTING)
    foreach(test IN ITEMS le disc)
        add_executable(${test}-tests tests/test_${test}.cpp)
        target_link_libraries(${test}-tests PRIVATE recomp_le)
        add_test(NAME ${test}-tests COMMAND ${test}-tests)
    endforeach()

    add_executable(memory-tests tests/test_memory.cpp runtime/memory.cpp)
    target_link_libraries(memory-tests PRIVATE guest_link)
    add_test(NAME memory-tests COMMAND memory-tests)

    # Convert, assemble, link and run a small DOS program.
    add_executable(make-sr-fixture tests/make_sr_fixture.cpp)
    target_compile_features(make-sr-fixture PRIVATE cxx_std_17)
    set(fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture.exe")
    add_custom_command(OUTPUT "${fixture}" COMMAND make-sr-fixture "${fixture}"
        DEPENDS make-sr-fixture VERBATIM)
    convert_executable(fixture "${fixture}" "${PROJECT_SOURCE_DIR}/tests/sr_fixture")
    add_executable(sr-tests tests/test_sr.cpp "${fixture_OBJECT}")
    target_link_libraries(sr-tests PRIVATE guest_link)
    add_test(NAME sr-tests COMMAND sr-tests)
endif()
