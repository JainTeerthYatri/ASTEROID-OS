#ifndef ASTEROID_ARCH_H
#define ASTEROID_ARCH_H

void asteroid_gdt_init(void);
void asteroid_idt_init(void);
void asteroid_serial_write(const char *text);

#endif
