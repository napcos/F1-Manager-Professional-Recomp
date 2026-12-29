# Turns a disc into a game: the launcher and convert-game are made of this.
# Also used by tools/CMakeLists.txt, which can be a project of its own.
get_filename_component(root "${CMAKE_CURRENT_SOURCE_DIR}" DIRECTORY)
include("${root}/cmake/EmbedFiles.cmake")

# SR and NASM are programs. Here they are functions, see tools.hpp.
file(GLOB sr_sources CONFIGURE_DEPENDS ${root}/third_party/sr/*.c
    ${root}/third_party/sr/udis86-1.6/libudis86/*.c)
add_library(sr STATIC ${sr_sources} ${root}/third_party/sr/container_helpers.cpp)
target_include_directories(sr PRIVATE ${root}/third_party/sr/udis86-1.6)
target_compile_definitions(sr PRIVATE OUTPUT_TYPE=OUT_X64 main=sr_main)
target_compile_features(sr PRIVATE cxx_std_20)

set(nasm ${root}/third_party/nasm)
file(GLOB nasm_sources CONFIGURE_DEPENDS ${nasm}/asm/*.c ${nasm}/common/*.c ${nasm}/macros/*.c
    ${nasm}/nasmlib/*.c ${nasm}/output/*.c ${nasm}/stdlib/*.c ${nasm}/x86/*.c)
add_library(nasm STATIC ${nasm_sources})
target_include_directories(nasm PRIVATE ${nasm} ${nasm}/include ${nasm}/x86 ${nasm}/asm ${nasm}/output)
target_compile_definitions(nasm PRIVATE OF_ONLY OF_ELF64 OF_DEFAULT=of_elf64 main=nasm_main)

if(MSVC)
    foreach(library IN ITEMS sr nasm)
        target_compile_definitions(${library} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
        target_compile_options(${library} PRIVATE /w)
    endforeach()
else()
    target_compile_definitions(nasm PRIVATE HAVE_CONFIG_H)
    target_compile_options(sr PRIVATE -w)
    target_compile_options(nasm PRIVATE -w)
endif()

find_package(Threads REQUIRED)
add_library(installer STATIC convert.cpp corrections.cpp disc_source.cpp edition.cpp install.cpp link.cpp link_drivers.cpp near_jumps.cpp payload.cpp tools.cpp
    ${root}/src/le.cpp ${root}/src/fixups.cpp ${root}/src/sha256.cpp)
target_include_directories(installer PUBLIC . ${root}/include)
target_compile_features(installer PUBLIC cxx_std_17)
target_link_libraries(installer PRIVATE sr nasm PUBLIC Threads::Threads)
if(MSVC)
    target_compile_options(installer PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
    target_compile_definitions(installer PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(installer PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra>)
endif()

set(files "")
foreach(program IN ITEMS f1 f1-english drivers)
    file(GLOB hints CONFIGURE_DEPENDS ${root}/hints/${program}/*.sci ${root}/hints/${program}/*.cfg)
    foreach(file IN LISTS hints)
        get_filename_component(name "${file}" NAME)
        list(APPEND files "hints/${program}/${name}=${file}")
    endforeach()
endforeach()
file(GLOB includes CONFIGURE_DEPENDS ${root}/third_party/sr/x64-support/*.inc ${root}/runtime/converted/*.inc)
foreach(file IN LISTS includes)
    get_filename_component(name "${file}" NAME)
    list(APPEND files "include/${name}=${file}")
endforeach()
embed_files(installer installer_files ${files})
