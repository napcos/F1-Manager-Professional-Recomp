; Enters converted code from C++. SR keeps the guest stack pointer in r11d and
; expects a host pointer to it at a fixed place on the host stack.

%include "x64inc.inc"

global guest_call
global SR_CheckTimer
global guest_int_number

%ifidn __OUTPUT_FORMAT__, elf64
section .note.GNU-stack noalloc noexec nowrite progbits
section .text progbits alloc exec nowrite align=16
%else
section .text code align=16
%endif

; std::uint32_t guest_call(GuestStack* stack, std::uint32_t target,
;                          std::uint32_t eax, std::uint32_t edx)
align 16
guest_call:
%ifidn __OUTPUT_FORMAT__, win64
        mov [rsp+8], rcx ; host pointer to the guest stack pointer
        SECTION_PROLOG
        mov r11d, [rcx]
        mov r10d, edx
        mov eax, r8d
        mov edx, r9d
%else
        push rbp
        push rbx
        push r12
        push r13
        push r14
        push r15
        push rdi ; host pointer to the guest stack pointer
        mov r11d, [rdi]
        mov r10d, esi
        mov eax, edx
        mov edx, ecx
%endif
        cld
        CALL r10
%ifidn __OUTPUT_FORMAT__, win64
        mov r8, [rsp+FIRST_PARAMETER_OFFSET]
        mov [r8], r11d
        SECTION_EPILOG
%else
        pop rdi
        mov [rdi], r11d
        pop r15
        pop r14
        pop r13
        pop r12
        pop rbx
        pop rbp
        ret
%endif

; Converted code calls this before backward jumps. Nothing is scheduled yet.
align 16
SR_CheckTimer:
        ret

%ifidn __OUTPUT_FORMAT__, elf64
section .bss nobits alloc noexec write align=4
%else
section .bss bss align=4
%endif
guest_int_number: resd 1

%ifidn __OUTPUT_FORMAT__, win64
section .text
section_end:

section .pdata rdata align=4
        P_UNWIND_INFO guest_call, section_end, x_guest_call
section .xdata rdata align=8
align 8
x_guest_call:
        X_UNWIND_INFO guest_call
%endif
