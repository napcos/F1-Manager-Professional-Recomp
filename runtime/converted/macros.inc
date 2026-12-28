; SR marks jumps and calls with these, so a runtime can run timers there.
; Backward jumps are enough to reach one regularly.
%macro ACTION_UNCONDITIONAL_SHORT_JUMP_BACKWARD 0
    call SR_CheckTimer
%endmacro
%macro ACTION_LOOP_BACKWARD 0
    call SR_CheckTimer
%endmacro
%macro ACTION_CONDITIONAL_JUMP_BACKWARD 0
    call SR_CheckTimer
%endmacro
%macro ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD 0
%endmacro
%macro ACTION_UNCONDITIONAL_JUMP 0
%endmacro
%macro ACTION_LOOP_FORWARD 0
%endmacro
%macro ACTION_CONDITIONAL_JUMP_FORWARD 0
%endmacro
%macro ACTION_CALL 0
%endmacro
