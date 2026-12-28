# windows_details(<target> <description> <file name>)
# What Windows shows under Properties > Details, and a manifest that says the
# program needs no administrator rights.
if(WIN32)
    enable_language(RC)
endif()
function(windows_details target description file_name)
    set(manifest "${PROJECT_SOURCE_DIR}/cmake/windows.manifest")
    set(manifest_line "")
    if(MSVC)
        target_sources(${target} PRIVATE "${manifest}") # the linker merges it with its own
    else()
        set(manifest_line "1 24 \"${manifest}\"") # 24: RT_MANIFEST
    endif()
    set(numbers "${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0")
    set(source "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
    configure_file("${PROJECT_SOURCE_DIR}/cmake/windows.rc.in" "${source}" @ONLY)
    set_source_files_properties("${source}" PROPERTIES OBJECT_DEPENDS "${manifest}")
    target_sources(${target} PRIVATE "${source}")
endfunction()
