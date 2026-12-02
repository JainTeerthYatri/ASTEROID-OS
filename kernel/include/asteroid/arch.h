#ifndef ASTEROID_ARCH_H
#define ASTEROID_ARCH_H

#define ASTEROID_KERNEL_CODE_SELECTOR 0x08U
#define ASTEROID_KERNEL_DATA_SELECTOR 0x10U
#define ASTEROID_USER_DATA_SELECTOR   0x1BU
#define ASTEROID_USER_CODE_SELECTOR   0x23U
#define ASTEROID_TSS_SELECTOR         0x28U

void asteroid_gdt_init(void);
void asteroid_idt_init(void);
void asteroid_serial_write(const char *text);

#endif
