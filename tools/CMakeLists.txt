# Programs that run during the build: SR, the static recompiler, and helpers.
# When the game is built for another system, the main project builds this
# directory as a project of its own, for the computer that does the build.
cmake_minimum_required(VERSION 3.20)
project(F1ManagerBuildTools LANGUAGES C CXX)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(root "${CMAKE_CURRENT_SOURCE_DIR}" DIRECTORY)
file(GLOB sr_sources CONFIGURE_DEPENDS ${root}/third_party/sr/*.c
    ${root}/third_party/sr/udis86-1.6/libudis86/*.c)
add_executable(sr ${sr_sources} ${root}/third_party/sr/container_helpers.cpp)
target_include_directories(sr PRIVATE ${root}/third_party/sr/udis86-1.6)
target_compile_definitions(sr PRIVATE OUTPUT_TYPE=OUT_X64)
target_compile_features(sr PRIVATE cxx_std_20)
if(MSVC)
    target_compile_definitions(sr PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sr PRIVATE /w)
else()
    target_compile_options(sr PRIVATE -w)
endif()

add_executable(near-jumps near_jumps.cpp)
add_executable(attach-disc attach_disc.cpp)
target_include_directories(attach-disc PRIVATE ${root}/include)
add_executable(link-drivers link_drivers.cpp)
add_executable(make-sr-fixture ${root}/tests/make_sr_fixture.cpp)
foreach(tool IN ITEMS near-jumps attach-disc link-drivers make-sr-fixture)
    target_compile_features(${tool} PRIVATE cxx_std_17)
endforeach()
