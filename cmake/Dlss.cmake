# NVIDIA DLSS in the game, see runtime/enlarger_dlss.cpp. What this downloads is
# NVIDIA's and under its license, not part of this program, so it is only done
# when asked for: https://github.com/NVIDIA/DLSS/blob/v310.9.16/LICENSE.txt
option(F1_DLSS "Build the game with NVIDIA DLSS. By switching this on you accept NVIDIA's license for it" OFF)
if(F1_DLSS)
    if(MINGW)
        message(FATAL_ERROR "NVIDIA's library for Windows can only be linked by Visual Studio, not by MinGW. Build with Visual Studio, or without -DF1_DLSS=ON.")
    endif()
    set(dlss "${CMAKE_BINARY_DIR}/dlss-310.9.16")
    set(dlss_files
        include/nvsdk_ngx_vk.h 2d364ce7132881eb669e9498fd570d74cba563b1fbebc82c235f8e1ad2dd8b6d
        include/nvsdk_ngx_defs.h ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e
        include/nvsdk_ngx_defs_vk.h 0a24d0861ace7d6b9362a67b7f08bea1b33ea123c5ce730b19133de8a891d031
        include/nvsdk_ngx_params.h 943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc
        include/nvsdk_ngx_helpers_vk.h c192bff72138f12f770db48e12c1d8f712dfc81ea0e8e055ebb27d8dd1b31623)
    if(WIN32)
        set(dlss_library lib/Windows_x86_64/x64/nvsdk_ngx_s.lib)
        list(APPEND dlss_files ${dlss_library} 7b9a5239c1145af5f645ab472aa066f9ea79db36ac819562312aae69d65f3765)
    else()
        set(dlss_library lib/Linux_x86_64/libnvsdk_ngx.a)
        list(APPEND dlss_files ${dlss_library} d3c50bb0d9624fc35e502a8e929b8fc1e2b505017ebdb84c0d5b627e11a235df)
    endif()
    while(dlss_files)
        list(POP_FRONT dlss_files file hash)
        file(DOWNLOAD "https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/${file}" "${dlss}/${file}" EXPECTED_HASH SHA256=${hash} TLS_VERIFY ON)
    endwhile()
    target_sources(runtime PRIVATE runtime/enlarger_dlss.cpp)
    target_compile_definitions(runtime PRIVATE F1_DLSS)
    target_include_directories(runtime SYSTEM PRIVATE "${dlss}/include")
    target_link_libraries(runtime PRIVATE "${dlss}/${dlss_library}" ${CMAKE_DL_LIBS})
endif()
