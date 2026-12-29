# Sets "sdl" to the library to link for the window, input and sound on Linux.
option(F1_STATIC_SDL "Build SDL 2 into the programs, which then need no other package" OFF)
if(F1_STATIC_SDL)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(sdl2
        URL https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
        URL_HASH SHA256=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165)
    FetchContent_MakeAvailable(sdl2)
    set(sdl SDL2::SDL2-static)
else()
    find_package(SDL2 REQUIRED)
    set(sdl SDL2::SDL2)
endif()
