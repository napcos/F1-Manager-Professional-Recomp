# Makes the programs of tools/CMakeLists.txt available as targets.
set(build_tools sr near-jumps attach-disc link-drivers make-sr-fixture)
if(NOT CMAKE_CROSSCOMPILING)
    add_subdirectory(tools)
    return()
endif()

include(ExternalProject)
set(tools_dir "${CMAKE_CURRENT_BINARY_DIR}/host-tools")
list(TRANSFORM build_tools PREPEND "${tools_dir}/" OUTPUT_VARIABLE tool_files)
ExternalProject_Add(host-tools
    SOURCE_DIR "${PROJECT_SOURCE_DIR}/tools"
    BINARY_DIR "${tools_dir}"
    CMAKE_GENERATOR "${CMAKE_GENERATOR}"
    CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${tools_dir}" # nothing is installed
    BUILD_ALWAYS ON
    BUILD_BYPRODUCTS ${tool_files}
    INSTALL_COMMAND "")
foreach(tool IN LISTS build_tools)
    add_executable(${tool} IMPORTED GLOBAL)
    set_target_properties(${tool} PROPERTIES IMPORTED_LOCATION "${tools_dir}/${tool}")
    add_dependencies(${tool} host-tools)
endforeach()
