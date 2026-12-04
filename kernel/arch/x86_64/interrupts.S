.section .text
.code64

.global asteroid_gdt_load
.type asteroid_gdt_load, @function
asteroid_gdt_load:
    lgdt (%rdi)
    pushq $0x08
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw %ax, %fs
    movw %ax, %gs
    movw $0x30, %ax
    ltr %ax
    ret
.size asteroid_gdt_load, . - asteroid_gdt_load

.macro ISR_NOERR n
.global asteroid_isr\n
.type asteroid_isr\n, @function
asteroid_isr\n:
    pushq $0
    pushq $\n
    jmp asteroid_isr_common
.endm

.macro ISR_ERR n
.global asteroid_isr\n
.type asteroid_isr\n, @function
asteroid_isr\n:
    pushq $\n
    jmp asteroid_isr_common
.endm

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31
ISR_NOERR 32
ISR_NOERR 33
ISR_NOERR 34
ISR_NOERR 35
ISR_NOERR 36
ISR_NOERR 37
ISR_NOERR 38
ISR_NOERR 39
ISR_NOERR 40
ISR_NOERR 41
ISR_NOERR 42
ISR_NOERR 43
ISR_NOERR 44
ISR_NOERR 128

.type asteroid_isr_common, @function
asteroid_isr_common:
    cld
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rbp
    pushq %rdi
    pushq %rsi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    movq %rsp, %rdi
    movq %rsp, %r12
    andq $-16, %rsp
    call asteroid_exception_dispatch
    movq %r12, %rsp

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rsi
    popq %rdi
    popq %rbp
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    addq $16, %rsp
    iretq
.size asteroid_isr_common, . - asteroid_isr_common

.section .rodata
.align 8
.global asteroid_isr_stub_table
asteroid_isr_stub_table:
    .quad asteroid_isr0
    .quad asteroid_isr1
    .quad asteroid_isr2
    .quad asteroid_isr3
    .quad asteroid_isr4
    .quad asteroid_isr5
    .quad asteroid_isr6
    .quad asteroid_isr7
    .quad asteroid_isr8
    .quad asteroid_isr9
    .quad asteroid_isr10
    .quad asteroid_isr11
    .quad asteroid_isr12
    .quad asteroid_isr13
    .quad asteroid_isr14
    .quad asteroid_isr15
    .quad asteroid_isr16
    .quad asteroid_isr17
    .quad asteroid_isr18
    .quad asteroid_isr19
    .quad asteroid_isr20
    .quad asteroid_isr21
    .quad asteroid_isr22
    .quad asteroid_isr23
    .quad asteroid_isr24
    .quad asteroid_isr25
    .quad asteroid_isr26
    .quad asteroid_isr27
    .quad asteroid_isr28
    .quad asteroid_isr29
    .quad asteroid_isr30
    .quad asteroid_isr31
    .quad asteroid_isr32
    .quad asteroid_isr33
    .quad asteroid_isr34
    .quad asteroid_isr35
    .quad asteroid_isr36
    .quad asteroid_isr37
    .quad asteroid_isr38
    .quad asteroid_isr39
    .quad asteroid_isr40
    .quad asteroid_isr41
    .quad asteroid_isr42
    .quad asteroid_isr43
    .quad asteroid_isr44

.section .text
.code64

.global asteroid_enter_user_mode
.type asteroid_enter_user_mode, @function
asteroid_enter_user_mode:
    /* The user task can change every general-purpose register. Preserve the
       kernel caller's callee-saved set on its saved return stack so the
       trampoline resumes the C caller with the SysV ABI intact. */
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, (%rdx)
    pushq $0x1B
    pushq %rsi
    pushfq
    popq %rax
    orq $0x202, %rax
    pushq %rax
    pushq $0x23
    pushq %rdi
    iretq
.size asteroid_enter_user_mode, . - asteroid_enter_user_mode

.global asteroid_user_return_trampoline
.type asteroid_user_return_trampoline, @function
asteroid_user_return_trampoline:
    /* SYS_EXIT passes the saved kernel-RSP slot in RDI. The syscall arrived
       on the TSS interrupt stack, so restore the suspended scheduler/C stack
       explicitly before popping the caller's callee-saved registers. */
    movq (%rdi), %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
.size asteroid_user_return_trampoline, . - asteroid_user_return_trampoline

.section .note.GNU-stack,"",@progbits
