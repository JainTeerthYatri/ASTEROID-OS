.section .text
.global asteroid_arch_halt
.type asteroid_arch_halt, @function
asteroid_arch_halt:
    cli
1:
    hlt
    jmp 1b
.size asteroid_arch_halt, . - asteroid_arch_halt
