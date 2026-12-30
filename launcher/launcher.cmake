# The program that players use. It holds the installer and the runtime.
add_executable(launcher WIN32 launcher/main.cpp launcher/command_line.cpp launcher/download.cpp launcher/upscalers.cpp launcher/installation.cpp launcher/release.cpp launcher/update.cpp launcher/drawing.cpp launcher/editor_page.cpp runtime/canvas.cpp runtime/font.asm)
set_target_properties(launcher PROPERTIES OUTPUT_NAME f1-launcher)
target_compile_definitions(launcher PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:F1_VERSION=\"${F1_VERSION}\">" F1_NUMBER="${PROJECT_VERSION}"
    F1_HD_ITALIAN_URL="${F1_HD_ITALIAN_URL}" F1_HD_ENGLISH_URL="${F1_HD_ENGLISH_URL}" F1_FILMS_URL="${F1_FILMS_URL}" F1_RELEASES_URL="${F1_RELEASES_URL}")
target_include_directories(launcher PRIVATE launcher runtime third_party/stb third_party/barlow)
target_link_libraries(launcher PRIVATE installer editor)
if(WIN32)
    target_sources(launcher PRIVATE launcher/desktop_windows.cpp)
    target_link_libraries(launcher PRIVATE gdi32 ole32 shell32 user32 uuid winhttp)
else()
    target_sources(launcher PRIVATE launcher/desktop_linux.cpp)
    target_link_libraries(launcher PRIVATE ${sdl} ${CMAKE_DL_LIBS})
    target_link_options(launcher PRIVATE -static-libgcc -static-libstdc++) # it also runs on other computers
endif()
if(MSVC)
    target_compile_options(launcher PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
    target_compile_definitions(launcher PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_link_options(launcher PRIVATE /ENTRY:mainCRTStartup) # main, although it has a window
else()
    target_compile_options(launcher PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra>)
endif()

if(F1_DLSS)
    target_compile_definitions(launcher PRIVATE F1_DLSS)
endif()

# Our license and those of what the programs contain.
set(licenses "")
foreach(file IN ITEMS LICENSE third_party/sr/LICENSE third_party/sr/udis86-1.6/LICENSE third_party/nasm/LICENSE
        third_party/vulkan/LICENSE third_party/openh264/LICENSE third_party/fidelityfx/LICENSE third_party/barlow/OFL.txt LICENSE-EXCEPTION.md third_party/dlss/NOTICES.txt)
    file(READ "${PROJECT_SOURCE_DIR}/${file}" text)
    string(APPEND licenses "======== ${file} ========\n\n${text}\n\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/${file}")
endforeach()
if(F1_STATIC_SDL AND NOT WIN32)
    file(READ "${sdl2_SOURCE_DIR}/LICENSE.txt" text)
    string(APPEND licenses "======== SDL 2 ========\n\n${text}\n\n")
endif()
set(licenses_file "${CMAKE_CURRENT_BINARY_DIR}/LICENZE.txt")
file(CONFIGURE OUTPUT "${licenses_file}" CONTENT "@licenses@" @ONLY)

set(runtime_copy "${CMAKE_CURRENT_BINARY_DIR}/embedded-runtime")
add_custom_command(OUTPUT "${runtime_copy}" COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:runtime>" "${runtime_copy}"
    COMMAND "${CMAKE_COMMAND}" -E touch "${runtime_copy}" DEPENDS runtime VERBATIM)
embed_files(launcher launcher_files "runtime=${runtime_copy}" "licenses=${licenses_file}")
