# Programs that run during the build. When the game is built for another
# system, the main project builds this directory as a project of its own, for
# the computer that does the build.
cmake_minimum_required(VERSION 3.20)
project(F1ManagerBuildTools LANGUAGES C CXX)
# Fixed, because newer compilers start with C++20, where u8string() is no longer
# a std::string.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
enable_language(ASM_NASM)

if(NOT TARGET installer)
    add_subdirectory(../installer installer)
endif()
add_executable(convert-game convert_game.cpp)
target_link_libraries(convert-game PRIVATE installer)
add_executable(make-sr-fixture ../tests/make_sr_fixture.cpp)
target_compile_features(make-sr-fixture PRIVATE cxx_std_17)
