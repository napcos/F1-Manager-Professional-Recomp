# Script behind convert_executable(). SR reads its hints from, and writes its
# output to, the current directory.
file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}/sr")
file(GLOB hints "${HINTS}/*.sci" "${HINTS}/*.cfg")
file(COPY ${hints} DESTINATION "${DIR}/sr")

execute_process(COMMAND "${SR}" "${EXE}" program.asm WORKING_DIRECTORY "${DIR}/sr"
    RESULT_VARIABLE result OUTPUT_FILE "${DIR}/sr.out" ERROR_VARIABLE log)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "SR failed (${result}):\n${log}")
endif()

file(GLOB segments RELATIVE "${DIR}/sr" "${DIR}/sr/*.inc")
foreach(segment IN LISTS segments)
    execute_process(COMMAND "${NEAR_JUMPS}" "${DIR}/sr/${segment}" "${DIR}/${segment}" RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "near-jumps failed on ${segment}")
    endif()
endforeach()
# The original keeps some variables among its code, so the code is writable.
# Microsoft's linker gets the same through /SECTION, MinGW's through objcopy.
file(READ "${DIR}/sr/program.asm" program)
string(REPLACE "alloc exec nowrite" "alloc exec write" program "${program}")
file(WRITE "${DIR}/program.asm" "${program}")

execute_process(COMMAND "${NASM}" -f${FORMAT} -O1 -w+orphan-labels -w-number-overflow
        "-I${INCLUDE}/" "-I${MACROS}/" program.asm -o "${OBJECT}"
    WORKING_DIRECTORY "${DIR}" RESULT_VARIABLE result ERROR_VARIABLE log)
if(NOT result EQUAL 0)
    string(SUBSTRING "${log}" 0 4000 log)
    message(FATAL_ERROR "nasm failed (${result}):\n${log}")
endif()
if(OBJCOPY)
    execute_process(COMMAND "${OBJCOPY}" --set-section-flags cseg01=alloc,load,code,data
            --set-section-flags cseg02=alloc,load,code,data "${OBJECT}"
        RESULT_VARIABLE result ERROR_VARIABLE log)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "objcopy failed (${result}):\n${log}")
    endif()
endif()
file(REMOVE_RECURSE "${DIR}/sr")
