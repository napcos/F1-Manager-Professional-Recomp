cmake_minimum_required(VERSION 3.20)
project(F1ManagerRecomp VERSION 1.0.1 LANGUAGES C CXX)
set(F1_VERSION "1.0.1 RT") # what the programs show, for the number above; RT is for ray tracing

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "A 64-bit x86 compiler is required.")
endif()
# Fixed, because newer compilers start with C++20, where u8string() is no longer
# a std::string.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# So that the programs need no Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MINGW)
    add_link_options(-static) # so that the programs need no MinGW DLLs
endif()
include(CTest)

# Where the launcher's download button finds the graphics and the films. Without a link
# it has no such button, for the graphics of that edition or for the films.
set(F1_HD_ITALIAN_URL "" CACHE STRING "Link to f1-hd.dat for the Italian game, for the launcher's download button")
set(F1_HD_ENGLISH_URL "" CACHE STRING "Link to f1-hd-english.dat for the English game")
set(F1_FILMS_URL "" CACHE STRING "Link to f1-film.dat, the restored films for both")
# Where it looks for newer versions of itself. Without it, it has no button for that.
set(F1_RELEASES_URL "" CACHE STRING "Address of the list of releases in GitHub's API")
foreach(link IN ITEMS F1_HD_ITALIAN_URL F1_HD_ENGLISH_URL F1_FILMS_URL F1_RELEASES_URL)
    if(NOT "${${link}}" STREQUAL "" AND NOT "${${link}}" MATCHES "^https://[^/ \"\\]+/[^ \"\\]+$")
        message(FATAL_ERROR "${link} is not an https link: ${${link}}")
    endif()
endforeach()
if(NOT F1_HD_ITALIAN_URL OR NOT F1_HD_ENGLISH_URL)
    message(STATUS "The launcher will have no download button for the HD graphics of an edition without a link (F1_HD_ITALIAN_URL, F1_HD_ENGLISH_URL)")
endif()

# DOS executable inspection
add_library(recomp_le STATIC src/le.cpp src/sha256.cpp src/fixups.cpp)
target_include_directories(recomp_le PUBLIC include)
target_compile_features(recomp_le PUBLIC cxx_std_17)
add_executable(le-tool src/main.cpp)
target_link_libraries(le-tool PRIVATE recomp_le)

enable_language(ASM_NASM)
add_subdirectory(installer)
include(cmake/BuildTools.cmake)

# Converted code holds 32-bit pointers, so programs that run it are linked at
# a fixed address below 2 GiB, with room for the game (see game_image.hpp).
set(sr_asm third_party/sr/x64-support)
find_package(Threads REQUIRED)
add_library(guest_entry OBJECT runtime/entry.asm runtime/interrupts.cpp)
target_include_directories(guest_entry PRIVATE include ${sr_asm})
target_compile_features(guest_entry PRIVATE cxx_std_17)
if(MINGW)
    set_source_files_properties(runtime/entry.asm PROPERTIES COMPILE_DEFINITIONS MINGW)
endif()
add_library(guest_link INTERFACE)
target_include_directories(guest_link INTERFACE include runtime)
target_compile_features(guest_link INTERFACE cxx_std_17)
target_sources(guest_link INTERFACE $<TARGET_OBJECTS:guest_entry>)
target_link_libraries(guest_link INTERFACE Threads::Threads)
if(WIN32)
    target_link_libraries(guest_link INTERFACE gdi32 user32 winmm)
else()
    include(cmake/Sdl.cmake) # window, input and sound
endif()
if(MSVC)
    # The program covers the addresses that memory::map_low needs, see entry.asm.
    target_link_options(guest_link INTERFACE
        /BASE:0x70000 /STACK:0x200000 /DYNAMICBASE:NO /FIXED /HIGHENTROPYVA:NO /INCREMENTAL:NO)
elseif(MINGW)
    # The same for MinGW.
    target_link_options(guest_link INTERFACE
        -Wl,--image-base,0x70000 -Wl,--stack,0x200000 -Wl,--disable-dynamicbase
        -Wl,--disable-high-entropy-va -Wl,--disable-reloc-section)
else()
    target_compile_options(guest_entry PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-pie;-Wall;-Wextra>)
    target_compile_options(guest_link INTERFACE $<$<COMPILE_LANGUAGE:CXX>:-fno-pie>)
    target_link_options(guest_link INTERFACE -no-pie)
    # Changing these numbers makes existing saved games unusable. Windows
    # refuses programs with gaps between sections; see runtime/entries.hpp.
    target_link_options(guest_link INTERFACE -Wl,--section-start=gentry=0x1000000
        -Wl,--section-start=gspace=0x1010000)
endif()

