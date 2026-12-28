loc_1365E,2,repne a32 scasd
loc_2A242,3,repne a32 scasw
loc_40B56,3,repne a32 scasw
loc_498C1,3,repne a32 scasw
loc_4BCE0,3,repne a32 scasw
loc_5EE31,3,repne a32 scasw
loc_62EF2,3,repne a32 scasw
loc_6680F,3,repne a32 scasw
loc_7250C,3,repne a32 scasw
loc_1058DD,3,repne a32 scasw
loc_13471C,2,fpatan
loc_1376BF,2,ftst
loc_13770D,2,fprem
loc_13771C,2,ftst
loc_13A8F2,2,a32 jecxz loc_13A8FF
loc_13A8FD,2,db 0xeb, 2 ; skip the next two bytes
loc_13A927,2,a32 jecxz loc_13A934
loc_13A932,2,db 0xeb, 2 ; skip the next two bytes
loc_13AC1D,2,fprem
loc_13D21B,3,mov eax, 0xffffffff
loc_13D432,3,mov eax, 0xffffffff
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
