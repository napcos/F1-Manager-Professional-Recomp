cmake_minimum_required(VERSION 3.20)
project(F1ManagerRecomp LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "A 64-bit x86 compiler is required.")
endif()
set(CMAKE_CXX_EXTENSIONS OFF)
if(MINGW)
    add_link_options(-static) # so that the programs need no MinGW DLLs
endif()
include(CTest)
include(cmake/ConvertExecutable.cmake)

# DOS executable inspection
add_library(recomp_le STATIC src/le.cpp src/sha256.cpp src/fixups.cpp)
target_include_directories(recomp_le PUBLIC include)
target_compile_features(recomp_le PUBLIC cxx_std_17)
add_executable(le-tool src/main.cpp)
target_link_libraries(le-tool PRIVATE recomp_le)

include(cmake/BuildTools.cmake)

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
elseif(MINGW)
    # The same for MinGW.
    target_link_options(guest_link INTERFACE
        -Wl,--image-base,0x200000 -Wl,--stack,0x200000 -Wl,--disable-dynamicbase
        -Wl,--disable-high-entropy-va -Wl,--disable-reloc-section)
else()
    target_compile_options(guest_entry PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-pie;-Wall;-Wextra>)
    target_compile_options(guest_link INTERFACE $<$<COMPILE_LANGUAGE:CXX>:-fno-pie>)
    target_link_options(guest_link INTERFACE -no-pie -Wl,--no-warn-rwx-segments)
    # Saved games only fit a program with the game at the same addresses.
    # Changing these numbers makes existing saves unusable. Not done on
    # Windows, which refuses programs with gaps between sections.
    target_link_options(guest_link INTERFACE -Wl,--section-start=gentry=0x1000000
        -Wl,--section-start=cseg01=0x1010000 -Wl,--section-start=cseg02=0x12f0000
        -Wl,--section-start=dseg03=0x1300000 -Wl,--section-start=dseg02=0x1480000
        -Wl,--section-start=garena=0x2000000)
endif()

# Stands in for DOS and the PC hardware. Always built, so CI compiles it.
add_library(runtime OBJECT runtime/main.cpp runtime/canvas.cpp runtime/cheats.cpp runtime/divide.cpp runtime/dos.cpp runtime/drivers.cpp
    runtime/files.cpp runtime/gpu.cpp runtime/input.cpp runtime/memory.cpp runtime/menu.cpp runtime/scenery.cpp runtime/snapshot.cpp runtime/sound.cpp
    runtime/upscale.cpp runtime/video.cpp runtime/window.cpp runtime/font.asm
    ${sr_asm}/asm_int.asm ${sr_asm}/asm_inout.asm)
target_include_directories(runtime PRIVATE include runtime ${sr_asm} third_party/stb third_party/barlow third_party/vulkan)
set_source_files_properties(runtime/font.asm PROPERTIES
    OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/barlow/BarlowCondensed-SemiBold.ttf")
if(NOT WIN32)
    target_link_libraries(runtime PRIVATE SDL2::SDL2)
else()
    target_sources(runtime PRIVATE runtime/stretch.cpp)
endif()
target_compile_features(runtime PRIVATE cxx_std_17)
if(MSVC)
    target_compile_definitions(runtime PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(runtime PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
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
    file(ARCHIVE_EXTRACT INPUT "${iso}" DESTINATION "${disc_files}" PATTERNS F1.EXE 3D.RSC)
    if(NOT EXISTS "${disc_files}/F1.EXE")
        message(FATAL_ERROR "There is no F1.EXE in ${iso}")
    endif()
    file(SHA256 "${disc_files}/F1.EXE" f1_hash)
    if(NOT f1_hash STREQUAL "7fa367e78a3ed20ddbb4aecf52e1b88bfa7422e178b7274ea076e1039507be25")
        message(FATAL_ERROR "The F1.EXE in this ISO is not the supported version (SHA-256 ${f1_hash}).")
    endif()
    # The 3D library loads its drivers at run time. They are converted together.
    file(SHA256 "${disc_files}/3D.RSC" resources_hash)
    if(NOT resources_hash STREQUAL "1cfb0bebf34e4a8ace34515cca78b081a6aee714afb4b3e2f729b065dd7e8d95")
        message(FATAL_ERROR "The 3D.RSC in this ISO is not the supported version (SHA-256 ${resources_hash}).")
    endif()
    set(drivers "${CMAKE_CURRENT_BINARY_DIR}/drivers.exe")
    add_custom_command(OUTPUT "${drivers}" COMMAND link-drivers "${disc_files}/3D.RSC" "${drivers}"
        DEPENDS link-drivers "${disc_files}/3D.RSC" COMMENT "Linking the 3D drivers" VERBATIM)
    convert_executable(drivers "${drivers}" "${PROJECT_SOURCE_DIR}/hints/drivers")
    convert_executable(f1 "${disc_files}/F1.EXE" "${PROJECT_SOURCE_DIR}/hints/f1")
    add_executable(f1 "${f1_OBJECT}" "${drivers_OBJECT}" $<TARGET_OBJECTS:runtime>)
    target_link_libraries(f1 PRIVATE guest_link)
    if(NOT WIN32)
        target_link_libraries(f1 PRIVATE SDL2::SDL2)
    endif()
    # The finished program carries the disc, so it needs no other file.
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

    add_executable(upscale-tests tests/test_upscale.cpp runtime/upscale.cpp runtime/scenery.cpp)
    target_include_directories(upscale-tests PRIVATE runtime third_party/stb)
    target_compile_features(upscale-tests PRIVATE cxx_std_17)
    target_link_libraries(upscale-tests PRIVATE Threads::Threads)
    add_test(NAME upscale-tests COMMAND upscale-tests)

    add_executable(scenery-tests tests/test_scenery.cpp runtime/scenery.cpp)
    target_include_directories(scenery-tests PRIVATE runtime third_party/stb)
    target_compile_features(scenery-tests PRIVATE cxx_std_17)
    add_test(NAME scenery-tests COMMAND scenery-tests)

    add_executable(divide-tests tests/test_divide.cpp runtime/divide.cpp)
    target_include_directories(divide-tests PRIVATE runtime)
    target_compile_features(divide-tests PRIVATE cxx_std_17)
    add_test(NAME divide-tests COMMAND divide-tests)

    add_executable(stretch-tests tests/test_stretch.cpp runtime/stretch.cpp)
    target_include_directories(stretch-tests PRIVATE runtime)
    target_compile_features(stretch-tests PRIVATE cxx_std_17)
    add_test(NAME stretch-tests COMMAND stretch-tests)

    add_executable(cheats-tests tests/test_cheats.cpp runtime/cheats.cpp)
    target_include_directories(cheats-tests PRIVATE runtime)
    target_compile_features(cheats-tests PRIVATE cxx_std_17)
    add_test(NAME cheats-tests COMMAND cheats-tests)

    # Convert, assemble, link and run a small DOS program.
    set(fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture.exe")
    add_custom_command(OUTPUT "${fixture}" COMMAND make-sr-fixture "${fixture}"
        DEPENDS make-sr-fixture VERBATIM)
    convert_executable(fixture "${fixture}" "${PROJECT_SOURCE_DIR}/tests/sr_fixture")
    add_executable(sr-tests tests/test_sr.cpp "${fixture_OBJECT}")
    target_link_libraries(sr-tests PRIVATE guest_link)
    add_test(NAME sr-tests COMMAND sr-tests)
endif()
