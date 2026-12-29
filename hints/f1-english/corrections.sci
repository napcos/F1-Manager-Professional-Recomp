loc_105DC,10,PUSH32 eax|mov r9d, 0x103|CALL x86_int|mov [loc_1B401C], eax|POP32 eax ; the year when the program starts: that of a new game
loc_10E5D,6,mov r9d, 0x103|CALL x86_int|imul edx, [ebp-4], 0x1fc|mov [edx+loc_199D58+0x28], eax|mov eax, [ebp-4]|inc dword [ebp-4] ; the races of a new game are in its first year, or it runs the seasons since 1997
loc_2CFCB,6,imul eax, [ebp-0x3c], 0x740|mov r8d, [eax+loc_210A90]|cmp r8d, [eax+loc_210F18] ; a car moved in the 3D view only once it had driven another whole metre, each at its own time
loc_2DCC2,6,ORIGINAL|fld dword [edx+loc_210A90]|fsub dword [edx+loc_210F18]|fabs|fld1|fcomi st0, st1|fcmovnbe st0, st1|fstp st1|fmulp st1, st0 ; its way back to the racing line, for each metre and not for each of those moves
loc_2DD2D,6,ORIGINAL|fld dword [edx+loc_210A90]|fsub dword [edx+loc_210F18]|fabs|fld1|fcomi st0, st1|fcmovnbe st0, st1|fstp st1|fmulp st1, st0 ; the same from the other side
loc_4EBD1,10,ORIGINAL|mov r9d, 0x10B|CALL x86_int ; the runtime may widen what the camera sees
loc_55B92,5,mov eax, [loc_27F7DC]|mov r9d, 0x108|CALL x86_int|mov eax, loc_1820E7 ; a saved game keeps the seasons before its first one
loc_5674E,4,mov eax, [ebp-0x28]|mov r9d, 0x109|CALL x86_int|mov eax, [ebp-0x28]|PUSH32 eax ; and gets them back
loc_58CCA,4,cmp dword [ebp-0x58], 9 ; points for up to ten drivers
loc_58CFC,6,mov eax, [ebp-0x24]|imul eax, [eax*4+loc_18B90C], 0x740|cmp dword [eax+loc_210F1C], 0|jne loc_58E17|mov eax, [ebp-0x24]|shl eax, 2 ; but none for those who retired, who come last
loc_58D27,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58D53,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58D94,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58DCA,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58E00,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_5BA21,10,PUSH32 eax|mov r9d, 0x104|CALL x86_int|mov [loc_1B401C], eax|POP32 eax ; a new game: its first year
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
loc_F7B9D,7,PUSH32 eax|mov r9d, 0x105|CALL x86_int|cmp [ebp-8], eax|POP32 eax ; statistics: which of the two files has a season
loc_F7BD2,5,test eax, eax|mov eax, [ebp-0x14]|jnz history_1|mov edx, [ebp-8]|mov [eax], edx|mov dword [eax+4], 0|mov dword [eax+0xc40], 0|mov dword [eax+0x2e04], 0|history_1:|mov eax, [eax] ; the file ends without that season: show an empty one
loc_F7C1D,5,test eax, eax|mov eax, [ebp-0x14]|jnz history_2|mov edx, [ebp-8]|mov [eax], edx|mov dword [eax+4], 0|mov dword [eax+0xc40], 0|mov dword [eax+0x2e04], 0|history_2:|mov eax, [eax] ; the same for the other file
loc_F9511,10,PUSH32 eax|mov r9d, 0x106|CALL x86_int|cmp [loc_18F55C], eax|POP32 eax ; statistics: the first season
loc_F9673,10,PUSH32 eax|mov r9d, 0x106|CALL x86_int|cmp [loc_18F55C], eax|POP32 eax ; statistics: the first season
