; Leads from the converted triangle functions of the 3D library to record_triangle
; in scene.cpp, and then on into the function.

%include "x64inc.inc"

global guest_triangle

extern record_triangle
extern triangle_functions

%ifidn __OUTPUT_FORMAT__, elf64
section .note.GNU-stack noalloc noexec nowrite progbits
section .text align=16
%else
section .text code align=16
%endif

; Each of those functions begins with a jump to this, with its number in r9d.
; Their arguments are on the stack of the game: a description of the triangle's
; kind, then its three corners. What the jump took the place of is the same in
; all of them, see scene.cpp, and done here at the end.
align 16
guest_triangle:
        PUSHFD
        PUSHAD
        cld
        push r9
        sub rsp, 8 + 32 ; room that Windows wants for the four arguments
%ifidn __OUTPUT_FORMAT__, win64
        mov ecx, r9d
        lea edx, [r11d+36+4]
        mov r8, [rsp+48+FIRST_PARAMETER_OFFSET]
        mov [r8], r11d
%else
        mov edi, r9d
        lea esi, [r11d+36+4]
        mov r8, [rsp+48]
        mov [r8], r11d
%endif
        call record_triangle
        add rsp, 8 + 32
        pop r9
%ifidn __OUTPUT_FORMAT__, win64
        mov r8, [rsp+FIRST_PARAMETER_OFFSET]
%else
        mov r8, [rsp]
%endif
        mov r11d, [r8]
        POPAD
        POPFD
        lea r11d, [r11d-4]
        mov [r11d], ebp
        mov ebp, r11d
        lea r11d, [r11d-12]
        mov [r11d], esi
        mov [r11d+4], edi
        mov [r11d+8], ebx
        mov r10d, triangle_functions
        mov r10d, [r10+4*r9]
        jmp r10
