; Enters converted code from C++. SR keeps the guest stack pointer in r11d and
; expects a host pointer to it at a fixed place on the host stack.

%include "x64inc.inc"

global guest_call
global SR_CheckTimer
global guest_int_number
global interrupt_check_idle
global interrupt_check_pending
global guest_default_interrupt
global guest_call_return
global guest_interrupt_return
global guest_space
global guest_space_end
%ifidn __OUTPUT_FORMAT__, win64
global guest_low
global guest_low_end
%endif
global save_fpu
global load_fpu

; Addresses that the converted game and its memory have, as in game_image.hpp.
GAME_START equ 0x1010000
GAME_END equ 0x2000000 + (64 << 20)
; Where CMake puts the program on Windows, and the DOS memory in memory.cpp.
PROGRAM_START equ 0x70000
LOW_END equ 0xb0000
; Jumps to .return of the two functions below, only on Windows: see entries.hpp.
CALL_RETURN equ 0x12ef000
INTERRUPT_RETURN equ 0x12ef010

; Calls the game at r10. The return address stays on its stack while it runs.
%macro CALL_GAME 1
%ifidn __OUTPUT_FORMAT__, win64
        lea r11d, [r11d-4]
        mov dword [r11d], %1
        jmp r10
%else
        CALL r10
%endif
%endmacro

extern interrupt_check
extern next_interrupt

%ifidn __OUTPUT_FORMAT__, elf64
section .note.GNU-stack noalloc noexec nowrite progbits
; Saved games hold return addresses into this code. It has a section of its own,
; which CMake puts at a fixed address, so that saves outlive changes to the rest
; of the program.
section gentry progbits alloc exec nowrite align=16
%else
section .text code align=16
%endif

; The game needs memory at 80000h. Windows, or something that is added to every
; program, may put data of its own there before the program runs, so the
; program itself covers those addresses: nothing is loaded earlier. This is at
; the start of the code, the first section, after at most a few functions, and
; reaches past the end of that memory wherever it starts.
%ifidn __OUTPUT_FORMAT__, win64
%ifdef MINGW
section .init code align=16 ; what its linker puts first
%endif
guest_low: times LOW_END - PROGRAM_START db 0
guest_low_end:
section .text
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
        CALL_GAME CALL_RETURN
.return:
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
        CALL_GAME INTERRUPT_RETURN
.return:
        cld
        mov ecx, 1
        jmp .next
.done:
        POPAD
        POPFD
        RET

guest_call_return equ guest_call.return
guest_interrupt_return equ interrupt_check_pending.return

; What interrupt vectors point to until the game sets them.
align 16
guest_default_interrupt:
        RET

; void save_fpu(void* state), void load_fpu(const void* state): the x87 registers, 108 bytes
align 16
save_fpu:
%ifidn __OUTPUT_FORMAT__, win64
        fnsave [rcx]
        frstor [rcx]
%else
        fnsave [rdi]
        frstor [rdi]
%endif
        ret

align 16
load_fpu:
%ifidn __OUTPUT_FORMAT__, win64
        frstor [rcx]
%else
        frstor [rdi]
%endif
        ret

%ifidn __OUTPUT_FORMAT__, elf64
section .bss nobits alloc noexec write align=4
%else
section .bss bss align=4096
%endif
guest_int_number: resd 1

; Space at the addresses of the game. On Linux CMake puts this section exactly
; there. Windows refuses programs with gaps between sections, so there it is
; large enough to reach from the end of the program over all of them.
%ifidn __OUTPUT_FORMAT__, elf64
section gspace nobits alloc noexec write align=4096
guest_space: resb GAME_END - GAME_START
%else
alignb 4096
guest_space: resb GAME_END - PROGRAM_START
%endif
guest_space_end:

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
