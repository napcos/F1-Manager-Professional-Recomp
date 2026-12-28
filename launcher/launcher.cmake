# The program that players use. It holds the installer and the runtime.
add_executable(launcher WIN32 launcher/main.cpp runtime/canvas.cpp runtime/font.asm)
set_target_properties(launcher PROPERTIES OUTPUT_NAME f1-launcher)
target_include_directories(launcher PRIVATE launcher runtime third_party/stb third_party/barlow)
target_link_libraries(launcher PRIVATE installer)
if(WIN32)
    target_sources(launcher PRIVATE launcher/desktop_windows.cpp)
    target_link_libraries(launcher PRIVATE gdi32 ole32 shell32 user32 uuid)
else()
    target_sources(launcher PRIVATE launcher/desktop_linux.cpp)
    target_link_libraries(launcher PRIVATE SDL2::SDL2)
    target_link_options(launcher PRIVATE -static-libgcc -static-libstdc++) # it also runs on other computers
endif()
if(MSVC)
    target_compile_options(launcher PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
    target_compile_definitions(launcher PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_link_options(launcher PRIVATE /ENTRY:mainCRTStartup) # main, although it has a window
else()
    target_compile_options(launcher PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra>)
endif()

# Our license, once there is one, and those of what the programs contain.
set(licenses "")
foreach(file IN ITEMS LICENSE third_party/sr/LICENSE third_party/sr/udis86-1.6/LICENSE third_party/nasm/LICENSE
        third_party/vulkan/LICENSE third_party/barlow/OFL.txt)
    if(EXISTS "${PROJECT_SOURCE_DIR}/${file}")
        file(READ "${PROJECT_SOURCE_DIR}/${file}" text)
        string(APPEND licenses "======== ${file} ========\n\n${text}\n\n")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/${file}")
    endif()
endforeach()
set(licenses_file "${CMAKE_CURRENT_BINARY_DIR}/LICENZE.txt")
file(CONFIGURE OUTPUT "${licenses_file}" CONTENT "@licenses@" @ONLY)

set(runtime_copy "${CMAKE_CURRENT_BINARY_DIR}/embedded-runtime")
add_custom_command(OUTPUT "${runtime_copy}" COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:runtime>" "${runtime_copy}"
    COMMAND "${CMAKE_COMMAND}" -E touch "${runtime_copy}" DEPENDS runtime VERBATIM)
embed_files(launcher launcher_files "runtime=${runtime_copy}" "licenses=${licenses_file}")
