# embed_files(<target> <symbol> <name>=<path>...)
# Makes files a part of a target, as the table <symbol> of EmbeddedFile (see
# installer/payload.hpp). Files that are built need a rule of their own.
function(embed_files target symbol)
    set(source "${CMAKE_CURRENT_BINARY_DIR}/${symbol}.asm")
    set(table "")
    set(contents "")
    set(paths "")
    set(number 0)
    foreach(file IN LISTS ARGN)
        string(FIND "${file}" "=" at)
        string(SUBSTRING "${file}" 0 ${at} name)
        math(EXPR at "${at} + 1")
        string(SUBSTRING "${file}" ${at} -1 path)
        list(APPEND paths "${path}")
        string(APPEND table "    dq name_${number}, file_${number}, file_${number}_end - file_${number}\n")
        string(APPEND contents "name_${number}: db `${name}`, 0\nalign 16\nfile_${number}: incbin \"${path}\"\nfile_${number}_end:\n")
        math(EXPR number "${number} + 1")
    endforeach()
    file(CONFIGURE OUTPUT "${source}" CONTENT
"; Made by cmake/EmbedFiles.cmake.
global ${symbol}
%ifidn __OUTPUT_FORMAT__, elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
section .data
align 8
${symbol}:
${table}    dq 0, 0, 0
${contents}")
    set_source_files_properties("${source}" PROPERTIES OBJECT_DEPENDS "${paths}")
    target_sources(${target} PRIVATE "${source}")
endfunction()
