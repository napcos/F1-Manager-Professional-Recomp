# convert_executable(<name> <exe> <hints-directory>)
# Runs SR on a DOS LE executable and assembles the result. Sets <name>_OBJECT
# in the caller's scope. All output stays in the build directory.
function(convert_executable name exe hints)
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/converted/${name}")
    file(GLOB hint_files CONFIGURE_DEPENDS "${hints}/*.sci" "${hints}/*.cfg")
    set(object "${dir}/${name}${CMAKE_CXX_OUTPUT_EXTENSION}")
    add_custom_command(OUTPUT "${object}"
        COMMAND "${CMAKE_COMMAND}" "-DSR=$<TARGET_FILE:sr>" "-DNEAR_JUMPS=$<TARGET_FILE:near-jumps>"
            "-DNASM=${CMAKE_ASM_NASM_COMPILER}" "-DFORMAT=${CMAKE_ASM_NASM_OBJECT_FORMAT}"
            "-DOBJCOPY=$<$<BOOL:${MINGW}>:${CMAKE_OBJCOPY}>"
            "-DINCLUDE=${PROJECT_SOURCE_DIR}/third_party/sr/x64-support"
            "-DMACROS=${PROJECT_SOURCE_DIR}/runtime/converted"
            "-DEXE=${exe}" "-DHINTS=${hints}" "-DDIR=${dir}" "-DOBJECT=${object}"
            -P "${PROJECT_SOURCE_DIR}/cmake/convert.cmake"
        DEPENDS sr near-jumps "${exe}" ${hint_files}
            "${PROJECT_SOURCE_DIR}/cmake/convert.cmake"
            "${PROJECT_SOURCE_DIR}/runtime/converted/misc.inc"
            "${PROJECT_SOURCE_DIR}/runtime/converted/macros.inc"
            "${PROJECT_SOURCE_DIR}/runtime/converted/extern.inc"
        COMMENT "Converting ${name}" VERBATIM)
    set(${name}_OBJECT "${object}" PARENT_SCOPE)
endfunction()
