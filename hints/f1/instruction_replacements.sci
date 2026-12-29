loc_106F4,10,PUSH32 eax|mov r9d, 0x103|CALL x86_int|mov [loc_1B498C], eax|POP32 eax ; the year when the program starts: that of a new game
loc_10F75,3,mov r9d, 0x103|CALL x86_int|imul edx, [ebp-4], 0x1fc|mov [edx+loc_19A6C8+0x28], eax|mov eax, [ebp-4] ; the races of a new game are in its first year, or it runs the seasons since 1997
loc_1365E,2,repne a32 scasd
loc_150B3,4,mov bx, 0 ; selector
loc_15185,1,RET ; interrupt handlers are called as plain functions
loc_15189,4,mov bx, 0 ; selector
loc_151C3,4,mov bx, 0 ; selector
loc_151D6,1,RET ; interrupt handlers are called as plain functions
loc_2A242,3,repne a32 scasw
loc_40B56,3,repne a32 scasw
loc_498C1,3,repne a32 scasw
loc_4BCE0,3,repne a32 scasw
loc_55D80,5,mov eax, [loc_28014C]|mov r9d, 0x108|CALL x86_int|mov eax, loc_1821AB ; a saved game keeps the seasons before its first one
loc_5693C,3,mov eax, [ebp-0x28]|mov r9d, 0x109|CALL x86_int|mov eax, [ebp-0x28] ; and gets them back
loc_58EB8,4,cmp dword [ebp-0x58], 9 ; points for up to ten drivers
loc_58EEA,3,mov eax, [ebp-0x24]|imul eax, [eax*4+loc_18C280], 0x740|cmp dword [eax+loc_21188C], 0|jne loc_59005|mov eax, [ebp-0x24] ; but none for those who retired, who come last
loc_58F15,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58F41,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58F82,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58FB8,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58FEE,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_5BC0F,10,PUSH32 eax|mov r9d, 0x104|CALL x86_int|mov [loc_1B498C], eax|POP32 eax ; a new game: its first year
loc_5EE31,3,repne a32 scasw
loc_62EF2,3,repne a32 scasw
loc_6680F,3,repne a32 scasw
loc_7250C,3,repne a32 scasw
loc_9BDF1,7,cmp dword [eax+loc_2118B0], 10 ; the drivers' bonus for points: for as many places
loc_9BE04,7,PUSH32 ecx|mov ecx, [eax+loc_21188C]|or ecx, [eax+loc_211AD8]|POP32 ecx ; and not for those who retired
loc_9BE3C,7,PUSH32 ecx|mov ecx, eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|imul eax, ecx|POP32 ecx ; points of a place
loc_9BE75,6,mov r9d, 0x10A|CALL x86_int ; points of a place
loc_9BE85,7,cmp dword [eax+loc_2118B0], 10 ; the same for the second driver
loc_9BE95,7,PUSH32 ecx|mov ecx, [eax+loc_21188C]|or ecx, [eax+loc_211AD8]|POP32 ecx ; and not for those who retired
loc_9BEC7,7,PUSH32 ecx|mov ecx, eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|imul eax, ecx|POP32 ecx ; points of a place
loc_9BEFD,6,mov r9d, 0x10A|CALL x86_int ; points of a place
loc_9E454,5,PUSH32 ecx|mov ecx, eax|mov r9d, 0x103|CALL x86_int|lea eax, [eax+ecx-1]|POP32 ecx ; the last year of a new game, after so many seasons
loc_EC6DB,5,mov eax, loc_185E4B|mov r9d, 0x107|CALL x86_int ; the text names the season before the first one
loc_ECB72,1,PUSH32 eax|mov eax, [ebp-8]|imul edx, [eax+0x40], 0x4bc|mov eax, loc_21ED4C|add eax, edx|add eax, 4|PUSH32 eax ; "%s have a fuel contract with %s." lacked the team
loc_ECB82,3,add r11d, 16 ; and the team
loc_F35F3,3,add r11d, 12 ; news: keep the name of the town, which the next line of the text needs
loc_F3607,3,add r11d, 12 ; news: the name of the town as well
loc_F4604,3,add r11d, 12 ; news: keep the name of the town, which the next line of the text needs
loc_F4618,3,add r11d, 12 ; news: the name of the town as well
loc_F7D8B,7,PUSH32 eax|mov r9d, 0x105|CALL x86_int|cmp [ebp-8], eax|POP32 eax ; statistics: which of the two files has a season
loc_F7DC0,3,test eax, eax|mov eax, [ebp-0x14]|jnz history_1|mov edx, [ebp-8]|mov [eax], edx|mov dword [eax+4], 0|mov dword [eax+0xc40], 0|mov dword [eax+0x2e04], 0|history_1: ; the file ends without that season: show an empty one
loc_F7E0B,3,test eax, eax|mov eax, [ebp-0x14]|jnz history_2|mov edx, [ebp-8]|mov [eax], edx|mov dword [eax+4], 0|mov dword [eax+0xc40], 0|mov dword [eax+0x2e04], 0|history_2: ; the same for the other file
loc_F96FF,10,PUSH32 eax|mov r9d, 0x106|CALL x86_int|cmp [loc_18FED0], eax|POP32 eax ; statistics: the first season
loc_F9861,10,PUSH32 eax|mov r9d, 0x106|CALL x86_int|cmp [loc_18FED0], eax|POP32 eax ; statistics: the first season
loc_1058DD,3,repne a32 scasw
loc_13471C,2,fpatan
loc_1376BF,2,ftst
loc_13770D,2,fprem
loc_13771C,2,ftst
loc_1398A6,1,movzx r8d, dx|shl r8d, 4|add eax, r8d|movzx r8d, cx|shl r8d, 4|add ebx, r8d|PUSH32 esi ; far copy: DOS memory selectors are its segments, flat ones are 0
loc_13A624,1,movzx r9d, byte [r11d+4]|jmp x86_int ; Miles: run the interrupt whose number is on the stack
loc_13A6D6,3,movzx eax, ax|shl eax, 4|add eax, [ebp+12] ; Miles: read through a DOS memory selector
loc_13A6E8,3,movzx eax, ax|shl eax, 4|add eax, [ebp+12] ; Miles: read through a DOS memory selector
loc_13A6FB,3,movzx eax, ax|shl eax, 4|add eax, [ebp+12] ; Miles: read through a DOS memory selector
loc_13A70D,3,movzx edx, ax|shl edx, 4|add edx, [ebp+12] ; Miles: write through a DOS memory selector
loc_13A722,3,movzx edx, ax|shl edx, 4|add edx, [ebp+12] ; Miles: write through a DOS memory selector
loc_13A739,3,movzx edx, ax|shl edx, 4|add edx, [ebp+12] ; Miles: write through a DOS memory selector
loc_13A75A,2,movzx eax, ax|shl eax, 4|add esi, eax|mov eax, ecx ; Miles: copy from DOS memory
loc_13A785,2,movzx eax, ax|shl eax, 4|add edi, eax|mov eax, ecx ; Miles: copy to DOS memory
loc_13A8F2,2,a32 jecxz loc_13A8FF
loc_13A8FD,2,db 0xeb, 2 ; skip the next two bytes
loc_13A927,2,a32 jecxz loc_13A934
loc_13A932,2,db 0xeb, 2 ; skip the next two bytes
loc_13AC1D,2,fprem
loc_13CE2F,1,mov dword [loc_2C2BEC], 1000|RET ; delay() counted DOS calls per second; one per millisecond now
loc_13CE83,2,mov r9d, 0x100|CALL x86_int ; delay(): start waiting eax milliseconds
loc_13CE89,2,nop
loc_13CE8B,2,mov r9d, 0x101|CALL x86_int ; delay(): still waiting?
loc_13CE8D,2,test eax, eax
loc_13CE8F,1,nop
loc_13D21B,3,mov eax, 0xffffffff
loc_13D432,3,mov eax, 0xffffffff
loc_13E4E2,10,mov [guest_int_number], esi ; int386x picks a stub by number
loc_13E506,1,lea r11d, [r11d+4]|mov r9d, [guest_int_number]|jmp x86_int
loc_13E554,15,and eax, 0xff|mov [guest_int_number], eax ; int386 picks a stub by number
loc_13E587,1,lea r11d, [r11d+4]|mov r9d, [guest_int_number]|jmp x86_int
loc_13EB00,1,RET ; interrupt handlers are called as plain functions
loc_13EB08,1,RET ; interrupt handlers are called as plain functions
loc_14AEE6,2,POPFW
loc_14B61B,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B61C,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B61D,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B63D,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B63E,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B63F,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B7C7,2,POPFW
loc_14B841,2,POPFW
loc_14B956,3,mov eax, 0xffffffff
loc_15066E,2,fldl2e
loc_15067A,2,f2xm1
loc_150680,2,fscale
loc_151041,3,mov ax, 3 ; report ring 3
loc_15104A,3,nop ; ring 0 only
loc_151054,3,nop ; ring 0 only
loc_151104,3,nop ; ring 0 only
loc_151107,3,nop ; ring 0 only
loc_15FFE8,2,cpuid
loc_15FFF4,2,cpuid
loc_161C77,2,fpatan
loc_162FB8,7,mov eax, [r11d+0x178]|mov edx, ebp|mov r9d, 0x102|CALL x86_int ; a 3D driver was loaded
loc_16510C,2,ftst
loc_165434,2,mov r8b, 10|div r8b|xchg al, ah
loc_165439,2,mov r8b, 10|div r8b|xchg al, ah
loc_165465,181,mov edi, powers_of_ten|RET|powers_of_ten:|dd 0x0, 0x0|dd 0x0, 0x1|dd 0x0, 0xa|dd 0x0, 0x64|dd 0x0, 0x3e8|dd 0x0, 0x2710|dd 0x0, 0x186a0|dd 0x0, 0xf4240|dd 0x0, 0x989680|dd 0x0, 0x5f5e100|dd 0x0, 0x3b9aca00|dd 0x2, 0x540be400|dd 0x17, 0x4876e800|dd 0xe8, 0xd4a51000|dd 0x918, 0x4e72a000|dd 0x5af3, 0x107a4000|dd 0x38d7e, 0xa4c68000|dd 0x2386f2, 0x6fc10000|dd 0x1634578, 0x5d8a0000|dd 0xde0b6b3, 0xa7640000|dd 0x8ac72304, 0x89e80000|dd 0xffffffff, 0xffffffff ; CALL used to find the table after it
