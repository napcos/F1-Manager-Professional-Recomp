loc_106F4,10,PUSH32 eax|mov r9d, 0x103|CALL x86_int|mov [loc_1B498C], eax|POP32 eax ; the year when the program starts: that of a new game
loc_10F75,6,mov r9d, 0x103|CALL x86_int|imul edx, [ebp-4], 0x1fc|mov [edx+loc_19A6C8+0x28], eax|mov eax, [ebp-4]|inc dword [ebp-4] ; the races of a new game are in its first year, or it runs the seasons since 1997
loc_2D1A4,6,imul eax, [ebp-0x3c], 0x740|mov r8d, [eax+loc_211400]|cmp r8d, [eax+loc_211888] ; a car moved in the 3D view only once it had driven another whole metre, each at its own time
loc_2DE9B,6,ORIGINAL|fld dword [edx+loc_211400]|fsub dword [edx+loc_211888]|fabs|fld1|fcomi st0, st1|fcmovnbe st0, st1|fstp st1|fmulp st1, st0 ; its way back to the racing line, for each metre and not for each of those moves
loc_2DF06,6,ORIGINAL|fld dword [edx+loc_211400]|fsub dword [edx+loc_211888]|fabs|fld1|fcomi st0, st1|fcmovnbe st0, st1|fstp st1|fmulp st1, st0 ; the same from the other side
loc_4EDBF,10,ORIGINAL|mov r9d, 0x10B|CALL x86_int ; the runtime may widen what the camera sees
loc_55D80,5,mov eax, [loc_28014C]|mov r9d, 0x108|CALL x86_int|mov eax, loc_1821AB ; a saved game keeps the seasons before its first one
loc_5693C,4,mov eax, [ebp-0x28]|mov r9d, 0x109|CALL x86_int|mov eax, [ebp-0x28]|PUSH32 eax ; and gets them back
loc_58EB8,4,cmp dword [ebp-0x58], 9 ; points for up to ten drivers
loc_58EEA,6,mov eax, [ebp-0x24]|imul eax, [eax*4+loc_18C280], 0x740|cmp dword [eax+loc_21188C], 0|jne loc_59005|mov eax, [ebp-0x24]|shl eax, 2 ; but none for those who retired, who come last
loc_58F15,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58F41,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58F82,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58FB8,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_58FEE,6,PUSH32 eax|mov eax, edx|mov r9d, 0x10A|CALL x86_int|mov edx, eax|POP32 eax ; points of a place
loc_5BC0F,10,PUSH32 eax|mov r9d, 0x104|CALL x86_int|mov [loc_1B498C], eax|POP32 eax ; a new game: its first year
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
loc_F7D8B,7,PUSH32 eax|mov r9d, 0x105|CALL x86_int|cmp [ebp-8], eax|POP32 eax ; statistics: which of the two files has a season
loc_F7DC0,5,test eax, eax|mov eax, [ebp-0x14]|jnz history_1|mov edx, [ebp-8]|mov [eax], edx|mov dword [eax+4], 0|mov dword [eax+0xc40], 0|mov dword [eax+0x2e04], 0|history_1:|mov eax, [eax] ; the file ends without that season: show an empty one
loc_F7E0B,5,test eax, eax|mov eax, [ebp-0x14]|jnz history_2|mov edx, [ebp-8]|mov [eax], edx|mov dword [eax+4], 0|mov dword [eax+0xc40], 0|mov dword [eax+0x2e04], 0|history_2:|mov eax, [eax] ; the same for the other file
loc_F96FF,10,PUSH32 eax|mov r9d, 0x106|CALL x86_int|cmp [loc_18FED0], eax|POP32 eax ; statistics: the first season
loc_F9861,10,PUSH32 eax|mov r9d, 0x106|CALL x86_int|cmp [loc_18FED0], eax|POP32 eax ; statistics: the first season
