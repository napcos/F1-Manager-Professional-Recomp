loc_2CFCB,6,imul eax, [ebp-0x3c], 0x740|mov r8d, [eax+loc_210A90]|cmp r8d, [eax+loc_210F18] ; a car moved in the 3D view only once it had driven another whole metre, each at its own time
loc_2DCC2,6,ORIGINAL|fld dword [edx+loc_210A90]|fsub dword [edx+loc_210F18]|fabs|fld1|fcomi st0, st1|fcmovnbe st0, st1|fstp st1|fmulp st1, st0 ; its way back to the racing line, for each metre and not for each of those moves
loc_2DD2D,6,ORIGINAL|fld dword [edx+loc_210A90]|fsub dword [edx+loc_210F18]|fabs|fld1|fcomi st0, st1|fcmovnbe st0, st1|fstp st1|fmulp st1, st0 ; the same from the other side
