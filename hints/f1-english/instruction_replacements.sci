loc_105DC,10,PUSH32 eax|mov r9d, 0x103|CALL x86_int|mov [loc_1B401C], eax|POP32 eax ; the year when the program starts: that of a new game
loc_10E5D,3,mov r9d, 0x103|CALL x86_int|imul edx, [ebp-4], 0x1fc|mov [edx+loc_199D58+0x28], eax|mov eax, [ebp-4] ; the races of a new game are in its first year, or it runs the seasons since 1997
loc_134E5,2,repne a32 scasd
loc_14F24,4,mov bx, 0 ; selector
loc_14FF6,1,RET ; interrupt handlers are called as plain functions
loc_14FFA,4,mov bx, 0 ; selector
loc_15034,4,mov bx, 0 ; selector
loc_15047,1,RET ; interrupt handlers are called as plain functions
loc_2A069,3,repne a32 scasw
loc_40968,3,repne a32 scasw
loc_496D3,3,repne a32 scasw
loc_4BAF2,3,repne a32 scasw
loc_55B92,5,mov eax, [loc_27F7DC]|mov r9d, 0x108|CALL x86_int|mov eax, loc_1820E7 ; a saved game keeps the seasons before its first one
loc_5674E,3,mov eax, [ebp-0x28]|mov r9d, 0x109|CALL x86_int|mov eax, [ebp-0x28] ; and gets them back
loc_58CCA,4,cmp dword [ebp-0x58], 9 ; points for up to ten drivers
loc_58CFC,3,mov eax, [ebp-0x24]|imul eax, [eax*4+loc_18B90C], 0x740|cmp dword [eax+loc_210F1C], 0|jne loc_58E17|mov eax, [ebp-0x24] ; but none for those who retired, who come last
loc_58D27,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58D53,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58D94,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58DCA,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58E00,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_5BA21,10,PUSH32 eax|mov r9d, 0x104|CALL x86_int|mov [loc_1B401C], eax|POP32 eax ; a new game: its first year
loc_5EC43,3,repne a32 scasw
loc_62D04,3,repne a32 scasw
loc_66621,3,repne a32 scasw
loc_7231E,3,repne a32 scasw
loc_9BC03,7,cmp dword [eax+loc_210F40], 10 ; the drivers' bonus for points: for as many places
loc_9BC16,7,PUSH32 ecx|mov ecx, [eax+loc_210F1C]|or ecx, [eax+loc_211168]|POP32 ecx ; and not for those who retired
loc_9BC4E,7,PUSH32 ecx|mov ecx, eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|imul eax, ecx|POP32 ecx ; points of a place
loc_9BC87,6,mov r9d, 0x10A|CALL x86_int ; points of a place
loc_9BC97,7,cmp dword [eax+loc_210F40], 10 ; the same for the second driver
loc_9BCA7,7,PUSH32 ecx|mov ecx, [eax+loc_210F1C]|or ecx, [eax+loc_211168]|POP32 ecx ; and not for those who retired
loc_9BCD9,7,PUSH32 ecx|mov ecx, eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|imul eax, ecx|POP32 ecx ; points of a place
loc_9BD0F,6,mov r9d, 0x10A|CALL x86_int ; points of a place
loc_9E266,5,PUSH32 ecx|mov ecx, eax|mov r9d, 0x103|CALL x86_int|lea eax, [eax+ecx-1]|POP32 ecx ; the last year of a new game, after so many seasons
loc_EC4ED,5,mov eax, loc_185A08|mov r9d, 0x107|CALL x86_int ; the text names the season before the first one
loc_EC984,1,PUSH32 eax|mov eax, [ebp-8]|imul edx, [eax+0x40], 0x4bc|mov eax, loc_21E3DC|add eax, edx|add eax, 4|PUSH32 eax ; "%s have a fuel contract with %s." lacked the team
loc_EC994,3,add r11d, 16 ; and the team
loc_F3405,3,add r11d, 12 ; news: keep the name of the town, which the next line of the text needs
loc_F3419,3,add r11d, 12 ; news: the name of the town as well
loc_F4416,3,add r11d, 12 ; news: keep the name of the town, which the next line of the text needs
loc_F442A,3,add r11d, 12 ; news: the name of the town as well
loc_F7B9D,7,PUSH32 eax|mov r9d, 0x105|CALL x86_int|cmp [ebp-8], eax|POP32 eax ; statistics: which of the two files has a season
loc_F7BD2,3,test eax, eax|mov eax, [ebp-0x14]|jnz history_1|mov edx, [ebp-8]|mov [eax], edx|mov dword [eax+4], 0|mov dword [eax+0xc40], 0|mov dword [eax+0x2e04], 0|history_1: ; the file ends without that season: show an empty one
loc_F7C1D,3,test eax, eax|mov eax, [ebp-0x14]|jnz history_2|mov edx, [ebp-8]|mov [eax], edx|mov dword [eax+4], 0|mov dword [eax+0xc40], 0|mov dword [eax+0x2e04], 0|history_2: ; the same for the other file
loc_F9511,10,PUSH32 eax|mov r9d, 0x106|CALL x86_int|cmp [loc_18F55C], eax|POP32 eax ; statistics: the first season
loc_F9673,10,PUSH32 eax|mov r9d, 0x106|CALL x86_int|cmp [loc_18F55C], eax|POP32 eax ; statistics: the first season
loc_1056EF,3,repne a32 scasw
loc_13452C,2,fpatan
loc_1374CF,2,ftst
loc_13751D,2,fprem
loc_13752C,2,ftst
loc_1396B6,1,movzx r8d, dx|shl r8d, 4|add eax, r8d|movzx r8d, cx|shl r8d, 4|add ebx, r8d|PUSH32 esi ; far copy: DOS memory selectors are its segments, flat ones are 0
loc_13A434,1,movzx r9d, byte [r11d+4]|jmp x86_int ; Miles: run the interrupt whose number is on the stack
loc_13A4E6,3,movzx eax, ax|shl eax, 4|add eax, [ebp+12] ; Miles: read through a DOS memory selector
loc_13A4F8,3,movzx eax, ax|shl eax, 4|add eax, [ebp+12] ; Miles: read through a DOS memory selector
loc_13A50B,3,movzx eax, ax|shl eax, 4|add eax, [ebp+12] ; Miles: read through a DOS memory selector
loc_13A51D,3,movzx edx, ax|shl edx, 4|add edx, [ebp+12] ; Miles: write through a DOS memory selector
loc_13A532,3,movzx edx, ax|shl edx, 4|add edx, [ebp+12] ; Miles: write through a DOS memory selector
loc_13A549,3,movzx edx, ax|shl edx, 4|add edx, [ebp+12] ; Miles: write through a DOS memory selector
loc_13A56A,2,movzx eax, ax|shl eax, 4|add esi, eax|mov eax, ecx ; Miles: copy from DOS memory
loc_13A595,2,movzx eax, ax|shl eax, 4|add edi, eax|mov eax, ecx ; Miles: copy to DOS memory
loc_13A702,2,a32 jecxz loc_13A70F
loc_13A70D,2,db 0xeb, 2 ; skip the next two bytes
loc_13A737,2,a32 jecxz loc_13A744
loc_13A742,2,db 0xeb, 2 ; skip the next two bytes
loc_13AA2D,2,fprem
loc_13CC3F,1,mov dword [loc_2C227C], 1000|RET ; delay() counted DOS calls per second; one per millisecond now
loc_13CC93,2,mov r9d, 0x100|CALL x86_int ; delay(): start waiting eax milliseconds
loc_13CC99,2,nop
loc_13CC9B,2,mov r9d, 0x101|CALL x86_int ; delay(): still waiting?
loc_13CC9D,2,test eax, eax
loc_13CC9F,1,nop
loc_13D02B,3,mov eax, 0xffffffff
loc_13D242,3,mov eax, 0xffffffff
loc_13E2F2,10,mov [guest_int_number], esi ; int386x picks a stub by number
loc_13E316,1,lea r11d, [r11d+4]|mov r9d, [guest_int_number]|jmp x86_int
loc_13E364,15,and eax, 0xff|mov [guest_int_number], eax ; int386 picks a stub by number
loc_13E397,1,lea r11d, [r11d+4]|mov r9d, [guest_int_number]|jmp x86_int
loc_13E910,1,RET ; interrupt handlers are called as plain functions
loc_13E918,1,RET ; interrupt handlers are called as plain functions
loc_14ACF6,2,POPFW
loc_14B42B,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B42C,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B42D,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B44D,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B44E,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B44F,1,PUSH32 eax|a32 lodsb|CALL x86_out_dx_al|POP32 eax
loc_14B5D7,2,POPFW
loc_14B651,2,POPFW
loc_14B766,3,mov eax, 0xffffffff
loc_15047E,2,fldl2e
loc_15048A,2,f2xm1
loc_150490,2,fscale
loc_150E51,3,mov ax, 3 ; report ring 3
loc_150E5A,3,nop ; ring 0 only
loc_150E64,3,nop ; ring 0 only
loc_150F14,3,nop ; ring 0 only
loc_150F17,3,nop ; ring 0 only
loc_15FDF8,2,cpuid
loc_15FE04,2,cpuid
loc_161A87,2,fpatan
loc_162DC8,7,mov eax, [r11d+0x178]|mov edx, ebp|mov r9d, 0x102|CALL x86_int ; a 3D driver was loaded
loc_164F1C,2,ftst
loc_165244,2,mov r8b, 10|div r8b|xchg al, ah
loc_165249,2,mov r8b, 10|div r8b|xchg al, ah
loc_165275,181,mov edi, powers_of_ten|RET|powers_of_ten:|dd 0x0, 0x0|dd 0x0, 0x1|dd 0x0, 0xa|dd 0x0, 0x64|dd 0x0, 0x3e8|dd 0x0, 0x2710|dd 0x0, 0x186a0|dd 0x0, 0xf4240|dd 0x0, 0x989680|dd 0x0, 0x5f5e100|dd 0x0, 0x3b9aca00|dd 0x2, 0x540be400|dd 0x17, 0x4876e800|dd 0xe8, 0xd4a51000|dd 0x918, 0x4e72a000|dd 0x5af3, 0x107a4000|dd 0x38d7e, 0xa4c68000|dd 0x2386f2, 0x6fc10000|dd 0x1634578, 0x5d8a0000|dd 0xde0b6b3, 0xa7640000|dd 0x8ac72304, 0x89e80000|dd 0xffffffff, 0xffffffff ; CALL used to find the table after it
