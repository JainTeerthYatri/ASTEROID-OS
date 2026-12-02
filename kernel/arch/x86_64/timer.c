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
