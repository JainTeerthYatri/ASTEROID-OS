.section .text
.global _start
.type _start, @function
_start:
    mov $0, %eax
    int $0x80
    test %rax, %rax
    jz failed
    mov $2, %eax
    xor %edi, %edi
    int $0x80
failed:
    mov $2, %eax
    mov $9, %edi
    int $0x80
    ud2
