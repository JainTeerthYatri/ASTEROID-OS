.section .text
.code64
.global asteroid_context_switch
.type asteroid_context_switch, @function
asteroid_context_switch:
    /* Preserve the SysV AMD64 callee-saved register set on the old stack. */
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    movq %rsp, (%rdi)
    movq %rsi, %rsp

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
.size asteroid_context_switch, . - asteroid_context_switch

.section .note.GNU-stack,"",@progbits
