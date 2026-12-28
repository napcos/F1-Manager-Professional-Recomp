; Enters converted code from C++. SR keeps the guest stack pointer in r11d and
; expects a host pointer to it at a fixed place on the host stack.

%include "x64inc.inc"

global guest_call
global SR_CheckTimer
global guest_int_number
global interrupt_check_idle
global interrupt_check_pending
global guest_default_interrupt

extern interrupt_check
extern next_interrupt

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

; Converted code calls this before backward jumps. No register or flag may
; change, so the pointer itself says whether there is work.
align 16
SR_CheckTimer:
        jmp [interrupt_check]

align 16
interrupt_check_idle:
        ret

; Runs due interrupt handlers as plain functions on the guest stack.
align 16
interrupt_check_pending:
        mov qword [interrupt_check], interrupt_check_idle
        pop r8
        PUSH32 r8d
        PUSHFD
        PUSHAD
        cld
        xor ecx, ecx
.next:
%ifidn __OUTPUT_FORMAT__, win64
        mov rdx, [rsp+FIRST_PARAMETER_OFFSET]
        mov [rdx], r11d
%else
        mov rsi, [rsp]
        mov [rsi], r11d
        mov edi, ecx
%endif
        call next_interrupt
%ifidn __OUTPUT_FORMAT__, win64
        mov r8, [rsp+FIRST_PARAMETER_OFFSET]
%else
        mov r8, [rsp]
%endif
        mov r11d, [r8]
        test rax, rax
        jz .done
        mov r10d, [rax]
        mov ebx, [rax+8]
        mov ecx, [rax+12]
        mov edx, [rax+16]
        mov esi, [rax+20]
        mov edi, [rax+24]
        mov eax, [rax+4]
        CALL r10
        cld
        mov ecx, 1
        jmp .next
.done:
        POPAD
        POPFD
        RET

; What interrupt vectors point to until the game sets them.
align 16
guest_default_interrupt:
        RET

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
