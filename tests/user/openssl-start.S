.section .text
.global _start
.type _start, @function
_start:
    andq $-16, %rsp
    call asteroid_main
    ud2
.size _start, .-_start

.section .note.GNU-stack,"",@progbits
