#include <stdint.h>
#include <asteroid/timer.h>

static volatile uint64_t ticks;

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

void asteroid_timer_init(uint32_t frequency) {
    if (frequency == 0 || frequency > 1193182U) {
        return;
    }

    /* Remap the legacy 8259 PIC: master IRQs -> 0x20, slave -> 0x28. */
    outb(0x20, 0x11);
    outb(0xA0, 0x11);
    outb(0x21, 0x20);
    outb(0xA1, 0x28);
    outb(0x21, 0x04);
    outb(0xA1, 0x02);
    outb(0x21, 0x01);
    outb(0xA1, 0x01);
    outb(0x21, 0xFE); /* Unmask only IRQ0 (PIT). */
    outb(0xA1, 0xFF);

    uint32_t divisor = 1193182U / frequency;
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(divisor & 0xFF));
    outb(0x40, (uint8_t)((divisor >> 8) & 0xFF));
}

void asteroid_timer_interrupt(void) {
    ticks++;
    outb(0x20, 0x20);
}

uint64_t asteroid_timer_ticks(void) {
    return ticks;
}
