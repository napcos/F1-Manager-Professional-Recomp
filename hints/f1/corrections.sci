loc_2D1A4,6,imul eax, [ebp-0x3c], 0x740|mov r8d, [eax+loc_211400]|cmp r8d, [eax+loc_211888] ; a car moved in the 3D view only once it had driven another whole metre, each at its own time
loc_2DE9B,6,ORIGINAL|fld dword [edx+loc_211400]|fsub dword [edx+loc_211888]|fabs|fld1|fcomi st0, st1|fcmovnbe st0, st1|fstp st1|fmulp st1, st0 ; its way back to the racing line, for each metre and not for each of those moves
loc_2DF06,6,ORIGINAL|fld dword [edx+loc_211400]|fsub dword [edx+loc_211888]|fabs|fld1|fcomi st0, st1|fcmovnbe st0, st1|fstp st1|fmulp st1, st0 ; the same from the other side
