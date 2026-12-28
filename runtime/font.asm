; The font of the menu, as a part of the program.
global menu_font

%ifidn __OUTPUT_FORMAT__, elf64
section .note.GNU-stack noalloc noexec nowrite progbits
section .rodata progbits alloc noexec nowrite align=16
%else
section .rdata rdata align=16
%endif
menu_font: incbin "BarlowCondensed-SemiBold.ttf"
