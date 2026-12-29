; Leads from converted code to draw_sprite in draw.cpp.

%include "x64inc.inc"

global guest_draw_normal
global guest_draw_coloured
global guest_draw_clipped
global guest_draw_solid
global guest_draw_ahead
global guest_draw_ready
global guest_draw_part

extern draw_sprite

%ifidn __OUTPUT_FORMAT__, elf64
section .note.GNU-stack noalloc noexec nowrite progbits
section .text align=16
%else
section .text code align=16
%endif

; In the place of the game's functions that draw images, see draw.cpp. They
; get their arguments in eax, edx and ebx, and change no register.
%macro DRAW 2
align 16
%1:
        mov r9d, %2
        jmp draw
%endmacro
        DRAW guest_draw_normal, 0
        DRAW guest_draw_coloured, 1
        DRAW guest_draw_clipped, 2
        DRAW guest_draw_solid, 3
        DRAW guest_draw_ahead, 4
        DRAW guest_draw_ready, 5
        DRAW guest_draw_part, 6
draw:
        PUSHFD
        PUSHAD
        cld
%ifidn __OUTPUT_FORMAT__, win64
        mov r8, [rsp+FIRST_PARAMETER_OFFSET]
        mov [r8], r11d
        mov ecx, eax
        mov r8d, ebx
%else
        mov r8, [rsp]
        mov [r8], r11d
        mov edi, eax
        mov esi, edx
        mov edx, ebx
        mov ecx, r9d
%endif
        call draw_sprite
%ifidn __OUTPUT_FORMAT__, win64
        mov r8, [rsp+FIRST_PARAMETER_OFFSET]
%else
        mov r8, [rsp]
%endif
        mov r11d, [r8]
        POPAD
        POPFD
        RET