# Puts converted code into memory. It calls the runtime for DOS and hardware.
add_library(guest_code INTERFACE)
target_link_libraries(guest_code INTERFACE guest_link)
target_include_directories(guest_code INTERFACE ${sr_asm})
target_sources(guest_code INTERFACE ${PROJECT_SOURCE_DIR}/runtime/game_memory.cpp
    ${PROJECT_SOURCE_DIR}/${sr_asm}/asm_int.asm ${PROJECT_SOURCE_DIR}/${sr_asm}/asm_inout.asm)

# Reads the restored films.
file(GLOB openh264 CONFIGURE_DEPENDS third_party/openh264/common/src/*.cpp third_party/openh264/decoder/src/*.cpp)
add_library(openh264 STATIC ${openh264})
target_include_directories(openh264 PRIVATE third_party/openh264/common/inc third_party/openh264/decoder/inc)
target_include_directories(openh264 SYSTEM PUBLIC third_party/openh264/api)
target_link_libraries(openh264 PUBLIC Threads::Threads)
if(MSVC)
    target_compile_definitions(openh264 PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    target_compile_options(openh264 PRIVATE /w)
else()
    target_compile_options(openh264 PRIVATE -w)
endif()

# Stands in for DOS and the PC hardware: the game's program without the game.
# The installer adds the converted code and the disc.
add_executable(runtime runtime/main.cpp runtime/canvas.cpp runtime/cheats.cpp runtime/crash.cpp runtime/divide.cpp runtime/dos.cpp runtime/draw.asm runtime/draw.cpp runtime/drivers.cpp runtime/enlarger.cpp
    runtime/files.cpp runtime/films.cpp runtime/game.cpp runtime/gpu.cpp runtime/input.cpp runtime/memory.cpp runtime/menu.cpp runtime/new_editor.cpp runtime/rays.cpp runtime/scene.asm runtime/scene.cpp runtime/scene_art.cpp runtime/scenery.cpp runtime/seasons.cpp runtime/snapshot.cpp runtime/sound.cpp runtime/sprites.cpp runtime/track.cpp
    runtime/upscale.cpp runtime/video.cpp runtime/window.cpp runtime/world.cpp runtime/font.asm)
target_include_directories(runtime PRIVATE include runtime ${sr_asm} third_party/stb third_party/barlow third_party/vulkan)
set_source_files_properties(runtime/font.asm PROPERTIES
    OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/barlow/BarlowCondensed-SemiBold.ttf")
if(NOT WIN32)
    target_link_libraries(runtime PRIVATE ${sdl})
else()
    target_sources(runtime PRIVATE runtime/stretch.cpp)
    target_include_directories(runtime SYSTEM PRIVATE third_party/fidelityfx/upscalers/include third_party/fidelityfx/api/include)
endif()
include(cmake/Dlss.cmake)
target_link_libraries(runtime PRIVATE guest_code openh264)
target_compile_features(runtime PRIVATE cxx_std_17)
# Not for the whole target: Visual Studio hands a space in it to NASM unquoted.
set_source_files_properties(runtime/crash.cpp launcher/main.cpp PROPERTIES COMPILE_DEFINITIONS "F1_VERSION=\"${F1_VERSION}\"")
if(MSVC)
    target_compile_definitions(runtime PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(runtime PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
else()
    target_compile_options(runtime PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-pie;-Wall;-Wextra>)
    if(NOT MINGW)
        target_link_options(runtime PRIVATE -static-libgcc -static-libstdc++) # it also runs on other computers
    endif()
endif()

# Changes the data and pictures of an installed game.
add_library(editor STATIC editor/backgrounds.cpp editor/editor.cpp editor/game_files.cpp editor/graphics.cpp editor/liveries.cpp editor/large_pictures.cpp editor/picture.cpp)
target_include_directories(editor PUBLIC include editor PRIVATE third_party/stb)
target_compile_features(editor PUBLIC cxx_std_17)
if(MSVC)
    target_compile_definitions(editor PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(editor PRIVATE /utf-8)
else()
    target_compile_options(editor PRIVATE -Wall -Wextra)
endif()

include(launcher/launcher.cmake)

# The game itself, for development; players use the launcher. The disc image
# is the user's own copy; it and everything generated from it stay in the
# build directory.
set(F1_ISO "" CACHE FILEPATH "Path to the ISO or CUE file of the game, to build it without the launcher")
if(F1_ISO)
    get_filename_component(iso "${F1_ISO}" ABSOLUTE)
    if(NOT EXISTS "${iso}")
        message(FATAL_ERROR "There is no ${iso}")
    endif()
    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    set(game "${CMAKE_CURRENT_BINARY_DIR}/$<$<BOOL:${multi_config}>:$<CONFIG>/>f1${CMAKE_EXECUTABLE_SUFFIX}")
    add_custom_command(OUTPUT "${game}" COMMAND convert-game "${iso}" "$<TARGET_FILE:runtime>" "${game}"
        DEPENDS convert-game runtime "${iso}" COMMENT "Converting the game" VERBATIM)
    add_custom_target(game ALL DEPENDS "${game}")
endif()

if(BUILD_TESTING)
    foreach(test IN ITEMS le disc)
        add_executable(${test}-tests tests/test_${test}.cpp)
        target_link_libraries(${test}-tests PRIVATE recomp_le)
        add_test(NAME ${test}-tests COMMAND ${test}-tests)
    endforeach()

    add_executable(hints-tests tests/test_hints.cpp)
    target_link_libraries(hints-tests PRIVATE recomp_le)
    add_test(NAME hints-tests COMMAND hints-tests "${PROJECT_SOURCE_DIR}/hints")

    add_executable(memory-tests tests/test_memory.cpp runtime/memory.cpp)
    target_link_libraries(memory-tests PRIVATE guest_link)
    add_test(NAME memory-tests COMMAND memory-tests)

    # The runtime gets the game's memory, and only then finds that it has no game.
    add_test(NAME runtime-memory-tests COMMAND runtime)
    set_tests_properties(runtime-memory-tests PROPERTIES PASS_REGULAR_EXPRESSION "This program has no game inside")

    add_executable(upscale-tests tests/test_upscale.cpp runtime/upscale.cpp runtime/scenery.cpp runtime/sprites.cpp)
    target_include_directories(upscale-tests PRIVATE include runtime third_party/stb)
    target_compile_features(upscale-tests PRIVATE cxx_std_17)
    target_link_libraries(upscale-tests PRIVATE Threads::Threads)
    add_test(NAME upscale-tests COMMAND upscale-tests)

    add_executable(scenery-tests tests/test_scenery.cpp runtime/scenery.cpp)
    target_include_directories(scenery-tests PRIVATE include runtime third_party/stb)
    target_compile_features(scenery-tests PRIVATE cxx_std_17)
    add_test(NAME scenery-tests COMMAND scenery-tests)

    add_executable(editor-tests tests/test_editor.cpp)
    target_link_libraries(editor-tests PRIVATE editor)
    if(MSVC)
        target_compile_options(editor-tests PRIVATE /utf-8)
    endif()
    add_test(NAME editor-tests COMMAND editor-tests)

    add_executable(release-tests tests/test_release.cpp launcher/release.cpp)
    target_include_directories(release-tests PRIVATE launcher third_party/stb)
    target_compile_features(release-tests PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_definitions(release-tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    add_test(NAME release-tests COMMAND release-tests)

    add_executable(sprites-tests tests/test_sprites.cpp runtime/sprites.cpp)
    target_include_directories(sprites-tests PRIVATE runtime third_party/stb)
    target_link_libraries(sprites-tests PRIVATE editor)
    if (MSVC)
        target_compile_options(sprites-tests PRIVATE /utf-8)
        target_compile_definitions(sprites-tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    add_test(NAME sprites-tests COMMAND sprites-tests)

    add_executable(films-tests tests/test_films.cpp runtime/films.cpp)
    target_include_directories(films-tests PRIVATE runtime)
    target_compile_features(films-tests PRIVATE cxx_std_17)
    target_link_libraries(films-tests PRIVATE openh264)
    add_test(NAME films-tests COMMAND films-tests "${PROJECT_SOURCE_DIR}/tests/films")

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

    # Convert, assemble, place and run a small DOS program.
    set(fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture.exe")
    add_custom_command(OUTPUT "${fixture}" COMMAND make-sr-fixture "${fixture}"
        DEPENDS make-sr-fixture VERBATIM)
    set(hints "${PROJECT_SOURCE_DIR}/tests/sr_fixture")
    set(image "${CMAKE_CURRENT_BINARY_DIR}/fixture.image")
    add_custom_command(OUTPUT "${image}" COMMAND convert-game --image "${fixture}" "${hints}" "${image}"
        DEPENDS convert-game "${fixture}" "${hints}/global_aliases.sci" "${hints}/corrections.sci" VERBATIM)
    add_custom_target(fixture-image ALL DEPENDS "${image}")
    add_executable(sr-tests tests/test_sr.cpp)
    target_link_libraries(sr-tests PRIVATE guest_code)
    add_test(NAME sr-tests COMMAND sr-tests "${image}")

    add_executable(disc-source-tests tests/test_disc_source.cpp)
    target_link_libraries(disc-source-tests PRIVATE installer)
    if(MSVC)
        target_compile_options(disc-source-tests PRIVATE /utf-8)
    endif()
    add_test(NAME disc-source-tests COMMAND disc-source-tests)
endif()
